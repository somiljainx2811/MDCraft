// app_state.cpp - screens, settings, fonts, the note index behind the home page, the activity log, share and radial menus.

#include <algorithm>
#include <ctime>
#include <fstream>

#include "app/paths.h"
#include "json.hpp"
#include "notes/app.h"
#include "notes/markdown.h"

namespace nt::notes {

namespace {

std::string DayKey(std::time_t t) {
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[16];
    std::strftime(buf, sizeof buf, "%Y-%m-%d", &tm);
    return buf;
}

std::string Trimmed(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
    return s.substr(b, e - b);
}

// Cuts at a UTF-8 boundary.
std::string Clip(const std::string& s, size_t max_bytes) {
    if (s.size() <= max_bytes) return s;
    size_t n = max_bytes;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n);
}

NoteMeta BuildMeta(const std::string& rel, const std::string& text, long long mtime, long long ctime) {
    NoteMeta m;
    m.rel = rel;
    m.title = Vault::DisplayName(rel);
    m.mtime = mtime;
    m.ctime = ctime;
    size_t pos = 0;
    bool in_front = false;
    int line_no = 0;
    bool in_code = false;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = Trimmed(text.substr(pos, nl - pos));
        pos = nl + 1;
        ++line_no;
        if (line_no == 1 && line == "---") { in_front = true; continue; }
        if (in_front) { if (line == "---") in_front = false; continue; }
        if (line.rfind("```", 0) == 0) { in_code = !in_code; continue; }
        // words
        bool in_word = false;
        for (char c : line) {
            const bool sp = c == ' ' || c == '\t';
            if (!sp && !in_word) ++m.words;
            in_word = !sp;
        }
        if (line.rfind("- [ ]", 0) == 0 || line.rfind("* [ ]", 0) == 0) ++m.tasks_open;
        else if (line.rfind("- [x]", 0) == 0 || line.rfind("- [X]", 0) == 0 || line.rfind("* [x]", 0) == 0) ++m.tasks_done;
        if (!m.preview.empty() || line.empty() || in_code) continue;
        std::string t = line;
        while (!t.empty() && (t[0] == '#' || t[0] == '>' || t[0] == '-' || t[0] == '*' || t[0] == ' ' || t[0] == '|')) t.erase(t.begin());
        if (t.rfind("[ ]", 0) == 0 || t.rfind("[x]", 0) == 0) t = Trimmed(t.substr(3));
        if (t.empty() || t == m.title) continue;
        for (const char* mark : {"**", "~~", "==", "`"}) {
            for (size_t at; (at = t.find(mark)) != std::string::npos;) t.erase(at, std::string(mark).size());
        }
        m.preview = Clip(t, 140);
    }
    return m;
}

}  // namespace

// ---- screens -------------------------------------------------------------------------------------------------------

void AppCore::GoHome() {
    if (view_ != Screen::Home) { heat_reveal_.value = 0.0f; heat_reveal_.target = 1.0f; }
    view_ = Screen::Home;
}

void AppCore::GoWorkspace() { view_ = Screen::Workspace; }

void AppCore::GoSettings() {
    if (view_ != Screen::Settings) prev_view_ = view_;
    view_ = Screen::Settings;
    RescanFonts();
}

void AppCore::ToggleSidebar() {
    if (view_ != Screen::Workspace) { GoWorkspace(); side_open_ = true; }
    else side_open_ = !side_open_;
    dock_dirty_ = true;
}

// ---- settings --------------------------------------------------------------------------------------------------------

void AppCore::SaveSettings() { settings_.Save(settings_path_); }

void AppCore::ApplySettings(bool rescan) {
    theme_.SetMode(settings_.theme == "light" ? theme::Mode::Light : theme::Mode::Dark, true);
    theme_.SetAccent(settings_.accent, true);
    vault_.sort.mode = static_cast<int>(settings_.sort);
    vault_.sort.descending = settings_.sort_descending;
    vault_.sort.folders_first = settings_.folders_first;
    for (auto& [rel, n] : notes_) n->view.column_max = settings_.column_width;
    if (rescan) vault_.Scan();
}

void AppCore::RescanFonts() { font_families_ = DiscoverFonts(app::FontDirs()); }

