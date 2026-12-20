// app_extras.cpp - find & replace, search across the vault, backlinks, outline, command palette, daily note,
// and keeping [[links]] working when a note is renamed.

#include <GLFW/glfw3.h>

#include <algorithm>
#include <ctime>
#include <map>
#include <set>

#include "notes/app.h"
#include "notes/markdown.h"

namespace nt::notes {

namespace {

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
char32_t Fold(char32_t c) { return c < 128 ? static_cast<char32_t>(std::tolower(static_cast<int>(c))) : c; }
std::u32string Fold(std::u32string s) { for (char32_t& c : s) c = Fold(c); return s; }

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

// The line of `text` around byte `pos`, shortened to about 90 characters around the hit.
std::string Snippet(const std::string& text, size_t pos, size_t hit_len) {
    size_t a = text.rfind('\n', pos == 0 ? 0 : pos - 1);
    a = (a == std::string::npos || pos == 0) ? 0 : a + 1;
    size_t b = text.find('\n', pos);
    if (b == std::string::npos) b = text.size();
    if (pos > b) pos = b;
    size_t from = a, to = b;
    if (pos - a > 30) from = pos - 30;
    if (to - from > 90) to = from + 90;
    // do not cut UTF-8 sequences
    while (from < to && (static_cast<unsigned char>(text[from]) & 0xC0) == 0x80) ++from;
    while (to < text.size() && to > from && (static_cast<unsigned char>(text[to]) & 0xC0) == 0x80) --to;
    (void)hit_len;
    std::string out = Trim(text.substr(from, to - from));
    if (from > a) out = "\xE2\x80\xA6" + out;
    if (to < b) out += "\xE2\x80\xA6";
    return out;
}

// [[target]] / [[target|label]] / [[target#heading]] occurrences: calls fn(target_begin, target_end).
template <typename Fn>
void ForEachWikilink(const std::string& s, Fn fn) {
    size_t i = 0;
    while ((i = s.find("[[", i)) != std::string::npos) {
        const size_t b = i + 2;
        size_t e = b;
        while (e < s.size() && s[e] != ']' && s[e] != '|' && s[e] != '#' && s[e] != '\n') ++e;
        if (e < s.size() && s[e] != '\n') fn(b, e);
        i = b;
    }
}

}  // namespace

// ---- shortcuts that work everywhere (also while a text field has the keyboard) ----------------------------------

bool AppCore::AppShortcut(int key, bool shift, bool alt) {
    if (alt) return false;
    switch (key) {
        case GLFW_KEY_D: ToggleTheme(); return true;
        case GLFW_KEY_N: NewNoteIn(""); return true;
        case GLFW_KEY_W: CloseActiveTab(); return true;
        case GLFW_KEY_P: OpenList(ListMode::Commands); return true;
        case GLFW_KEY_O: if (shift) OpenList(ListMode::Outline); else OpenQuickSwitcher(); return true;
        case GLFW_KEY_S: if (NoteView* n = ActiveNote()) { SaveNote(*n); Toast("Saved"); } return true;
        case GLFW_KEY_F:
            if (shift) OpenList(ListMode::Search);
            else if (view_ == Screen::Workspace) { if (NoteView* n = ActiveNote()) OpenFind(*n); }
            else OpenList(ListMode::Search);
            return true;
        case GLFW_KEY_T: if (shift) { OpenList(ListMode::Tags); return true; } OpenDaily(); return true;
        case GLFW_KEY_B: if (shift) { OpenList(ListMode::Backlinks); return true; } return false;   // Ctrl+B stays Bold
        case GLFW_KEY_BACKSLASH: ToggleSidebar(); return true;
        case GLFW_KEY_COMMA: GoSettings(); return true;
        default: return false;
    }
}

// ---- find & replace in the open note -----------------------------------------------------------------------------

void AppCore::OpenFind(NoteView& n) {
    Editor& ed = n.view.ed;
    n.find_open = true;
    if (ed.HasSelection() && ed.SelBegin().block == ed.SelEnd().block) n.find_field.SetText(ed.SelectedText());
    n.find_field.SelectAll();
    n.last_find = "\x01";   // forces a refresh on the next frame
    focus_ = &n.find_field;
}

void AppCore::CloseFind(NoteView& n) {
    n.find_open = false;
    n.view.find_matches.clear();
    n.view.find_current = -1;
    n.find_cur = -1;
    if (focus_ == &n.find_field || focus_ == &n.replace_field) focus_ = nullptr;
}

void AppCore::SelectMatch(NoteView& n, int index) {
    auto& m = n.view.find_matches;
    if (index < 0 || index >= static_cast<int>(m.size())) return;
    n.find_cur = index;
    n.view.find_current = index;
    n.view.ed.SetCaret(m[static_cast<size_t>(index)].first);
    n.view.ed.SetCaret(m[static_cast<size_t>(index)].second, true);
    n.view.Reveal();
}

void AppCore::UpdateFind(NoteView& n, bool jump) {
    auto& m = n.view.find_matches;
    m.clear();
    n.find_cur = n.view.find_current = -1;
    n.last_find = n.find_field.buffer;
    n.find_rev = n.view.ed.revision();
    const std::u32string q = Fold(ToU32(n.find_field.buffer));
    if (q.empty()) return;
    const Editor& ed = n.view.ed;
    for (int bi = 0; bi < ed.block_count(); ++bi) {
        const Block& b = ed.block(bi);
        if (b.IsAtomic()) continue;
        const std::u32string t = Fold(b.text);
        size_t at = 0;
        while ((at = t.find(q, at)) != std::u32string::npos) {
            m.push_back({Pos{bi, static_cast<int>(at)}, Pos{bi, static_cast<int>(at + q.size())}});
            at += q.size();
        }
    }
    if (jump && !m.empty()) {
        const Pos c = ed.SelBegin();
        int idx = 0;
        for (size_t i = 0; i < m.size(); ++i) if (!(m[i].first < c)) { idx = static_cast<int>(i); break; }
        SelectMatch(n, idx);
    }
}

void AppCore::FindStep(NoteView& n, int dir) {
    if (n.last_find != n.find_field.buffer) UpdateFind(n, false);
    const int count = static_cast<int>(n.view.find_matches.size());
    if (count == 0) return;
    int idx;
    if (n.find_cur < 0) {
        const Pos c = dir > 0 ? n.view.ed.SelEnd() : n.view.ed.SelBegin();
        idx = dir > 0 ? 0 : count - 1;
        for (int i = 0; i < count; ++i) {
            const auto& mm = n.view.find_matches[static_cast<size_t>(i)];
            if (dir > 0 && !(mm.first < c)) { idx = i; break; }
            if (dir < 0 && mm.first < c) idx = i;
        }
    } else {
        idx = ((n.find_cur + dir) % count + count) % count;
    }
    SelectMatch(n, idx);
}

void AppCore::ReplaceCurrent(NoteView& n) {
    if (n.last_find != n.find_field.buffer || n.find_rev != n.view.ed.revision()) UpdateFind(n, false);
    auto& m = n.view.find_matches;
    if (m.empty()) return;
    int idx = n.find_cur;
    if (idx < 0 || idx >= static_cast<int>(m.size())) { FindStep(n, 1); idx = n.find_cur; if (idx < 0) return; }
    SelectMatch(n, idx);
    n.view.ed.InsertText(ToU32(n.replace_field.buffer));
    UpdateFind(n, false);
    FindStep(n, 1);
}

void AppCore::ReplaceAll(NoteView& n) {
    if (n.last_find != n.find_field.buffer || n.find_rev != n.view.ed.revision()) UpdateFind(n, false);
    const auto matches = n.view.find_matches;
    if (matches.empty()) return;
    const std::u32string rep = ToU32(n.replace_field.buffer);
    for (size_t i = matches.size(); i-- > 0;) {   // from the end so earlier positions stay valid
        n.view.ed.SetCaret(matches[i].first);
        n.view.ed.SetCaret(matches[i].second, true);
        n.view.ed.InsertText(rep);
    }
    UpdateFind(n, false);
    Toast("Replaced " + std::to_string(matches.size()) + (matches.size() == 1 ? " match" : " matches"));
}

// ---- the text of every note, for search and backlinks ------------------------------------------------------------

void AppCore::RefreshCache() {
    std::set<std::string> live;
    for (const std::string& rel : vault_.notes()) {
        live.insert(rel);
        const long long mt = vault_.MTime(rel);
        CachedText& e = text_cache_[rel];
        if (e.mtime == mt) continue;
        std::string t;
        if (!vault_.Read(rel, &t)) continue;
        e.mtime = mt;
        e.lower = Lower(t);
        e.text = std::move(t);
    }
    for (auto it = text_cache_.begin(); it != text_cache_.end();) it = live.count(it->first) ? std::next(it) : text_cache_.erase(it);
}

std::vector<ListItem> AppCore::CollectBacklinks(const std::string& rel) {
    std::vector<ListItem> out;
    if (rel.empty()) return out;
    const std::string name = Lower(Vault::DisplayName(rel));
    const std::string full = Lower(rel.size() > 3 ? rel.substr(0, rel.size() - 3) : rel);
    for (const auto& [other, e] : text_cache_) {
        if (other == rel) continue;
        size_t first_hit = std::string::npos;
        ForEachWikilink(e.lower, [&](size_t b, size_t en) {
            const std::string target = Trim(e.lower.substr(b, en - b));
            if ((target == name || target == full) && first_hit == std::string::npos) first_hit = b;
        });
        if (first_hit == std::string::npos) continue;
        ListItem it;
        it.title = Vault::DisplayName(other);
        it.sub = Snippet(e.text, first_hit, name.size());
        it.action = [this, other] { OpenNote(other); };
        out.push_back(std::move(it));
    }
    return out;
}

// ---- list dialogs --------------------------------------------------------------------------------------------------

void AppCore::OpenList(ListMode mode) {
    NoteView* n = ActiveNote();
    if ((mode == ListMode::Outline || mode == ListMode::Backlinks) && !n) { Toast("Open a note first"); return; }
    RefreshCache();
    list_mode_ = mode;
    modal_ = ModalKind::List;
    modal_target_ = n ? n->rel : "";
    modal_field_.buffer.clear();
    modal_field_.caret = 0;
    modal_field_.anchor = widgets::TextEditSession::kNpos;
    list_sel_ = 0;
    last_list_query_ = "\x01";
    focus_ = &modal_field_;
    menu_.open = false;
}

void AppCore::RebuildList() {
    last_list_query_ = modal_field_.buffer;
    list_items_.clear();
    list_sel_ = 0;
    const std::string q = Lower(Trim(modal_field_.buffer));

    switch (list_mode_) {
        case ListMode::Search: {
            if (q.empty()) break;
            std::vector<ListItem> title_hits, text_hits;
            for (const auto& [rel, e] : text_cache_) {
                const bool in_title = Lower(Vault::DisplayName(rel)).find(q) != std::string::npos;
                const size_t pos = e.lower.find(q);
                if (!in_title && pos == std::string::npos) continue;
                ListItem it;
                it.title = Vault::DisplayName(rel);
                const size_t slash = rel.rfind('/');
                if (pos != std::string::npos) it.sub = Snippet(e.text, pos, q.size());
                else if (slash != std::string::npos) it.sub = rel.substr(0, slash);
                const std::string query = modal_field_.buffer;
                it.action = [this, rel, query] {
                    if (NoteView* n = OpenNote(rel)) {
                        n->find_open = true;
                        n->find_field.SetText(query);
                        n->last_find = "\x01";
                    }
                };
                (in_title ? title_hits : text_hits).push_back(std::move(it));
            }
            list_items_ = std::move(title_hits);
            for (ListItem& it : text_hits) list_items_.push_back(std::move(it));
            if (list_items_.size() > 60) list_items_.resize(60);
            break;
        }
        case ListMode::Backlinks: {
            for (ListItem& it : CollectBacklinks(modal_target_))
                if (q.empty() || Lower(it.title).find(q) != std::string::npos || Lower(it.sub).find(q) != std::string::npos)
                    list_items_.push_back(std::move(it));
            break;
        }
        case ListMode::Outline: {
            NoteView* n = View(modal_target_);
            if (!n) break;
            const std::string rel = modal_target_;
            for (int bi = 0; bi < n->view.ed.block_count(); ++bi) {
                const Block& b = n->view.ed.block(bi);
                if (b.type != BlockType::Heading) continue;
                const std::string t = ToUtf8(b.text);
                if (!q.empty() && Lower(t).find(q) == std::string::npos) continue;
                ListItem it;
                it.title = t.empty() ? "(empty heading)" : t;
                it.indent = std::clamp(b.level, 1, 6) - 1;
                it.sub = "H" + std::to_string(b.level);
                it.action = [this, rel, bi] {
                    if (NoteView* v = View(rel)) { v->view.ed.SetCaret(Pos{bi, 0}); v->view.Reveal(); }
                };
                list_items_.push_back(std::move(it));
            }
            break;
        }
        case ListMode::Tags: {
            std::map<std::string, int> counts;
            for (const auto& [rel, ce] : text_cache_) {
                const std::string& t = ce.text;
                std::set<std::string> seen;
                bool fence = false;
                size_t line = 0;
                while (line <= t.size()) {
                    size_t end = t.find('\n', line);
                    if (end == std::string::npos) end = t.size();
                    if (t.compare(line, 3, "```") == 0) fence = !fence;
                    if (!fence) {
                        for (size_t i = line; i < end; ++i) {
                            if (t[i] != '#' || (i > line && t[i - 1] != ' ' && t[i - 1] != '\t')) continue;
                            size_t j = i + 1;
                            bool letter = false;
                            while (j < end && (std::isalnum(static_cast<unsigned char>(t[j])) || t[j] == '_' || t[j] == '-' || t[j] == '/' || (static_cast<unsigned char>(t[j]) >= 0x80))) {
                                if (!std::isdigit(static_cast<unsigned char>(t[j]))) letter = true;
                                ++j;
                            }
                            if (j > i + 1 && letter) seen.insert(Lower(t.substr(i, j - i)));
                            i = j;
                        }
                    }
                    line = end + 1;
                }
                for (const std::string& tag : seen) ++counts[tag];
            }
            for (const auto& [tag, c] : counts) {
                if (!q.empty() && tag.find(q) == std::string::npos) continue;
                ListItem it;
                it.title = tag;
                it.sub = std::to_string(c) + (c == 1 ? " note" : " notes");
                it.action = [this, tag] {
                    OpenList(ListMode::Search);
                    modal_field_.buffer = tag;
                    modal_field_.caret = tag.size();
                };
                list_items_.push_back(std::move(it));
            }
            break;
        }
        case ListMode::Commands: {
            struct Cmd { const char* name; const char* keys; std::function<void()> fn; };
            std::vector<Cmd> cmds = {
                {"New note", "Ctrl+N", [this] { NewNoteIn(""); }},
                {"Open today's daily note", "Ctrl+T", [this] { OpenDaily(); }},
                {"Open note...", "Ctrl+O", [this] { OpenQuickSwitcher(); }},
                {"Search all notes", "Ctrl+Shift+F", [this] { OpenList(ListMode::Search); }},
                {"Find and replace in this note", "Ctrl+F", [this] { if (NoteView* n = ActiveNote()) OpenFind(*n); }},
                {"Show backlinks", "Ctrl+Shift+B", [this] { OpenList(ListMode::Backlinks); }},
                {"Browse tags (#tag)", "Ctrl+Shift+T", [this] { OpenList(ListMode::Tags); }},
                {"Show outline (headings)", "Ctrl+Shift+O", [this] { OpenList(ListMode::Outline); }},
                {"Insert divider", "", [this] { if (NoteView* n = ActiveNote()) n->view.ed.InsertRule(); }},
                {"Insert image from clipboard", "Ctrl+V", [this] { if (NoteView* n = ActiveNote()) { if (!PasteImage(*n)) Toast("There is no image on the clipboard"); } }},
                {"Rename this note", "F2", [this] {
                    if (NoteView* n = ActiveNote()) {
                        modal_ = ModalKind::Rename; modal_target_ = n->rel;
                        modal_field_.buffer = Vault::DisplayName(n->rel); modal_field_.caret = modal_field_.buffer.size();
                        modal_field_.SelectAll(); focus_ = &modal_field_;
                    } }},
                {"Delete this note", "", [this] { if (NoteView* n = ActiveNote()) { modal_ = ModalKind::ConfirmDelete; modal_target_ = n->rel; focus_ = nullptr; } }},
                {"New folder", "", [this] { NewFolderIn(""); }},
                {"Close tab", "Ctrl+W", [this] { CloseActiveTab(); }},
                {"Toggle dark / light theme", "Ctrl+D", [this] { ToggleTheme(); }},
                {"Reset window layout", "", [this] { pending_reset_ = true; }},
                {"Quit", "Ctrl+Q", [this] { quit_ = true; if (request_quit) request_quit(); }},
            };
            for (Cmd& c : cmds) {
                if (!q.empty() && Lower(c.name).find(q) == std::string::npos) continue;
                ListItem it;
                it.title = c.name;
                it.sub = c.keys;
                it.action = c.fn;
                list_items_.push_back(std::move(it));
            }
            break;
        }
    }
}

// ---- daily note -----------------------------------------------------------------------------------------------------

void AppCore::OpenDaily() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
    const std::string rel = std::string("Daily/") + buf + ".md";
    if (!vault_.Exists(rel)) {
        const std::string made = vault_.NewNote("Daily", buf, std::string("# ") + buf + "\n");
        if (made.empty()) { Toast("Could not create today's note"); return; }
    }
    expanded_.insert("Daily");
    if (NoteView* n = OpenNote(rel)) {
        n->view.ed.MoveDocEnd(false);
        n->view.Reveal();
    }
}

