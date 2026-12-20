// panes_chrome.cpp - the slim top bar and the file sidebar (filter, sort, drag-to-reorder).

#include <algorithm>
#include <cmath>
#include <ctime>

#include "notes/app.h"

namespace nt::notes {

namespace {

constexpr float kTopBar = 48.0f;
constexpr float kSideRow = 30.0f;

std::string RelTime(long long when) {
    const long long now = static_cast<long long>(std::time(nullptr));
    long long d = std::max(0LL, now - when);
    if (d < 60) return "now";
    if (d < 3600) return std::to_string(d / 60) + "m";
    if (d < 86400) return std::to_string(d / 3600) + "h";
    if (d < 86400 * 14) return std::to_string(d / 86400) + "d";
    if (d < 86400 * 60) return std::to_string(d / (86400 * 7)) + "w";
    return std::to_string(d / (86400 * 30)) + "mo";
}

std::string SizeText(long long bytes) {
    if (bytes < 1024) return std::to_string(bytes) + " B";
    if (bytes < 1024 * 1024) return std::to_string(bytes / 1024) + " KB";
    return std::to_string(bytes / (1024 * 1024)) + " MB";
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string ParentOf(const std::string& rel) {
    const size_t slash = rel.rfind('/');
    return slash == std::string::npos ? std::string() : rel.substr(0, slash);
}

}  // namespace

// ---- top bar ------------------------------------------------------------------------------------------------------------

void AppCore::DrawTopBar(const Frame& f, float W) {
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    const bool overlay = menu_.open || modal_ != ModalKind::None || radial_.open;
    const ::nt::UiInput in = Masked(raw_in_, !overlay);

    ui.DrawShadow(0, 0, W, kTopBar, 0.0f, 10.0f, 0.0f, 2.0f, Alpha(pal.shadow, 0.35f));
    ui.DrawRect(0, 0, W, kTopBar, pal.sidebar);
    ui.DrawRect(0, kTopBar - 1.0f, W, 1.0f, pal.border_soft);

    // ---- left: sidebar toggle + brand ----
    float x = 10.0f;
    const float by = (kTopBar - 34.0f) * 0.5f;
    if (view_ == Screen::Workspace) {
        if (widgets::DrawIconButton(ui, *f.hover, pal, 61001, x, by, 34.0f, icons::Icon::Sidebar, in, f.dt, side_open_)) ToggleSidebar();
        x += 40.0f;
    }
    {
        const float bw = 138.0f;
        const bool hov = Over(in, x, by, bw, 34.0f);
        if (hov) RequestCursor(CursorKind::Hand);
        const float t = f.hover->Track(61002, hov, f.dt);
        ui.DrawRoundedRect(x, by, bw, 34.0f, 9.0f, LerpColor(Alpha(pal.surface_hover, 0.0f), pal.surface_hover, t));
        ui.DrawRoundedRect(x + 6.0f, by + 5.0f, 24.0f, 24.0f, 7.0f, pal.accent);
        ui.DrawText(x + 6.0f + (24.0f - ui.MeasureText("M", 14.0f, Face::Bold)) * 0.5f, by + 9.0f, "M", pal.on_accent, 14.0f, Face::Bold);
        ui.DrawText(x + 38.0f, by + (34.0f - type::kMd) * 0.5f, "MDCraft", pal.text_primary, type::kMd, Face::Bold);
        if (hov && in.clicked) GoHome();
        x += bw + 4.0f;
    }
    const float left_end = x;

    // ---- right: new note, theme, settings ----
    float rx = W - 10.0f;
    {
        const bool compact = W < 760.0f;
        widgets::ButtonSpec nb = Btn(61010, 0, by, compact ? 34.0f : 112.0f, 34.0f, compact ? "" : "New note", widgets::ButtonStyle::Primary);
        nb.icon = icons::Icon::FilePlus;
        rx -= nb.w;
        nb.x = rx;
        if (widgets::DrawButton(ui, *f.hover, pal, nb, in, f.dt)) NewNoteIn("");
        rx -= 8.0f;
    }
    rx -= 34.0f;
    if (widgets::DrawIconButton(ui, *f.hover, pal, 61012, rx, by, 34.0f, icons::Icon::Gear, in, f.dt, view_ == Screen::Settings)) {
        if (view_ == Screen::Settings) view_ = prev_view_ == Screen::Settings ? Screen::Home : prev_view_;
        else GoSettings();
    }
    rx -= 4.0f + 34.0f;
    if (widgets::DrawIconButton(ui, *f.hover, pal, 61011, rx, by, 34.0f, theme_.mode() == theme::Mode::Dark ? icons::Icon::Sun : icons::Icon::Moon, in, f.dt)) ToggleTheme();
    const float right_start = rx;

    // ---- centre: search pill ----
    const float avail = right_start - left_end - 32.0f;
    const float pw = std::min(440.0f, std::min(W * 0.4f, avail));
    if (pw >= 150.0f) {
        const float px = std::clamp((W - pw) * 0.5f, left_end + 16.0f, right_start - 16.0f - pw), py = 8.0f;
        const bool hov = Over(in, px, py, pw, 32.0f);
        if (hov) RequestCursor(CursorKind::Hand);
        const float t = f.hover->Track(61020, hov, f.dt);
        ui.DrawRoundedRect(px, py, pw, 32.0f, 10.0f, LerpColor(pal.surface_alt, pal.surface_hover, t));
        ui.DrawRoundedRectOutline(px, py, pw, 32.0f, 10.0f, 1.0f, LerpColor(pal.border_soft, pal.border, t));
        icons::DrawIcon(ui, icons::Icon::Search, px + 18.0f, py + 16.0f, 15.0f, pal.text_muted);
        ui.DrawText(px + 34.0f, py + (32.0f - type::kSm) * 0.5f, "Search notes...", pal.text_faint, type::kSm);
        if (pw > 300.0f) {
            const std::string hint = "Ctrl+Shift+F";
            const float hw = ui.MeasureText(hint, type::kXs) + 14.0f;
            ui.DrawRoundedRect(px + pw - hw - 8.0f, py + 6.0f, hw, 20.0f, 6.0f, pal.surface);
            ui.DrawText(px + pw - hw - 1.0f, py + 10.0f, hint, pal.text_faint, type::kXs);
        }
        if (hov && in.clicked) OpenList(ListMode::Search);
    }
}

// ---- sidebar --------------------------------------------------------------------------------------------------------------

void AppCore::DrawSidebar(const Frame& f, float x, float y, float w, float h, bool interact) {
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    const ::nt::UiInput in = Masked(f.in, interact);
    ui.DrawRect(x, y, w, h, pal.sidebar);
    ui.DrawRect(x + w - 1.0f, y, 1.0f, h, pal.border_soft);
    if (interact && f.in.pressed && Over(f.in, x, y, w, h)) press_focus_ = nullptr;

    // ---- resize handle on the right edge ----
    {
        const bool hov = interact && Over(f.in, x + w - 4.0f, y, 8.0f, h);
        if (hov || side_resizing_) RequestCursor(CursorKind::ResizeEW);
        if (hov && f.in.pressed) side_resizing_ = true;
        if (side_resizing_) {
            if (f.in.mouse_down) side_w_ = std::clamp(f.in.mouse_x - x, 190.0f, 460.0f);
            else { side_resizing_ = false; dock_dirty_ = true; }
            ui.DrawRect(x + w - 2.0f, y, 2.0f, h, pal.accent);
        } else if (hov) {
            ui.DrawRect(x + w - 2.0f, y, 2.0f, h, Alpha(pal.accent, 0.6f));
        }
    }

    // ---- header: vault name + actions ----
    const std::string vault_name = vault_.root().filename().u8string();
    icons::DrawIcon(ui, icons::Icon::Book, x + 24.0f, y + 25.0f, 15.0f, pal.accent_text);
    ui.DrawText(x + 40.0f, y + 25.0f - type::kSm * 0.5f, text::Ellipsize(ui, vault_name, w - 150.0f, type::kSm, Face::Bold), pal.text_primary, type::kSm, Face::Bold);
    {
        float bx = x + w - 10.0f - 28.0f;
        if (widgets::DrawIconButton(ui, *f.hover, pal, 62001, bx, y + 11.0f, 28.0f, icons::Icon::Sort, in, f.dt)) {
            std::vector<MenuItem> items;
            const SortMode modes[] = {SortMode::Name, SortMode::Modified, SortMode::Created, SortMode::Size, SortMode::Manual};
            for (SortMode m : modes) {
                const bool on = settings_.sort == m;
                items.push_back({std::string(on ? "\xE2\x80\xA2  " : "     ") + (m == SortMode::Manual ? "Manual (drag to arrange)" : std::string("By ") + Lower(SortName(m))), "", true, false, [this, m] { SetSort(m); }});
            }
            items.push_back({"", "", true, true, nullptr});
            items.push_back({std::string(settings_.sort_descending ? "\xE2\x80\xA2  " : "     ") + "Reverse order", "", settings_.sort != SortMode::Manual, false,
                             [this] { settings_.sort_descending = !settings_.sort_descending; ApplySettings(true); SaveSettings(); }});
            items.push_back({std::string(settings_.folders_first ? "\xE2\x80\xA2  " : "     ") + "Folders first", "", true, false,
                             [this] { settings_.folders_first = !settings_.folders_first; ApplySettings(true); SaveSettings(); }});
            ShowMenu(bx - 150.0f, y + 44.0f, std::move(items), 250.0f);
        }
        bx -= 30.0f;
        if (widgets::DrawIconButton(ui, *f.hover, pal, 62002, bx, y + 11.0f, 28.0f, icons::Icon::FolderPlus, in, f.dt)) NewFolderIn("");
        bx -= 30.0f;
        if (widgets::DrawIconButton(ui, *f.hover, pal, 62003, bx, y + 11.0f, 28.0f, icons::Icon::FilePlus, in, f.dt)) NewNoteIn("");
    }

    // ---- filter ----
    side_filter_.active = focus_ == &side_filter_;
    DrawField(f, side_filter_, x + 12.0f, y + 50.0f, w - 24.0f, 32.0f, "Filter files...", in);
    const std::string filter = Lower(side_filter_.buffer);

    // ---- footer: home + settings ----
    const float foot_h = 52.0f;
    ui.DrawRect(x, y + h - foot_h, w - 1.0f, 1.0f, pal.border_soft);
    {
        widgets::ButtonSpec hb = Btn(62010, x + 10.0f, y + h - foot_h + 10.0f, (w - 28.0f) * 0.5f, 32.0f, "Home", widgets::ButtonStyle::Ghost);
        hb.icon = icons::Icon::Home; hb.align_left = true; hb.left_pad = 10.0f;
        if (widgets::DrawButton(ui, *f.hover, pal, hb, in, f.dt)) GoHome();
        widgets::ButtonSpec sb = Btn(62011, x + 18.0f + (w - 28.0f) * 0.5f, y + h - foot_h + 10.0f, (w - 28.0f) * 0.5f, 32.0f, "Settings", widgets::ButtonStyle::Ghost);
        sb.icon = icons::Icon::Gear; sb.align_left = true; sb.left_pad = 10.0f;
        if (widgets::DrawButton(ui, *f.hover, pal, sb, in, f.dt)) GoSettings();
    }

    // ---- the list ----
    const float ly = y + 92.0f, lh = h - 92.0f - foot_h;
    const std::string active_rel = [&] {
        DockNode* l = dock_.focused();
        if (l && l->active >= 0) if (Panel* p = dock_.Find(l->active)) if (p->kind == PanelKind::Note) return p->path;
        return std::string();
    }();

    struct Row { const TreeNode* node; float y0 = 0, y1 = 0; bool open = false; };
    std::vector<Row> rows;
    {
        int skip_depth = -1;
        for (const TreeNode& n : vault_.tree()) {
            if (!filter.empty()) {
                if (n.is_dir || Lower(n.name).find(filter) == std::string::npos) continue;
                rows.push_back({&n});
                continue;
            }
            if (skip_depth >= 0 && n.depth > skip_depth) continue;
            skip_depth = -1;
            const bool open = n.is_dir && expanded_.count(n.rel) > 0;
            if (n.is_dir && !open) skip_depth = n.depth;
            Row r{&n};
            r.open = open;
            rows.push_back(r);
        }
    }
    const bool filtering = !filter.empty();
    scroller_.Begin(ui, files_scroll_, x, ly, w - 1.0f, lh, in, f.wheel);
    float cy = ly + 4.0f - files_scroll_.offset.value;
    for (Row& r : rows) { r.y0 = cy; r.y1 = cy + kSideRow; cy += kSideRow + (filtering ? 8.0f : 0.0f); }
    // a folder's block ends where the next row at its depth (or shallower) starts
    for (size_t i = 0; i < rows.size(); ++i) {
        size_t j = i + 1;
        while (j < rows.size() && rows[j].node->depth > rows[i].node->depth) ++j;
        rows[i].y1 = j < rows.size() ? rows[j].y0 : cy;
        if (!rows[i].node->is_dir || !rows[i].open) rows[i].y1 = rows[i].y0 + kSideRow;
    }

    ui.PushScissor(x, ly, w - 1.0f, lh);
    const bool in_list = Over(in, x, ly, w, lh);
    bool row_hit = false;
    bool click_consumed = false;

    // reorder bookkeeping: siblings of the dragged row (same folder), in their current order
    std::vector<size_t> siblings;
    size_t from_sib = 0;
    if (reorder_.active) {
        for (size_t i = 0; i < rows.size(); ++i)
            if (ParentOf(rows[i].node->rel) == reorder_.dir) {
                if (rows[i].node->rel == reorder_.rel) from_sib = siblings.size();
                siblings.push_back(i);
            }
        int target = 0;
        for (size_t k = 0; k < siblings.size(); ++k) {
            const Row& r = rows[siblings[k]];
            if (in.mouse_y > (r.y0 + r.y1) * 0.5f && k != from_sib) target = static_cast<int>(k) + 1;
        }
        // moving down past the row itself: the slot index counts it, so land after the neighbour
        reorder_.target = std::clamp(target, 0, static_cast<int>(siblings.size()));
    }

    for (size_t i = 0; i < rows.size(); ++i) {
        const TreeNode& n = *rows[i].node;
        const Row& r = rows[i];
        const float rx = x + 8.0f, rw = w - 18.0f;
        if (r.y0 + kSideRow < ly || r.y0 > ly + lh) continue;
        const bool hov = in_list && Over(in, rx, r.y0, rw, kSideRow) && !reorder_.active;
        const bool sel = !n.is_dir && n.rel == active_rel;
        const bool dragged = reorder_.active && n.rel == reorder_.rel;
        const float t = f.hover->Track(440000 + static_cast<int>(i), hov, f.dt);
        if (hov) RequestCursor(CursorKind::Hand);
        const UiColor base = sel ? pal.accent_soft : LerpColor(Alpha(pal.surface_hover, 0.0f), pal.surface_hover, t);
        ui.DrawRoundedRect(rx, r.y0 + 1.0f, rw, kSideRow - 2.0f, 8.0f, dragged ? Alpha(pal.surface_hover, 0.4f) : base);
        const float ix = rx + 8.0f + static_cast<float>(n.depth) * 16.0f;
        const float my = r.y0 + kSideRow * 0.5f;
        float tx = ix;
        if (n.is_dir) {
            icons::DrawIcon(ui, r.open ? icons::Icon::ChevronDown : icons::Icon::ChevronRight, ix + 6.0f, my, 11.0f, pal.text_faint);
            icons::DrawIcon(ui, icons::Icon::Folder, ix + 26.0f, my, 15.0f, pal.accent_text);
            tx = ix + 42.0f;
        } else {
            icons::DrawIcon(ui, icons::Icon::File, ix + 10.0f, my, 14.0f, sel ? pal.accent_text : pal.text_faint);
            tx = ix + 26.0f;
        }
        // right-aligned detail matching the sort order
        std::string detail;
        if (!n.is_dir && !filtering) {
            if (settings_.sort == SortMode::Modified) detail = RelTime(n.mtime);
            else if (settings_.sort == SortMode::Created) detail = RelTime(n.ctime);
            else if (settings_.sort == SortMode::Size) detail = SizeText(n.size);
        }
        float tail = 6.0f;
        if (!detail.empty()) {
            const float dw = ui.MeasureText(detail, type::kXs);
            ui.DrawText(rx + rw - 8.0f - dw, my - type::kXs * 0.5f, detail, pal.text_faint, type::kXs);
            tail = dw + 14.0f;
        }
        const Face face = n.is_dir ? Face::Bold : Face::Regular;
        ui.DrawText(tx, my - type::kSm * 0.5f, text::Ellipsize(ui, n.name, rx + rw - tx - tail, type::kSm, face),
                    sel ? pal.accent_text : (n.is_dir ? pal.text_primary : pal.text_muted), type::kSm, face);
        if (filtering) {
            const std::string where = ParentOf(n.rel);
            if (!where.empty()) ui.DrawText(tx, my + 4.0f, text::Ellipsize(ui, where, rx + rw - tx - 8.0f, type::kXs), pal.text_faint, type::kXs);
        }

        if (!hov) continue;
        row_hit = true;
        if (in.pressed && !filtering && vault_.sort.mode != -1) {   // maybe the start of a drag
            reorder_.pending = true;
            reorder_.rel = n.rel;
            reorder_.dir = ParentOf(n.rel);
            reorder_.sx = in.mouse_x;
            reorder_.sy = in.mouse_y;
        }
        if (in.clicked && !click_consumed) {
            selected_rel_ = n.rel;
            if (n.is_dir) { if (r.open) expanded_.erase(n.rel); else expanded_.insert(n.rel); dock_dirty_ = true; }
            else OpenNote(n.rel);
        }
        if (in.right_clicked) {
            const std::string rel = n.rel;
            const bool is_dir = n.is_dir;
            std::vector<MenuItem> items;
            if (is_dir) {
                items.push_back({"New note here", "", true, false, [this, rel] { NewNoteIn(rel); }});
                items.push_back({"New folder here", "", true, false, [this, rel] { NewFolderIn(rel); }});
            } else {
                items.push_back({"Open", "", true, false, [this, rel] { OpenNote(rel); }});
                items.push_back({"Copy as Markdown", "", true, false, [this, rel] {
                    std::string text;
                    if (vault_.Read(rel, &text) && set_clipboard) { set_clipboard(text); Toast("Markdown copied to clipboard"); }
                }});
            }
            items.push_back({"Rename", "F2", true, false, [this, rel] {
                modal_ = ModalKind::Rename; modal_target_ = rel;
                modal_field_.buffer = Vault::DisplayName(rel); modal_field_.caret = modal_field_.buffer.size();
                modal_field_.SelectAll(); focus_ = &modal_field_;
            }});
            items.push_back({"Delete", "", true, false, [this, rel] { modal_ = ModalKind::ConfirmDelete; modal_target_ = rel; focus_ = nullptr; }});
            ShowMenu(in.mouse_x, in.mouse_y, std::move(items), 210.0f);
        }
    }

    // ---- drag to reorder ----
    if (reorder_.pending && !reorder_.active) {
        if (!f.in.mouse_down) reorder_.pending = false;
        else if (std::hypot(f.in.mouse_x - reorder_.sx, f.in.mouse_y - reorder_.sy) > 6.0f) { reorder_.active = true; reorder_.pending = false; }
    }
    if (reorder_.active) {
        RequestCursor(CursorKind::ResizeAll);
        // the row being carried
        const float gy = f.in.mouse_y - kSideRow * 0.5f;
        ui.DrawShadow(x + 8.0f, gy, w - 18.0f, kSideRow, 8.0f, 14.0f, 0.0f, 5.0f, pal.shadow);
        ui.DrawRoundedRect(x + 8.0f, gy, w - 18.0f, kSideRow, 8.0f, pal.surface);
        ui.DrawRoundedRectOutline(x + 8.0f, gy, w - 18.0f, kSideRow, 8.0f, 1.0f, pal.accent);
        icons::DrawIcon(ui, icons::Icon::Grip, x + 22.0f, gy + kSideRow * 0.5f, 14.0f, pal.accent_text);
        ui.DrawText(x + 40.0f, gy + (kSideRow - type::kSm) * 0.5f, text::Ellipsize(ui, Vault::DisplayName(reorder_.rel), w - 70.0f, type::kSm, Face::Bold), pal.text_primary, type::kSm, Face::Bold);
        // insertion marker
        if (!siblings.empty()) {
            const int tg = reorder_.target;
            const float my_y = tg >= static_cast<int>(siblings.size()) ? rows[siblings.back()].y1 : rows[siblings[static_cast<size_t>(tg)]].y0;
            const float depth_x = x + 8.0f + static_cast<float>(rows[siblings[0]].node->depth) * 16.0f;
            ui.DrawRoundedRect(depth_x, my_y - 1.5f, w - 26.0f - static_cast<float>(rows[siblings[0]].node->depth) * 16.0f, 3.0f, 1.5f, pal.accent);
            ui.DrawCircle(depth_x, my_y, 4.0f, pal.accent);
        }
        if (!f.in.mouse_down) {
            click_consumed = true;
            if (!siblings.empty()) {
                std::vector<std::string> names;
                for (size_t k : siblings) {
                    const std::string& rel = rows[k].node->rel;
                    names.push_back(rel.substr(rel.rfind('/') == std::string::npos ? 0 : rel.rfind('/') + 1));
                }
                const std::string moved = names[from_sib];
                names.erase(names.begin() + static_cast<long>(from_sib));
                size_t at = static_cast<size_t>(reorder_.target);
                if (at > from_sib) --at;
                at = std::min(at, names.size());
                names.insert(names.begin() + static_cast<long>(at), moved);
                if (at != from_sib || settings_.sort != SortMode::Manual) CommitReorder(reorder_.dir, names);
            }
            reorder_ = ReorderState{};
        }
    } else if (!f.in.mouse_down) {
        reorder_.pending = false;
    }

    if (rows.empty()) {
        const char* msg = filtering ? "No files match" : "No notes yet";
        ui.DrawText(x + 20.0f, ly + 18.0f, msg, pal.text_faint, type::kSm);
    }
    if (in_list && !row_hit && in.right_clicked) {
        ShowMenu(in.mouse_x, in.mouse_y,
                 {{"New note", "Ctrl+N", true, false, [this] { NewNoteIn(""); }},
                  {"New folder", "", true, false, [this] { NewFolderIn(""); }}},
                 210.0f);
    }
    ui.PopScissor();
    scroller_.End(ui, pal, files_scroll_, cy + files_scroll_.offset.value - ly + 8.0f, f.dt);
}

}  // namespace nt::notes
