// panes_dock.cpp - the docked window: split layout, tab strips,
// drag-to-dock, dividers.

#include <algorithm>
#include <cmath>

#include "notes/app.h"

namespace nt::notes {

namespace {
constexpr float kTabH = 36.0f;
constexpr float kDiv = 5.0f;
constexpr float kMinLeafW = 260.0f;
constexpr float kMinLeafH = 170.0f;

float MinOf(float avail, float want) { return std::min(want, avail * 0.5f); }
}  // namespace

std::string AppCore::TabTitle(const Panel& p) {
    std::string t = Vault::DisplayName(p.path);
    auto it = notes_.find(p.path);
    if (it != notes_.end() && it->second->view.ed.Modified()) t += " \xE2\x80\xA2";
    return t;
}

// Where a note opened from the file list should go: the focused pane when it shows notes, else any pane that does,
// else an empty pane, else the first pane.
DockNode* AppCore::NoteTargetLeaf() {
    DockNode* best = nullptr;
    DockNode* empty = nullptr;
    dock_.ForEachLeaf([&](DockNode& l) {
        bool has_note = false;
        for (int id : l.tabs) if (Panel* p = dock_.Find(id)) if (p->kind == PanelKind::Note) has_note = true;
        if (has_note && !best) best = &l;
        if (l.tabs.empty() && !empty) empty = &l;
    });
    DockNode* focused = dock_.focused();
    if (focused) {
        for (int id : focused->tabs) if (Panel* p = dock_.Find(id)) if (p->kind == PanelKind::Note) return focused;
    }
    if (best) return best;
    if (empty) return empty;
    return dock_.focused();
}

void AppCore::LayoutNode(DockNode* n, float x, float y, float w, float h) {
    n->x = x; n->y = y; n->w = w; n->h = h;
    if (n->leaf) return;
    if (n->horizontal) {
        const float avail = std::max(0.0f, w - kDiv);
        const float lo = MinOf(avail, kMinLeafW);
        const float aw = std::clamp(avail * n->ratio, lo, std::max(lo, avail - lo));
        LayoutNode(n->a.get(), x, y, aw, h);
        LayoutNode(n->b.get(), x + aw + kDiv, y, avail - aw, h);
    } else {
        const float avail = std::max(0.0f, h - kDiv);
        const float lo = MinOf(avail, kMinLeafH);
        const float ah = std::clamp(avail * n->ratio, lo, std::max(lo, avail - lo));
        LayoutNode(n->a.get(), x, y, w, ah);
        LayoutNode(n->b.get(), x, y + ah + kDiv, w, avail - ah);
    }
}

void AppCore::DrawAll(const Frame& f, float W, float H) {
    const theme::Palette& pal = *f.pal;
    leaves_.clear();
    tab_rects_.clear();
    const bool overlay = menu_.open || modal_ != ModalKind::None || radial_.open;
    const bool interact = !overlay && !drag_.active && !resizing_;
    constexpr float kTopBar = 48.0f;

    f.ui->DrawRect(0, 0, W, H, pal.bg);
    const float by = kTopBar, bh = std::max(0.0f, H - kTopBar);

    if (view_ == Screen::Home) {
        DrawHome(f, 0, by, W, bh, !overlay);
    } else if (view_ == Screen::Settings) {
        DrawSettings(f, 0, by, W, bh, !overlay);
    } else {
        float sx = 0.0f;
        if (side_open_) { DrawSidebar(f, 0, by, side_w_, bh, !overlay && !drag_.active && !resizing_); sx = side_w_; }
        LayoutNode(dock_.root(), sx, by, W - sx, bh);
        DrawNode(f, dock_.root(), interact);
        DrawDividers(f, dock_.root(), !overlay && !drag_.active && !side_resizing_);

        // ---- tab dragging ----
        if (drag_.pending && !drag_.active) {
            if (!raw_in_.mouse_down) drag_.pending = false;
            else if (std::hypot(raw_in_.mouse_x - drag_.sx, raw_in_.mouse_y - drag_.sy) > 7.0f) { drag_.active = true; drag_.pending = false; }
        }
        if (drag_.active) DrawDragOverlay(f);
    }
    DrawTopBar(f, W);   // drawn after the body so its shadow falls on the content

    if (radial_.open || radial_.k > 0.01f) {
        std::function<void()> act = radial_.Draw(*f.ui, pal, raw_in_, f.dt, W, H, radial_fresh_);
        radial_fresh_ = false;
        if (act) act();
    }
    DrawMenu(f, W, H);
    DrawModal(f, W, H);
    DrawToast(f, W, H);

    // Now that nothing points into the tree any more, apply the changes that can delete panes.
    if (!pending_close_.empty()) {
        for (int id : pending_close_) dock_.Close(id);
        pending_close_.clear();
    }
    if (pending_reset_) {
        pending_reset_ = false;
        ResetLayout();
    }
}

void AppCore::DrawNode(const Frame& f, DockNode* n, bool interact) {
    if (n->leaf) {
        leaves_.push_back(n);
        DrawLeaf(f, n, interact);
        return;
    }
    DrawNode(f, n->a.get(), interact);
    DrawNode(f, n->b.get(), interact);
}

void AppCore::DrawDividers(const Frame& f, DockNode* n, bool interact) {
    if (!n || n->leaf) return;
    const theme::Palette& pal = *f.pal;
    float dx, dy, dw, dh;
    if (n->horizontal) { dx = n->a->x + n->a->w; dy = n->y; dw = kDiv; dh = n->h; }
    else { dx = n->x; dy = n->a->y + n->a->h; dw = n->w; dh = kDiv; }
    // The grab area is a little wider than the line.
    const float pad = 3.0f;
    bool hovered = interact && Over(raw_in_, dx - pad, dy - pad, dw + pad * 2, dh + pad * 2);
    if (hovered || resizing_ == n) RequestCursor(n->horizontal ? CursorKind::ResizeEW : CursorKind::ResizeNS);
    if (hovered && raw_in_.pressed) resizing_ = n;
    const bool active = resizing_ == n;
    if (active) {
        if (!raw_in_.mouse_down) { resizing_ = nullptr; dock_dirty_ = true; }
        else if (n->horizontal) n->ratio = std::clamp((raw_in_.mouse_x - n->x) / std::max(1.0f, n->w - kDiv), 0.08f, 0.92f);
        else n->ratio = std::clamp((raw_in_.mouse_y - n->y) / std::max(1.0f, n->h - kDiv), 0.08f, 0.92f);
    }
    float t = f.hover->Track(2200000 + n->id, hovered || active, f.dt);
    ::nt::UiColor c = ::nt::LerpColor(pal.border_soft, pal.accent, active ? 1.0f : t * 0.7f);
    if (n->horizontal) f.ui->DrawRect(dx + 1.0f, dy, dw - 2.0f, dh, c);
    else f.ui->DrawRect(dx, dy + 1.0f, dw, dh - 2.0f, c);
    DrawDividers(f, n->a.get(), interact);
    DrawDividers(f, n->b.get(), interact);
}

void AppCore::DrawLeaf(const Frame& f, DockNode* leaf, bool interact) {
    const theme::Palette& pal = *f.pal;
    ::nt::UiRenderer& ui = *f.ui;
    // A press anywhere in a pane focuses it.
    if (interact && raw_in_.pressed && Over(raw_in_, leaf->x, leaf->y, leaf->w, leaf->h)) dock_.Focus(leaf);

    ui.DrawRect(leaf->x, leaf->y, leaf->w, leaf->h, pal.bg);
    DrawTabStrip(f, leaf, interact);

    ui.PushScissor(leaf->x, leaf->y + kTabH, leaf->w, leaf->h - kTabH);
    if (leaf->active >= 0 && dock_.Find(leaf->active)) DrawPanel(f, leaf, leaf->active, interact);
    else DrawEmptyLeaf(f, leaf, interact);
    ui.PopScissor();

    if (dock_.focused() == leaf && leaves_.size() > 1) {
        // thin accent line along the focused pane's top
        ui.DrawRect(leaf->x, leaf->y, leaf->w, 2.0f, pal.accent);
    }
}

void AppCore::DrawTabStrip(const Frame& f, DockNode* leaf, bool interact) {
    const theme::Palette& pal = *f.pal;
    ::nt::UiRenderer& ui = *f.ui;
    const ::nt::UiInput in = Masked(raw_in_, interact);
    const float x = leaf->x, y = leaf->y, w = leaf->w;
    ui.DrawRect(x, y, w, kTabH, pal.sidebar);
    ui.DrawRect(x, y + kTabH - 1.0f, w, 1.0f, pal.border_soft);

    // buttons on the right: split right, split down, new / menu
    const float bs = 26.0f, bg = 2.0f;
    float bx = x + w - 6.0f - bs * 3 - bg * 2;
    const float by = y + (kTabH - bs) * 0.5f;
    struct B { int id; icons::Icon icon; } buttons[3] = {{leaf->id * 10 + 1, icons::Icon::SplitH}, {leaf->id * 10 + 2, icons::Icon::SplitV}, {leaf->id * 10 + 3, icons::Icon::Plus}};
    for (int i = 0; i < 3; ++i) {
        const float px = bx + static_cast<float>(i) * (bs + bg);
        if (!widgets::DrawIconButton(ui, *f.hover, pal, 2100000 + buttons[i].id, px, by, bs, buttons[i].icon, in, f.dt)) continue;
        if (i < 2) {
            DockNode* fresh = dock_.Split(leaf, i == 0 ? Side::Right : Side::Bottom);
            if (fresh) { dock_.Focus(fresh); dock_dirty_ = true; }
        } else {
            ShowMenu(px - 170.0f, by + bs + 4.0f,
                     {{"New note", "Ctrl+N", true, false, [this] { NewNoteIn(""); }},
                      {"Open note...", "Ctrl+O", true, false, [this] { OpenQuickSwitcher(); }},
                      {"", "", true, true, nullptr},
                      {"Reset layout", "", true, false, [this] { pending_reset_ = true; }}},
                     230.0f);
        }
    }

    // tabs
    const float region = bx - (x + 6.0f) - 6.0f;
    float natural = 0.0f;
    std::vector<float> widths;
    for (int id : leaf->tabs) {
        Panel* p = dock_.Find(id);
        std::string title = p ? TabTitle(*p) : "";
        float tw = ui.MeasureText(title, type::kSm, Face::Regular) + 50.0f;
        widths.push_back(std::clamp(tw, 96.0f, 210.0f));
        natural += widths.back() + 2.0f;
    }
    if (natural > region && !widths.empty()) {
        float each = std::max(56.0f, region / static_cast<float>(widths.size()) - 2.0f);
        for (float& wv : widths) wv = std::min(wv, each);
    }
    float tx = x + 6.0f;
    int tab_i = 0;
    for (int id : leaf->tabs) {
        Panel* p = dock_.Find(id);
        if (!p) { ++tab_i; continue; }
        const float tw = widths[static_cast<size_t>(tab_i++)];
        const float th = kTabH - 6.0f, ty = y + 5.0f;
        const bool active = leaf->active == id;
        const bool hov = Over(in, tx, ty, tw, th);
        const bool close_hov = hov && Over(in, tx + tw - 24.0f, ty + 4.0f, 20.0f, th - 8.0f);
        if (hov) RequestCursor(drag_.active ? CursorKind::ResizeAll : CursorKind::Hand);
        float t = f.hover->Track(2000000 + id, hov, f.dt);
        ::nt::UiColor fill = active ? pal.bg : ::nt::LerpColor(Alpha(pal.surface_hover, 0.0f), pal.surface_hover, t);
        ui.DrawRoundedRect(tx, ty, tw, th + 2.0f, 8.0f, fill);
        if (active) ui.DrawRect(tx, ty + th - 6.0f, tw, 8.0f, pal.bg);  // blend the tab into the pane below

        std::string title = TabTitle(*p);
        std::string badge;
        ::nt::UiColor tc = active ? pal.text_primary : ::nt::LerpColor(pal.text_muted, pal.text_primary, t);
        if (!badge.empty()) ui.DrawText(tx + 10.0f, ty + (th - type::kSm) * 0.5f, badge, pal.accent, type::kSm);
        const float lead = badge.empty() ? 0.0f : 14.0f;
        ui.DrawText(tx + 10.0f + lead, ty + (th - type::kSm) * 0.5f, text::Ellipsize(ui, title, tw - 40.0f - lead, type::kSm, Face::Regular), tc, type::kSm,
                    active ? Face::Bold : Face::Regular);
        if (hov || active) {
            if (close_hov) ui.DrawCircle(tx + tw - 15.0f, ty + th * 0.5f, 9.0f, Alpha(pal.danger, 0.16f));
            icons::DrawIcon(ui, icons::Icon::Close, tx + tw - 15.0f, ty + th * 0.5f, 10.0f, close_hov ? pal.danger : pal.text_faint);
        }
        tab_rects_.push_back({id, Rect{tx, ty, tw, th}});

        if (hov && !close_hov && in.pressed) {
            leaf->active = id;
            dock_.Focus(leaf);
            drag_.pending = true; drag_.panel = id; drag_.sx = in.mouse_x; drag_.sy = in.mouse_y;
            dock_dirty_ = true;
        }
        if (close_hov && in.clicked) { pending_close_.push_back(id); dock_dirty_ = true; break; }  // closed after the frame is drawn
        tx += tw + 2.0f;
    }
}

void AppCore::DrawPanel(const Frame& f, DockNode* leaf, int panel_id, bool interact) {
    Panel* p = dock_.Find(panel_id);
    if (!p) return;
    const float x = leaf->x, y = leaf->y + kTabH, w = leaf->w, h = leaf->h - kTabH;
    NoteView* v = View(p->path);
    if (!v) { f.ui->DrawText(x + 20, y + 20, "This note could not be opened.", f.pal->text_muted, type::kBody); return; }
    DrawNotePane(f, *v, leaf, x, y, w, h, interact);
}

void AppCore::DrawEmptyLeaf(const Frame& f, DockNode* leaf, bool interact) {
    const theme::Palette& pal = *f.pal;
    ::nt::UiRenderer& ui = *f.ui;
    const ::nt::UiInput in = Masked(raw_in_, interact && Over(raw_in_, leaf->x, leaf->y, leaf->w, leaf->h));
    const float x = leaf->x, y = leaf->y + kTabH, w = leaf->w, h = leaf->h - kTabH;
    const float cw = std::min(w - 40.0f, 400.0f);
    const float cx = x + (w - cw) * 0.5f;
    float cy = y + std::max(24.0f, h * 0.16f);
    ui.DrawRoundedRect(cx + cw * 0.5f - 30.0f, cy, 60.0f, 60.0f, 18.0f, pal.accent_soft);
    icons::DrawIcon(ui, icons::Icon::File, cx + cw * 0.5f, cy + 30.0f, 28.0f, pal.accent_text);
    cy += 78.0f;
    const std::string head = "Nothing open here";
    ui.DrawText(cx + (cw - ui.MeasureText(head, type::kLg, Face::Bold)) * 0.5f, cy, head, pal.text_primary, type::kLg, Face::Bold);
    cy += 36.0f;
    const std::string sub = "Pick a note from the sidebar, start a new one, or drag a tab into this pane.";
    cy += DrawWrapped(ui, cx, cy, cw, sub, pal.text_muted, type::kBody) + 16.0f;
    widgets::ButtonSpec nb = Btn(2300000 + leaf->id, cx + cw * 0.5f - 96.0f, cy, 192, 40, "New note", widgets::ButtonStyle::Primary);
    nb.icon = icons::Icon::FilePlus;
    if (widgets::DrawButton(ui, *f.hover, pal, nb, in, f.dt)) NewNoteIn("");
    cy += 58.0f;
    int shown = 0;
    for (const std::string& rel : vault_.notes()) {
        if (shown >= 5 || cy + 46.0f > y + h) break;
        if (dock_.FindPanel(PanelKind::Note, rel)) continue;
        const bool hov = Over(in, cx, cy, cw, 38.0f);
        if (hov) RequestCursor(CursorKind::Hand);
        const float t = f.hover->Track(2310000 + shown, hov, f.dt);
        ui.DrawRoundedRect(cx, cy, cw, 38.0f, 10.0f, ::nt::LerpColor(pal.surface, pal.surface_hover, t));
        icons::DrawIcon(ui, icons::Icon::File, cx + 22.0f, cy + 19.0f, 15.0f, pal.text_faint);
        ui.DrawText(cx + 42.0f, cy + 11.0f, text::Ellipsize(ui, Vault::DisplayName(rel), cw - 60.0f, type::kSm), pal.text_primary, type::kSm);
        if (hov && in.clicked) OpenNote(rel, leaf);
        cy += 44.0f;
        ++shown;
    }
}

void AppCore::DrawDragOverlay(const Frame& f) {
    const theme::Palette& pal = *f.pal;
    ::nt::UiRenderer& ui = *f.ui;
    const float mx = raw_in_.mouse_x, my = raw_in_.mouse_y;
    DockNode* target = nullptr;
    for (DockNode* l : leaves_) if (Over(raw_in_, l->x, l->y, l->w, l->h)) target = l;

    Side side = Side::Center;
    int index = -1;
    Rect hl;
    if (target) {
        const bool in_strip = my < target->y + kTabH;
        if (in_strip) {
            side = Side::Center;
            index = 0;
            float line_x = target->x + 6.0f;
            int i = 0;
            for (int id : target->tabs) {
                for (auto& [pid, r] : tab_rects_) if (pid == id) {
                    if (mx > r.x + r.w * 0.5f) { index = i + 1; line_x = r.x + r.w + 1.0f; }
                    else if (i == 0) line_x = r.x - 1.0f;
                }
                ++i;
            }
            hl = {target->x, target->y + kTabH, target->w, target->h - kTabH};
            ui.DrawRect(line_x - 1.0f, target->y + 5.0f, 3.0f, kTabH - 10.0f, pal.accent);
        } else {
            const float cx0 = target->x, cy0 = target->y + kTabH, cw = target->w, ch = target->h - kTabH;
            const float fx = (mx - cx0) / std::max(1.0f, cw), fy = (my - cy0) / std::max(1.0f, ch);
            if (fx < 0.25f) { side = Side::Left; hl = {cx0, cy0, cw * 0.5f, ch}; }
            else if (fx > 0.75f) { side = Side::Right; hl = {cx0 + cw * 0.5f, cy0, cw * 0.5f, ch}; }
            else if (fy < 0.25f) { side = Side::Top; hl = {cx0, cy0, cw, ch * 0.5f}; }
            else if (fy > 0.75f) { side = Side::Bottom; hl = {cx0, cy0 + ch * 0.5f, cw, ch * 0.5f}; }
            else { side = Side::Center; hl = {cx0, cy0, cw, ch}; }
        }
        ui.DrawRoundedRect(hl.x + 4, hl.y + 4, hl.w - 8, hl.h - 8, 10.0f, Alpha(pal.accent, 0.20f));
        ui.DrawRoundedRectOutline(hl.x + 4, hl.y + 4, hl.w - 8, hl.h - 8, 10.0f, 2.0f, pal.accent);
    }
    if (Panel* p = dock_.Find(drag_.panel)) {
        std::string title = text::Ellipsize(ui, TabTitle(*p), 180.0f, type::kSm, Face::Bold);
        float tw = ui.MeasureText(title, type::kSm, Face::Bold) + 24.0f;
        ui.DrawShadow(mx + 12, my + 8, tw, 28, 8.0f, 10.0f, 0, 3, pal.shadow);
        ui.DrawRoundedRect(mx + 12, my + 8, tw, 28, 8.0f, pal.surface);
        ui.DrawRoundedRectOutline(mx + 12, my + 8, tw, 28, 8.0f, 1.0f, pal.accent);
        ui.DrawText(mx + 24, my + 15, title, pal.text_primary, type::kSm, Face::Bold);
    }
    if (!raw_in_.mouse_down) {  // released: drop
        if (target && dock_.Find(drag_.panel)) {
            dock_.Move(drag_.panel, target, side, index);
            dock_dirty_ = true;
        }
        drag_ = DragState{};
    }
}

}  // namespace nt::notes