void AppCore::ApplyFonts(::nt::UiRenderer& ui) {
    pending_fonts_ = false;
    auto find = [&](const std::string& name) -> const FontFamily* {
        if (name.empty()) return nullptr;
        for (const FontFamily& f : font_families_) if (f.name == name) return &f;
        return nullptr;
    };
    FontPaths paths;   // defaults = the bundled Inter / JetBrains Mono
    if (const FontFamily* t = find(settings_.text_font)) {
        paths.regular = t->regular;
        paths.bold = t->bold.empty() ? t->regular : t->bold;
    }
    if (const FontFamily* c = find(settings_.code_font)) paths.mono = c->regular;
    if (!ui.ReloadFonts(paths)) {
        Toast("That font could not be loaded. Static .ttf / .otf files work; variable fonts do not.");
        settings_.text_font.clear();
        settings_.code_font.clear();
        SaveSettings();
        return;
    }
    ++layout_epoch_;
    for (auto& [rel, n] : notes_) n->view.layout_epoch = layout_epoch_;
}

void AppCore::SetSort(SortMode mode) {
    settings_.sort = mode;
    ApplySettings(true);
    SaveSettings();
}

void AppCore::CommitReorder(const std::string& dir, const std::vector<std::string>& names) {
    vault_.manual_order[dir] = names;
    const bool switched = settings_.sort != SortMode::Manual;
    settings_.sort = SortMode::Manual;
    ApplySettings(true);
    SaveSettings();
    dock_dirty_ = true;   // the order is kept with the layout
    Toast(switched ? "Switched to manual order - your arrangement is saved" : "Order saved");
}

// ---- share -----------------------------------------------------------------------------------------------------------

void AppCore::ShareNote(NoteView& n) {
    const std::string md = WriteMarkdown(n.view.ed.doc());
    if (set_clipboard) set_clipboard(md);
    Toast("Markdown copied to clipboard");
}

// ---- the note index behind the home page --------------------------------------------------------------------------------

void AppCore::IndexStep(int budget) {
    // keep the queue in step with the file tree (changed or new notes are re-read, deleted ones forgotten)
    if (scan_done_once_) {
        std::set<std::string> present;
        for (const TreeNode& t : vault_.tree()) {
            if (t.is_dir) continue;
            present.insert(t.rel);
            auto it = meta_.find(t.rel);
            if ((it == meta_.end() || it->second.mtime != t.mtime) && !index_queued_.count(t.rel)) {
                index_queue_.push_back(t.rel);
                index_queued_.insert(t.rel);
            }
        }
        for (auto it = meta_.begin(); it != meta_.end();) it = present.count(it->first) ? std::next(it) : meta_.erase(it);
    }
    while (budget-- > 0 && !index_queue_.empty()) {
        const std::string rel = index_queue_.front();
        index_queue_.erase(index_queue_.begin());
        index_queued_.erase(rel);
        std::string text;
        if (!vault_.Read(rel, &text)) continue;
        long long mtime = 0, ctime = 0;
        for (const TreeNode& t : vault_.tree()) if (t.rel == rel) { mtime = t.mtime; ctime = t.ctime; break; }
        meta_[rel] = BuildMeta(rel, text, mtime, ctime);
    }
    if (index_queue_.empty() && scan_done_once_) index_ready_ = true;
}

// ---- activity log (heatmap) --------------------------------------------------------------------------------------------

void AppCore::LoadActivity() {
    activity_.clear();
    std::ifstream f(std::filesystem::u8path(config_path_) / "activity.json");
    if (f) {
        try {
            nlohmann::json j = nlohmann::json::parse(f);
            if (j.contains("days") && j["days"].is_object())
                for (auto it = j["days"].begin(); it != j["days"].end(); ++it)
                    if (it.value().is_number_integer()) activity_[it.key()] = it.value().get<int>();
            return;
        } catch (...) {
            activity_.clear();
        }
    }
    // first run: one mark per note on the day it was last changed
    for (const TreeNode& t : vault_.tree())
        if (!t.is_dir && t.mtime > 0) ++activity_[DayKey(static_cast<std::time_t>(t.mtime))];
    activity_dirty_ = true;
}

void AppCore::SaveActivity() {
    nlohmann::json j;
    j["days"] = nlohmann::json::object();
    for (const auto& [day, n] : activity_) j["days"][day] = n;
    std::ofstream f(std::filesystem::u8path(config_path_) / "activity.json", std::ios::trunc);
    if (f) f << j.dump(1);
    activity_dirty_ = false;
}