// ---- renaming: keep [[links]] pointing at the note ---------------------------------------------------------------------

void AppCore::RewriteWikilinks(const std::string& old_rel, const std::string& new_rel) {
    const std::string old_name = Vault::DisplayName(old_rel), new_name = Vault::DisplayName(new_rel);
    if (old_name == new_name) return;
    const std::string old_low = Lower(old_name);
    const std::string old_full = Lower(old_rel.size() > 3 ? old_rel.substr(0, old_rel.size() - 3) : old_rel);
    const std::string new_full = new_rel.size() > 3 ? new_rel.substr(0, new_rel.size() - 3) : new_rel;
    int links = 0, files = 0;
    for (const std::string& rel : vault_.notes()) {
        std::string text;
        if (!vault_.Read(rel, &text)) continue;
        std::string out;
        size_t last = 0;
        int changed = 0;
        const std::string low = Lower(text);
        ForEachWikilink(low, [&](size_t b, size_t e) {
            const std::string target = Trim(low.substr(b, e - b));
            std::string repl;
            if (target == old_low) repl = new_name;
            else if (target == old_full) repl = new_full;
            else return;
            out.append(text, last, b - last);
            out += repl;
            last = e;
            ++changed;
        });
        if (!changed) continue;
        out.append(text, last, std::string::npos);
        if (vault_.Write(rel, out)) { links += changed; ++files; }
    }
    if (links) Toast("Updated " + std::to_string(links) + (links == 1 ? " link" : " links") + " in " + std::to_string(files) + (files == 1 ? " note" : " notes"));
}


