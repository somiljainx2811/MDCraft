// app.cpp - application state: the vault, open notes, saving, keyboard shortcuts, dialogs' logic.

#include "notes/app.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <fstream>

#include "app/paths.h"
#include "json.hpp"
#include "ui/cursor.h"
#include "notes/markdown.h"
#include "util/clipboard_image.h"
#include "util/process.h"

namespace nt::notes {

namespace {

const char* kWelcome = R"(# Welcome to MDCraft

Every note is a plain **Markdown** file in your notes folder, so you can open it in any other app too - but you never have to type any special characters. Select text and use the toolbar (or the shortcuts) instead.

## Try it

- Select some words and press **Bold** (Ctrl+B), *Italic* (Ctrl+I) or <u>Underline</u> (Ctrl+U)
- Make text <span style="font-size:24px">bigger</span> or <span style="font-size:12px">smaller</span> with the **A+** and **A-** buttons (Ctrl+] and Ctrl+[)
- ==Highlight== things, ~~strike~~ them out, or mark `code`
- Start a line with `- `, `1. `, `[] ` or `# ` and it turns into a list, a to-do or a heading

- [ ] A task to tick off
- [x] A finished task

## Tables

Press the **Table** button (or right-click and pick it) to add one. Click a cell to type, use **Tab** to move on, and the round **+** buttons add rows and columns.

| Shortcut | What it does | Where |
| :------- | :----------- | ----: |
| Ctrl+B   | Bold         | Notes |
| Ctrl+P   | Commands     | Anywhere |

## Pictures

Copy an image or take a screenshot, then press **Ctrl+V** in a note - it is saved next to your notes in the `attachments` folder and shown right here. You can also drag image files into the window. Click a picture, then drag its corner to resize it.

## Linking notes

Type a name in double square brackets, like [[Welcome]], and Ctrl+click it to jump to that note.

> Tip: hover the thin lines at the right edge of a long note to see its outline and jump to any heading. Drag a tab to the edge of the window to split the screen. Press Ctrl+O to open any note by name.
)";

bool IsImagePath(const std::string& p) {
    size_t dot = p.rfind('.');
    if (dot == std::string::npos) return false;
    std::string e;
    for (char c : p.substr(dot + 1)) e.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return e == "png" || e == "jpg" || e == "jpeg" || e == "gif" || e == "bmp" || e == "webp";
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace

AppCore::AppCore() {
    modal_field_.single_line = true;
}
AppCore::~AppCore() = default;

bool AppCore::Init(const std::string& vault_path) {
    std::string err;
    if (!vault_.Open(vault_path, &err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return false;
    }
    // The vault's own small files live in .mdcraft (older versions called it .notes: keep working with those).
    std::error_code ec;
    const std::filesystem::path new_cfg = vault_.root() / ".mdcraft", old_cfg = vault_.root() / ".notes";
    if (!std::filesystem::exists(new_cfg, ec) && std::filesystem::exists(old_cfg, ec)) std::filesystem::rename(old_cfg, new_cfg, ec);
    config_path_ = new_cfg.u8string();
    std::filesystem::create_directories(config_path_, ec);

    // user preferences (theme, accent, fonts, sort order...) live outside the vault
    settings_path_ = app::ConfigDir() / "settings.json";
    const bool had_settings = settings_.Load(settings_path_);
    side_filter_.single_line = true;

    nlohmann::json workspace;
    {
        std::ifstream f(std::filesystem::u8path(config_path_) / "workspace.json");
        if (f) { try { workspace = nlohmann::json::parse(f); } catch (...) { workspace = nlohmann::json(); } }
    }
    if (!had_settings && workspace.is_object() && workspace.value("theme", "dark") == "light") settings_.theme = "light";
    if (workspace.is_object()) {
        if (workspace.contains("expanded") && workspace["expanded"].is_array())
            for (const auto& e : workspace["expanded"]) if (e.is_string()) expanded_.insert(e.get<std::string>());
        if (workspace.contains("order") && workspace["order"].is_object())
            for (auto it = workspace["order"].begin(); it != workspace["order"].end(); ++it)
                if (it.value().is_array()) {
                    std::vector<std::string> names;
                    for (const auto& n : it.value()) if (n.is_string()) names.push_back(n.get<std::string>());
                    vault_.manual_order[it.key()] = std::move(names);
                }
        side_open_ = workspace.value("sidebar_open", true);
        side_w_ = std::clamp(workspace.value("sidebar_width", 262.0f), 190.0f, 460.0f);
    }
    ApplySettings(false);
    theme_.SetMode(settings_.theme == "light" ? theme::Mode::Light : theme::Mode::Dark, false);
    theme_.SetAccent(settings_.accent, false);
    vault_.Scan();

    if (vault_.notes().empty()) { vault_.NewNote("", "Welcome", kWelcome); vault_.Scan(); }
    scan_done_once_ = true;
    LoadActivity();
    RescanFonts();
    if (!settings_.text_font.empty() || !settings_.code_font.empty()) pending_fonts_ = true;

    bool restored = false;
    if (workspace.is_object() && workspace.contains("dock") && dock_.Load(workspace["dock"])) restored = true;
    if (restored) {
        // the file list used to be a dockable panel; it is a fixed sidebar now
        std::vector<int> old_files;
        dock_.ForEachPanel([&](Panel& p) { if (p.kind == PanelKind::Files) old_files.push_back(p.id); });
        for (int id : old_files) dock_.Close(id);

        std::vector<std::string> paths;
        dock_.ForEachPanel([&](Panel& p) { if (p.kind == PanelKind::Note) paths.push_back(p.path); });
        for (const std::string& rel : paths) {
            if (!vault_.Exists(rel)) { dock_.ClosePath(rel); continue; }
            std::string text;
            if (!vault_.Read(rel, &text)) { dock_.ClosePath(rel); continue; }
            auto n = std::make_unique<NoteView>();
            n->rel = rel;
            n->view.ed.SetDoc(ParseMarkdown(text));
            n->view.column_max = settings_.column_width;
            n->disk_md = text;
            n->disk_mtime = vault_.MTime(rel);
            NoteView* raw = n.get();
            n->view.images = [this, raw](const std::string& src) -> ImageInfo {
                std::filesystem::path p = vault_.ResolveImage(src, raw->rel);
                if (p.empty() || !ui_) return ImageInfo{};
                return images_.Get(*ui_, p.u8string());
            };
            notes_[rel] = std::move(n);
        }
        if (notes_.empty()) restored = false;
    }
    if (!restored) {
        ResetLayout();
        const std::string welcome = vault_.FindNote("Welcome");
        OpenNote(welcome.empty() ? vault_.notes().front() : welcome);
    }
    view_ = Screen::Home;   // the app always opens on the landing page; "Continue" there brings back the open notes
    heat_reveal_.value = 0.0f;
    heat_reveal_.target = 1.0f;
    return true;
}

void AppCore::Shutdown() {
    SaveAll();
    SaveLayout();
    SaveSettings();
    if (activity_dirty_) SaveActivity();
}

void AppCore::ResetLayout() {
    std::vector<std::string> open;
    for (auto& [rel, n] : notes_) open.push_back(rel);
    dock_.ResetDefault();
    for (const std::string& rel : open) dock_.Open(PanelKind::Note, rel, dock_.root());
    side_open_ = true;
    side_w_ = 262.0f;
    dock_dirty_ = true;
}

void AppCore::SaveLayout() {
    nlohmann::json j;
    j["dock"] = dock_.Save();
    j["expanded"] = nlohmann::json(std::vector<std::string>(expanded_.begin(), expanded_.end()));
    j["order"] = nlohmann::json::object();
    for (const auto& [dir, names] : vault_.manual_order) j["order"][dir] = names;
    j["sidebar_open"] = side_open_;
    j["sidebar_width"] = side_w_;
    std::ofstream f(std::filesystem::u8path(config_path_) / "workspace.json", std::ios::trunc);
    if (f) f << j.dump(1);
    dock_dirty_ = false;
}

// ---- notes -------------------------------------------------------------------------------------------------

NoteView* AppCore::View(const std::string& rel) {
    auto it = notes_.find(rel);
    return it == notes_.end() ? nullptr : it->second.get();
}

NoteView* AppCore::ActiveNote() {
    DockNode* leaf = dock_.focused();
    if (!leaf || leaf->active < 0) return nullptr;
    Panel* p = dock_.Find(leaf->active);
    if (!p || p->kind != PanelKind::Note) return nullptr;
    return View(p->path);
}

NoteView* AppCore::OpenNote(const std::string& rel, DockNode* into) {
    if (rel.empty()) return nullptr;
    if (!View(rel)) {
        std::string text;
        if (!vault_.Read(rel, &text)) { Toast("Could not open " + rel); return nullptr; }
        auto n = std::make_unique<NoteView>();
        n->rel = rel;
        n->view.ed.SetDoc(ParseMarkdown(text));
        n->view.column_max = settings_.column_width;
        n->view.layout_epoch = layout_epoch_;
        n->disk_md = text;
        n->disk_mtime = vault_.MTime(rel);
        NoteView* raw = n.get();
        n->view.images = [this, raw](const std::string& src) -> ImageInfo {
            std::filesystem::path p = vault_.ResolveImage(src, raw->rel);
            if (p.empty() || !ui_) return ImageInfo{};
            return images_.Get(*ui_, p.u8string());
        };
        notes_[rel] = std::move(n);
    }
    view_ = Screen::Workspace;
    dock_.Open(PanelKind::Note, rel, into ? into : NoteTargetLeaf());
    dock_dirty_ = true;
    if (modal_ == ModalKind::None) focus_ = nullptr;
    selected_rel_ = rel;
    return View(rel);
}

void AppCore::SaveNote(NoteView& n) {
    if (!n.view.ed.Modified()) return;
    const std::string md = WriteMarkdown(n.view.ed.doc());
    if (md == n.disk_md) { n.view.ed.MarkSaved(); return; }
    if (vault_.Write(n.rel, md)) {
        n.disk_md = md;
        n.disk_mtime = vault_.MTime(n.rel);
        n.view.ed.MarkSaved();
        n.save_failed = false;
        BumpActivity();
    } else if (!n.save_failed) {
        n.save_failed = true;
        Toast("Could not save " + n.rel);
    }
}

void AppCore::SaveAll() {
    for (auto& [rel, n] : notes_) SaveNote(*n);
}

void AppCore::CloseNote(const std::string& rel) {
    if (NoteView* n = View(rel)) SaveNote(*n);
    int id = dock_.FindPanel(PanelKind::Note, rel);
    if (id) pending_close_.push_back(id);
    dock_dirty_ = true;
}

void AppCore::NewNoteIn(const std::string& dir_rel) {
    const std::string rel = vault_.NewNote(dir_rel, "Untitled", "");
    if (rel.empty()) { Toast("Could not create a note here"); return; }
    if (!dir_rel.empty()) expanded_.insert(dir_rel);
    OpenNote(rel);
    modal_ = ModalKind::Rename;
    modal_target_ = rel;
    modal_field_.buffer = Vault::DisplayName(rel);
    modal_field_.caret = modal_field_.buffer.size();
    modal_field_.SelectAll();
    focus_ = &modal_field_;
}

void AppCore::NewFolderIn(const std::string& dir_rel) {
    modal_ = ModalKind::NewFolder;
    modal_target_ = dir_rel;
    modal_field_.buffer.clear();
    modal_field_.caret = 0;
    modal_field_.anchor = widgets::TextEditSession::kNpos;
    focus_ = &modal_field_;
}

void AppCore::RenameEntry(const std::string& rel, const std::string& new_name) {
    const bool was_dir = !vault_.Exists(rel) ? false : std::filesystem::is_directory(vault_.Abs(rel));
    for (auto& [r, n] : notes_) SaveNote(*n);
    const std::string res = vault_.Rename(rel, new_name);
    if (res.empty()) { Toast("That name is not available"); return; }
    if (res == rel) return;
    std::vector<std::pair<std::string, std::string>> moves;
    if (was_dir) {
        for (auto& [r, n] : notes_) if (r.compare(0, rel.size() + 1, rel + "/") == 0) moves.push_back({r, res + r.substr(rel.size())});
    } else {
        moves.push_back({rel, res});
    }
    for (auto& [from, to] : moves) {
        dock_.RenamePath(from, to);
        auto it = notes_.find(from);
        if (it == notes_.end()) continue;
        auto nh = notes_.extract(it);
        nh.key() = to;
        nh.mapped()->rel = to;
        notes_.insert(std::move(nh));
    }
    if (!was_dir) { RefreshCache(); RewriteWikilinks(rel, res); }
    if (expanded_.erase(rel)) expanded_.insert(res);
    selected_rel_ = res;
    dock_dirty_ = true;
}

void AppCore::DeleteEntry(const std::string& rel) {
    std::vector<std::string> close;
    for (auto& [r, n] : notes_) if (r == rel || r.compare(0, rel.size() + 1, rel + "/") == 0) close.push_back(r);
    for (const std::string& r : close) {
        if (NoteView* n = View(r)) n->view.ed.MarkSaved();   // being deleted: do not write it back
        int id = dock_.FindPanel(PanelKind::Note, r);
        if (id) pending_close_.push_back(id);
    }
    if (vault_.Trash(rel)) Toast("Moved to the .trash folder in your vault");
    else Toast("Could not delete " + rel);
    dock_dirty_ = true;
}

void AppCore::OpenWikilink(const std::string& rel_from, const std::string& name) {
    (void)rel_from;
    std::string rel = vault_.FindNote(name);
    if (rel.empty()) {
        rel = vault_.NewNote("", name, "");
        if (rel.empty()) { Toast("Could not create \"" + name + "\""); return; }
        Toast("Created \"" + name + "\"");
    }
    OpenNote(rel, dock_.focused());
}

void AppCore::OpenQuickSwitcher() {
    modal_ = ModalKind::QuickOpen;
    modal_field_.buffer.clear();
    modal_field_.caret = 0;
    modal_field_.anchor = widgets::TextEditSession::kNpos;
    quick_sel_ = 0;
    last_quick_query_ = "\x01";
    focus_ = &modal_field_;
}

std::vector<std::string> AppCore::QuickMatches() const {
    std::vector<std::string> tokens;
    {
        std::string q = Lower(modal_field_.buffer), cur;
        for (char c : q) { if (c == ' ') { if (!cur.empty()) tokens.push_back(cur); cur.clear(); } else cur.push_back(c); }
        if (!cur.empty()) tokens.push_back(cur);
    }
    std::vector<std::pair<int, std::string>> scored;
    for (const std::string& rel : vault_.notes()) {
        const std::string low = Lower(rel);
        const std::string name = Lower(Vault::DisplayName(rel));
        bool ok = true;
        int score = 0;
        for (const std::string& t : tokens) {
            size_t p = low.find(t);
            if (p == std::string::npos) { ok = false; break; }
            score += name.compare(0, t.size(), t) == 0 ? 0 : (name.find(t) != std::string::npos ? 1 : 2);
        }
        if (!ok) continue;
        if (notes_.count(rel)) score -= 1;
        scored.push_back({score, rel});
    }
    std::stable_sort(scored.begin(), scored.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::vector<std::string> out;
    for (auto& [s, r] : scored) { out.push_back(r); if (out.size() >= 8) break; }
    return out;
}

void AppCore::OpenLinkDialog(NoteView& n) {
    Editor& ed = n.view.ed;
    if (!ed.HasSelection()) ed.SelectWordAt(ed.caret());
    if (!ed.HasSelection()) { Toast("Select some text first, then add a link"); return; }
    const std::string existing = ed.LinkAtCaret();
    modal_ = ModalKind::Link;
    modal_field_.buffer = existing.empty() ? "https://" : existing;
    modal_field_.caret = modal_field_.buffer.size();
    modal_field_.SelectAll();
    focus_ = &modal_field_;
}

// ---- clipboard & images ----------------------------------------------------------------------------------------

void AppCore::CopyActive(NoteView& n, bool cut) {
    if (n.view.ed.InTable()) {   // inside a table the clipboard holds the selected cell text
        const std::string text = n.view.ed.TableSelectedText();
        if (text.empty()) return;
        clip_fragment_ = Fragment{};
        clip_plain_ = text;
        if (set_clipboard) set_clipboard(text);
        if (cut) n.view.ed.DeleteSelection();
        return;
    }
    Fragment f = n.view.ed.CopySelection();
    if (f.Empty()) return;
    clip_fragment_ = f;
    clip_plain_ = f.PlainText();
    if (set_clipboard) set_clipboard(clip_plain_);
    if (cut) n.view.ed.DeleteSelection();
}

bool AppCore::PasteImage(NoteView& n) {
    util::ClipImage img;
    std::string err;
    if (!util::ReadClipboardImage(&img, &err)) {
        if (err != "the clipboard has no image") Toast(err);
        return false;
    }
    const std::string src = vault_.SaveAttachment(img.bytes, img.ext, n.rel);
    if (src.empty()) { Toast("Could not save the pasted image"); return false; }
    n.view.ed.InsertImage(src, "");
    n.view.Reveal();
    return true;
}

void AppCore::InsertImageFile(NoteView& n, const std::string& path) {
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) return;
    std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::string ext = path.substr(path.rfind('.') + 1);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == "jpeg") ext = "jpg";
    const std::string src = vault_.SaveAttachment(bytes, ext, n.rel);
    if (!src.empty()) { n.view.ed.InsertImage(src, ""); n.view.Reveal(); }
}

void AppCore::PasteIntoActive(NoteView& n) {
    const std::string text = get_clipboard ? get_clipboard() : "";
    if (!text.empty()) {
        if (text == clip_plain_ && !clip_fragment_.Empty()) n.view.ed.PasteFragment(clip_fragment_);
        else n.view.ed.PastePlainText(text);
        n.view.Reveal();
        return;
    }
    if (!PasteImage(n)) Toast("Nothing to paste (copy some text or an image first)");
}

void AppCore::OnDrop(const std::vector<std::string>& paths) {
    NoteView* n = ActiveNote();
    if (!n) return;
    for (const std::string& p : paths) if (IsImagePath(p)) InsertImageFile(*n, p);
}

// ---- small helpers -------------------------------------------------------------------------------------------

void AppCore::Toast(const std::string& text) {
    toast_ = text;
    toast_time_ = 3.5f;
}

void AppCore::ShowMenu(float x, float y, std::vector<MenuItem> items, float w) {
    menu_.open = true;
    menu_.just_opened = true;
    menu_.x = x; menu_.y = y; menu_.w = w;
    menu_.items = std::move(items);
}

void AppCore::ToggleTheme() {
    theme_.Toggle();
    settings_.theme = theme_.mode() == theme::Mode::Dark ? "dark" : "light";
    SaveSettings();
}

void AppCore::CloseActiveTab() {
    DockNode* leaf = dock_.focused();
    if (leaf && leaf->active >= 0) {
        Panel* p = dock_.Find(leaf->active);
        if (p && p->kind == PanelKind::Note) CloseNote(p->path);
        else pending_close_.push_back(leaf->active);
        dock_dirty_ = true;
    }
}

void AppCore::Escape() {
    if (radial_.open) { radial_.Close(); return; }
    if (menu_.open) { menu_.open = false; return; }
    if (modal_ != ModalKind::None) { modal_ = ModalKind::None; focus_ = nullptr; return; }
    if (drag_.active || drag_.pending) { drag_ = DragState{}; return; }
    if (view_ == Screen::Settings) { view_ = prev_view_ == Screen::Settings ? Screen::Home : prev_view_; return; }
    if (view_ == Screen::Workspace) if (NoteView* n = ActiveNote()) { if (n->ac_active) { n->ac_active = false; n->ac_items.clear(); return; } if (n->find_open) { CloseFind(*n); return; } }
    focus_ = nullptr;
}

void AppCore::Submit() {
    const std::string text = modal_field_.buffer;
    const ModalKind kind = modal_;
    switch (kind) {
        case ModalKind::Rename: RenameEntry(modal_target_, text); break;
        case ModalKind::NewFolder: {
            const std::string rel = vault_.NewFolder(modal_target_, text);
            if (!rel.empty()) { if (!modal_target_.empty()) expanded_.insert(modal_target_); expanded_.insert(rel); }
            break;
        }
        case ModalKind::QuickOpen: {
            if (!quick_hits_.empty()) OpenNote(quick_hits_[static_cast<size_t>(std::clamp(quick_sel_, 0, static_cast<int>(quick_hits_.size()) - 1))], dock_.focused());
            else if (!text.empty()) OpenWikilink("", text);
            break;
        }
        case ModalKind::Link:
            if (NoteView* n = ActiveNote()) {
                std::string url = text;
                if (url == "https://") url.clear();
                // "example.com" -> "https://example.com"; leave note names, paths and mailto: alone
                if (!url.empty() && url.find("://") == std::string::npos && url.rfind("mailto:", 0) != 0 &&
                    url.find('.') != std::string::npos && url.find(' ') == std::string::npos && url.find('/') != 0 &&
                    url.rfind(".md") != url.size() - 3)
                    url = "https://" + url;
                n->view.ed.SetLink(url);
            }
            break;
        case ModalKind::List: {
            std::function<void()> act;
            if (!list_items_.empty()) act = list_items_[static_cast<size_t>(std::clamp(list_sel_, 0, static_cast<int>(list_items_.size()) - 1))].action;
            modal_ = ModalKind::None;
            focus_ = nullptr;
            if (act) act();
            return;
        }
        default: break;
    }
    modal_ = ModalKind::None;
    focus_ = nullptr;
}

void AppCore::OpenStyleMenu(NoteView& n, float x, float y) {
    Editor* ed = &n.view.ed;
    auto item = [ed](const char* label, const char* hint, BlockType t, int level = 1) {
        return MenuItem{label, hint, true, false, [ed, t, level] { ed->SetBlockType(t, level); }};
    };
    ShowMenu(x, y,
             {{"Paragraph", "Ctrl+Alt+0", true, false, [ed] { ed->SetBlockType(BlockType::Paragraph); }},
              {"", "", true, true, nullptr},
              item("Heading 1", "Ctrl+Alt+1", BlockType::Heading, 1),
              item("Heading 2", "Ctrl+Alt+2", BlockType::Heading, 2),
              item("Heading 3", "Ctrl+Alt+3", BlockType::Heading, 3),
              item("Heading 4", "Ctrl+Alt+4", BlockType::Heading, 4),
              {"", "", true, true, nullptr},
              item("Quote", "", BlockType::Quote),
              item("Code block", "", BlockType::Code)},
             210.0f);
}

void AppCore::OpenSizeMenu(NoteView& n, float x, float y) {
    Editor* ed = &n.view.ed;
    std::vector<MenuItem> items;
    for (float s : type::EditorLadder()) {
        const int px = static_cast<int>(s);
        items.push_back({std::to_string(px) + (px == 16 ? "  (normal)" : ""), "", true, false, [ed, px] { ed->SetSize(px); }});
    }
    ShowMenu(x, y, std::move(items), 150.0f);
}

// ---- keyboard ------------------------------------------------------------------------------------------------------

void AppCore::OnChar(unsigned int cp) {
    if (focus_) { focus_->FeedChar(cp); return; }
    if (menu_.open || radial_.open || modal_ != ModalKind::None || view_ != Screen::Workspace) return;
    if (NoteView* n = ActiveNote()) {
        n->view.ed.TypeChar(static_cast<char32_t>(cp));
        n->view.Reveal();
    }
}

void AppCore::OnKey(int key, int action, int mods) {
    if (action != GLFW_PRESS && action != GLFW_REPEAT) return;
    const bool press = action == GLFW_PRESS;
    const bool ctrl = (mods & GLFW_MOD_CONTROL) != 0;
    const bool shift = (mods & GLFW_MOD_SHIFT) != 0;
    const bool alt = (mods & GLFW_MOD_ALT) != 0;

    if (press && ctrl && key == GLFW_KEY_Q) { quit_ = true; if (request_quit) request_quit(); return; }
    if (press && key == GLFW_KEY_ESCAPE) { Escape(); return; }

    if (press && ctrl && !menu_.open && modal_ == ModalKind::None && AppShortcut(key, shift, alt)) return;

    // ---- text field (dialog or find bar) ----
    if (focus_) {
        widgets::TextEditSession& in = *focus_;
        if ((modal_ == ModalKind::QuickOpen || modal_ == ModalKind::List) && (key == GLFW_KEY_UP || key == GLFW_KEY_DOWN)) {
            (modal_ == ModalKind::List ? list_sel_ : quick_sel_) += key == GLFW_KEY_DOWN ? 1 : -1;
            return;
        }
        if (modal_ == ModalKind::None) {   // the find & replace bar
            NoteView* fn = ActiveNote();
            if (fn && fn->find_open && (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER)) {
                if (!press) return;
                if (focus_ == &fn->replace_field) ReplaceCurrent(*fn);
                else FindStep(*fn, shift ? -1 : 1);
                return;
            }
            if (fn && fn->find_open && key == GLFW_KEY_TAB && press) {
                focus_ = focus_ == &fn->find_field ? &fn->replace_field : &fn->find_field;
                return;
            }
        }
        if (ctrl && key == GLFW_KEY_V) { if (get_clipboard) { const std::string c = get_clipboard(); if (!c.empty()) in.InsertText(c); } return; }
        if (press && ctrl && (key == GLFW_KEY_C || key == GLFW_KEY_X)) {
            if (in.HasSelection()) {
                if (set_clipboard) set_clipboard(in.SelectedText());
                if (key == GLFW_KEY_X) in.DeleteSelection();
            }
            return;
        }
        if (press && ctrl && key == GLFW_KEY_A) { in.SelectAll(); return; }
        switch (key) {
            case GLFW_KEY_BACKSPACE: in.Backspace(ctrl); break;
            case GLFW_KEY_DELETE: in.Delete(ctrl); break;
            case GLFW_KEY_LEFT: in.MoveLeft(shift, ctrl); break;
            case GLFW_KEY_RIGHT: in.MoveRight(shift, ctrl); break;
            case GLFW_KEY_HOME: in.MoveHome(shift, ctrl); break;
            case GLFW_KEY_END: in.MoveEnd(shift, ctrl); break;
            case GLFW_KEY_ENTER:
            case GLFW_KEY_KP_ENTER: if (press) Submit(); break;
            default: break;
        }
        return;
    }
    if (menu_.open || radial_.open || modal_ != ModalKind::None || view_ != Screen::Workspace) return;

    NoteView* n = ActiveNote();
    if (!n) return;
    if (n->ac_active && !ctrl) {
        if (key == GLFW_KEY_DOWN || key == GLFW_KEY_UP) { n->ac_sel += key == GLFW_KEY_DOWN ? 1 : -1; const int cnt = static_cast<int>(n->ac_items.size()); n->ac_sel = (n->ac_sel % cnt + cnt) % cnt; return; }
        if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER || key == GLFW_KEY_TAB) { if (press) AcceptAutocomplete(*n); return; }
    }
    EditorView& v = n->view;
    Editor& ed = v.ed;
    bool edited = true;

    if (ctrl) {
        switch (key) {
            case GLFW_KEY_A: ed.SelectAll(); break;
            case GLFW_KEY_C: if (press) CopyActive(*n, false); edited = false; break;
            case GLFW_KEY_X:
                if (shift) ed.ToggleFlag(kStrike);
                else if (press) CopyActive(*n, true);
                break;
            case GLFW_KEY_V: if (press) PasteIntoActive(*n); break;
            case GLFW_KEY_Z: if (shift) ed.Redo(); else ed.Undo(); break;
            case GLFW_KEY_Y: ed.Redo(); break;
            case GLFW_KEY_B: if (press) ed.ToggleFlag(kBold); break;
            case GLFW_KEY_I: if (press) ed.ToggleFlag(kItalic); break;
            case GLFW_KEY_U: if (press) ed.ToggleFlag(kUnderline); break;
            case GLFW_KEY_E: if (press) ed.ToggleFlag(kCode); break;
            case GLFW_KEY_H: if (press && shift) ed.ToggleFlag(kHighlight); break;
            case GLFW_KEY_K: if (press) OpenLinkDialog(*n); break;
            case GLFW_KEY_RIGHT_BRACKET: ed.StepSize(1); break;
            case GLFW_KEY_LEFT_BRACKET: ed.StepSize(-1); break;
            case GLFW_KEY_0: case GLFW_KEY_1: case GLFW_KEY_2: case GLFW_KEY_3: case GLFW_KEY_4:
                if (alt && press) {
                    const int lvl = key - GLFW_KEY_0;
                    ed.SetBlockType(lvl == 0 ? BlockType::Paragraph : BlockType::Heading, lvl);
                } else edited = false;
                break;
            case GLFW_KEY_LEFT: ed.MoveLeft(shift, true); break;
            case GLFW_KEY_RIGHT: ed.MoveRight(shift, true); break;
            case GLFW_KEY_HOME: ed.MoveDocStart(shift); break;
            case GLFW_KEY_END: ed.MoveDocEnd(shift); break;
            case GLFW_KEY_BACKSPACE: ed.Backspace(true); break;
            case GLFW_KEY_DELETE: ed.Delete(true); break;
            case GLFW_KEY_ENTER:
            case GLFW_KEY_KP_ENTER: if (press) ed.Enter(false, true); break;
            default: edited = false; break;
        }
        if (edited) v.Reveal();
        return;
    }
    switch (key) {
        case GLFW_KEY_LEFT: ed.MoveLeft(shift, false); break;
        case GLFW_KEY_RIGHT: ed.MoveRight(shift, false); break;
        case GLFW_KEY_UP: v.MoveVertical(-1, shift); break;
        case GLFW_KEY_DOWN: v.MoveVertical(1, shift); break;
        case GLFW_KEY_HOME: v.MoveLine(false, shift); break;
        case GLFW_KEY_END: v.MoveLine(true, shift); break;
        case GLFW_KEY_PAGE_UP: v.MovePage(-1, shift); break;
        case GLFW_KEY_PAGE_DOWN: v.MovePage(1, shift); break;
        case GLFW_KEY_BACKSPACE: ed.Backspace(false); break;
        case GLFW_KEY_DELETE: ed.Delete(false); break;
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER: ed.Enter(shift, false); break;
        case GLFW_KEY_TAB: ed.Tab(shift); break;
        case GLFW_KEY_F2:
            if (press) {
                modal_ = ModalKind::Rename;
                modal_target_ = n->rel;
                modal_field_.buffer = Vault::DisplayName(n->rel);
                modal_field_.caret = modal_field_.buffer.size();
                modal_field_.SelectAll();
                focus_ = &modal_field_;
            }
            edited = false;
            break;
        default: edited = false; break;
    }
    if (edited) v.Reveal();
}

// ---- per-frame --------------------------------------------------------------------------------------------------

void AppCore::Tick(float dt) {
    clock_ += dt;
    theme_.Update(dt);
    if (toast_time_ > 0.0f) toast_time_ -= dt;

    for (auto& [rel, n] : notes_) {
        const uint64_t rev = n->view.ed.revision();
        if (rev != n->seen_rev) { n->seen_rev = rev; n->last_change = clock_; }
        if (n->view.ed.Modified() && clock_ - n->last_change > 0.8) SaveNote(*n);
    }
    if (clock_ >= next_scan_) {
        next_scan_ = clock_ + 3.0;
        vault_.Scan();
        scan_done_once_ = true;
        RefreshCache();
        for (auto& [rel, nv] : notes_) nv->backlinks = static_cast<int>(CollectBacklinks(rel).size());
    }
    IndexStep(3);
    if (activity_dirty_ && clock_ >= next_activity_save_) { next_activity_save_ = clock_ + 15.0; SaveActivity(); }
    if (clock_ >= next_poll_) {
        next_poll_ = clock_ + 1.0;
        // pick up changes made by other programs (sync tools, another editor)
        for (auto& [rel, n] : notes_) {
            if (n->view.ed.Modified()) continue;
            const long long mt = vault_.MTime(rel);
            if (mt == 0 || mt == n->disk_mtime) continue;
            std::string text;
            if (!vault_.Read(rel, &text)) continue;
            n->disk_mtime = mt;
            if (text == n->disk_md) continue;
            const Pos c = n->view.ed.caret();
            n->view.ed.SetDoc(ParseMarkdown(text));
            n->view.ed.SetCaret(c);
            n->disk_md = text;
            n->seen_rev = n->view.ed.revision();
        }
    }
}

void AppCore::RunFrame(::nt::UiRenderer& ui, const ::nt::UiInput& in, double wheel, float dt) {
    ui_ = &ui;
    ResetCursor();
    now_ += dt;
    if (pending_fonts_) ApplyFonts(ui);   // before anything is drawn: the glyph atlas is rewritten
    Tick(dt);
    heat_reveal_.Update(dt);

    Frame f;
    f.ui = &ui;
    f.hover = &hover_;
    f.pal = &theme_.Current();
    f.dt = dt;
    f.wheel = wheel;
    f.in = in;
    raw_in_ = in;
    wheel_ = wheel;

    if (modal_ == ModalKind::Rename || modal_ == ModalKind::NewFolder || modal_ == ModalKind::QuickOpen || modal_ == ModalKind::Link || modal_ == ModalKind::List)
        focus_ = &modal_field_;
    modal_field_.active = focus_ == &modal_field_;

    press_focus_ = nullptr;
    DrawAll(f, ui.width(), ui.height());
    if (in.pressed && modal_ == ModalKind::None) focus_ = press_focus_;

    // Notes whose last tab was closed.
    std::vector<std::string> gone;
    for (auto& [rel, n] : notes_) if (dock_.FindPanel(PanelKind::Note, rel) == 0) gone.push_back(rel);
    for (const std::string& rel : gone) {
        NoteView& dead = *notes_[rel];
        if (focus_ == &dead.find_field || focus_ == &dead.replace_field) focus_ = nullptr;
        SaveNote(dead);
        notes_.erase(rel);
    }

    if (dock_dirty_ && !raw_in_.mouse_down) SaveLayout();
}

}  // namespace nt::notes