void AppCore::BumpActivity() {
    ++activity_[DayKey(std::time(nullptr))];
    activity_dirty_ = true;
}

// weeks * 7 cells, oldest first, column by column (Sunday on top); -1 marks days in the future.
std::vector<int> AppCore::ActivityCells(int weeks, std::string* summary, std::vector<std::string>* labels) const {
    std::vector<int> cells(static_cast<size_t>(weeks) * 7, -1);
    const std::time_t now = std::time(nullptr);
    std::tm today{};
#if defined(_WIN32)
    localtime_s(&today, &now);
#else
    localtime_r(&now, &today);
#endif
    int total = 0, active_days = 0;
    if (labels) labels->assign(cells.size(), "");
    for (int col = 0; col < weeks; ++col) {
        for (int row = 0; row < 7; ++row) {
            const int days_ago = (weeks - 1 - col) * 7 + (today.tm_wday - row);
            if (days_ago < 0) continue;
            std::tm d = today;
            d.tm_mday -= days_ago;
            d.tm_hour = 12;
            const std::time_t t = std::mktime(&d);
            const auto it = activity_.find(DayKey(t));
            const int n = it == activity_.end() ? 0 : it->second;
            cells[static_cast<size_t>(col) * 7 + static_cast<size_t>(row)] = n;
            total += n;
            if (n > 0) ++active_days;
            if (labels) {
                char buf[48];
                std::tm shown{};
#if defined(_WIN32)
                localtime_s(&shown, &t);
#else
                localtime_r(&t, &shown);
#endif
                std::strftime(buf, sizeof buf, "%a %d %b %Y", &shown);
                (*labels)[static_cast<size_t>(col) * 7 + static_cast<size_t>(row)] = buf;
            }
        }
    }
    if (summary) *summary = std::to_string(total) + (total == 1 ? " save" : " saves") + " on " + std::to_string(active_days) + (active_days == 1 ? " day" : " days");
    return cells;
}

// ---- radial menus --------------------------------------------------------------------------------------------------------

void AppCore::OpenRadial(NoteView& n, float x, float y) {
    const std::string rel = n.rel;
    auto on_note = [this, rel](std::function<void(NoteView&)> fn) {
        return [this, rel, fn] {
            if (NoteView* v = View(rel)) { fn(*v); v->view.Reveal(); }
        };
    };
    using icons::Icon;
    std::vector<nexus::RadialItem> items = {
        {Icon::Heading, "Heading", on_note([](NoteView& v) { v.view.ed.SetBlockType(BlockType::Heading, 2); })},
        {Icon::ListBullet, "Bullets", on_note([](NoteView& v) { v.view.ed.SetBlockType(BlockType::Bullet); })},
        {Icon::Checklist, "Checklist", on_note([](NoteView& v) { v.view.ed.SetBlockType(BlockType::Todo); })},
        {Icon::Table, "Table", on_note([](NoteView& v) { v.view.ed.InsertTable(3, 3); })},
        {Icon::Quote, "Quote", on_note([](NoteView& v) { v.view.ed.SetBlockType(BlockType::Quote); })},
        {Icon::CodeBlock, "Code block", on_note([](NoteView& v) { v.view.ed.SetBlockType(BlockType::Code); })},
        {Icon::Link, "Link", [this, rel] { if (NoteView* v = View(rel)) OpenLinkDialog(*v); }},
        {Icon::Image, "Image", [this, rel] { if (NoteView* v = View(rel)) if (!PasteImage(*v)) Toast("Copy an image or take a screenshot first, then choose Image"); }},
    };
    radial_.Open(x, y, std::move(items));
    radial_fresh_ = true;
}

void AppCore::OpenHomeRadial(float x, float y) {
    using icons::Icon;
    std::vector<nexus::RadialItem> items = {
        {Icon::FilePlus, "New note", [this] { NewNoteIn(""); }},
        {Icon::Clock, "Daily note", [this] { OpenDaily(); }},
        {Icon::Search, "Search", [this] { OpenList(ListMode::Search); }},
        {Icon::Folder, "All files", [this] { GoWorkspace(); side_open_ = true; }},
        {Icon::Gear, "Settings", [this] { GoSettings(); }},
        {Icon::Sun, "Theme", [this] { ToggleTheme(); }},
    };
    radial_.Open(x, y, std::move(items));
    radial_fresh_ = true;
}

}  // namespace nt::notes