// ---- [[ autocomplete -------------------------------------------------------------------------------------------------

void AppCore::UpdateAutocomplete(NoteView& n) {
    n.ac_active = false;
    const Editor& ed = n.view.ed;
    if (ed.HasSelection()) return;
    const Pos c = ed.caret();
    const Block& b = ed.block(c.block);
    if (b.IsPlainText() || b.IsAtomic()) return;
    int start = -1;
    for (int i = c.off - 2; i >= 0 && c.off - i < 60; --i) {
        const char32_t ch = b.text[static_cast<size_t>(i)];
        if (ch == U']' || ch == U'|' || ch == U'\n') return;
        if (ch == U'[' && b.text[static_cast<size_t>(i) + 1] == U'[') { start = i; break; }
    }
    if (start < 0) return;
    const std::string q = Lower(ToUtf8(b.text, static_cast<size_t>(start) + 2, static_cast<size_t>(c.off)));
    std::vector<std::string> pref, rest;
    for (const std::string& rel : vault_.notes()) {
        const std::string name = Vault::DisplayName(rel);
        const std::string low = Lower(name);
        const size_t p = low.find(q);
        if (p == 0) pref.push_back(name);
        else if (p != std::string::npos) rest.push_back(name);
    }
    n.ac_items = pref;
    n.ac_items.insert(n.ac_items.end(), rest.begin(), rest.end());
    if (n.ac_items.size() > 6) n.ac_items.resize(6);
    if (n.ac_items.empty()) return;
    n.ac_start = start;
    n.ac_sel = std::clamp(n.ac_sel, 0, static_cast<int>(n.ac_items.size()) - 1);
    n.ac_active = true;
}

void AppCore::AcceptAutocomplete(NoteView& n) {
    if (!n.ac_active || n.ac_items.empty()) return;
    Editor& ed = n.view.ed;
    const Pos c = ed.caret();
    const std::string name = n.ac_items[static_cast<size_t>(std::clamp(n.ac_sel, 0, static_cast<int>(n.ac_items.size()) - 1))];
    const Block& b = ed.block(c.block);
    const bool closed = c.off + 1 < b.Size() && b.text[static_cast<size_t>(c.off)] == U']' && b.text[static_cast<size_t>(c.off) + 1] == U']';
    ed.SetCaret(Pos{c.block, n.ac_start + 2});
    ed.SetCaret(c, true);
    ed.InsertText(ToU32(name + (closed ? "" : "]]")));
    if (closed) ed.SetCaret(Pos{c.block, n.ac_start + 2 + static_cast<int>(ToU32(name).size()) + 2});
    n.ac_active = false;
    n.view.Reveal();
}

}  // namespace nt::notes
