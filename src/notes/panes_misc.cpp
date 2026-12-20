// panes_misc.cpp - the file list, popup menus, toast and dialogs (rename, new folder, quick open, link, delete).

#include <cmath>

#include "notes/app.h"

namespace nt::notes {

namespace {
constexpr float kRowH = 28.0f;
constexpr float kHeadH = 40.0f;
}  // namespace

bool AppCore::DrawField(const Frame& f, widgets::TextEditSession& s, float x, float y, float w, float h, const std::string& placeholder,
                        const ::nt::UiInput& in) {
    const theme::Palette& pal = *f.pal;
    const bool focused = focus_ == &s;
    f.ui->DrawRoundedRect(x, y, w, h, 8.0f, pal.surface_alt);
    f.ui->DrawRoundedRectOutline(x, y, w, h, 8.0f, 1.0f, focused ? pal.accent : pal.border_soft);
    const bool inside = Over(in, x, y, w, h);
    if (inside) RequestCursor(CursorKind::IBeam);
    if (in.pressed && inside) press_focus_ = &s;
    widgets::DrawTextArea(*f.ui, pal, x, y - 4.0f, w, h + 8.0f, s, placeholder, in, f.dt);
    return inside;
}

// ---- file list ----------------------------------------------------------------------------------------------------

void AppCore::DrawMenu(const Frame& f, float W, float H) {
    if (!menu_.open) return;
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    float mh = 8.0f;
    for (const MenuItem& it : menu_.items) mh += it.separator ? 9.0f : 32.0f;
    const float mw = std::min(menu_.w, W - 16.0f);
    const float mx = std::clamp(menu_.x, 8.0f, std::max(8.0f, W - mw - 8.0f));
    const float my = std::clamp(menu_.y, 8.0f, std::max(8.0f, H - mh - 8.0f));
    ui.DrawShadow(mx, my, mw, mh, 10.0f, 22.0f, 0.0f, 8.0f, pal.shadow);
    ui.DrawRoundedRect(mx, my, mw, mh, 10.0f, pal.surface);
    ui.DrawRoundedRectOutline(mx, my, mw, mh, 10.0f, 1.0f, pal.border);
    float cy = my + 4.0f;
    int i = 0;
    std::function<void()> to_run;
    for (const MenuItem& it : menu_.items) {
        if (it.separator) { ui.DrawRect(mx + 10.0f, cy + 4.0f, mw - 20.0f, 1.0f, pal.border_soft); cy += 9.0f; ++i; continue; }
        const bool hov = it.enabled && Over(raw_in_, mx + 4.0f, cy, mw - 8.0f, 32.0f);
        if (hov) RequestCursor(CursorKind::Hand);
        const float t = f.hover->Track(300000 + i, hov, f.dt);
        ui.DrawRoundedRect(mx + 4.0f, cy, mw - 8.0f, 32.0f, 6.0f, LerpColor(Alpha(pal.surface_hover, 0.0f), pal.surface_hover, t));
        const float hw = it.hint.empty() ? 0.0f : ui.MeasureText(it.hint, type::kXs) + 12.0f;
        ui.DrawText(mx + 14.0f, cy + 8.0f, text::Ellipsize(ui, it.label, mw - 28.0f - hw, type::kSm), it.enabled ? pal.text_primary : pal.text_muted, type::kSm);
        if (!it.hint.empty()) ui.DrawText(mx + mw - 14.0f - ui.MeasureText(it.hint, type::kXs), cy + 10.0f, it.hint, pal.text_faint, type::kXs);
        if (hov && raw_in_.clicked && !menu_.just_opened) to_run = it.action;
        cy += 32.0f;
        ++i;
    }
    const bool outside = !Over(raw_in_, mx, my, mw, mh);
    if ((raw_in_.clicked || raw_in_.right_clicked) && !menu_.just_opened && (outside || to_run)) {
        menu_.open = false;
        if (to_run) to_run();
    }
    menu_.just_opened = false;
}

void AppCore::DrawToast(const Frame& f, float W, float H) {
    if (toast_time_ <= 0.0f || toast_.empty()) return;
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    const float a = std::min(1.0f, toast_time_ * 2.0f);
    const float maxw = std::min(W - 40.0f, 620.0f);
    const float tw = std::min(maxw, ui.MeasureText(toast_, type::kSm, Face::Bold) + 40.0f);
    const float th = DrawWrapped(ui, 0, 0, tw - 36.0f, toast_, pal.text_primary, type::kSm, Face::Bold, false) + 24.0f;
    const float x = (W - tw) * 0.5f, y = H - th - 40.0f;
    ui.DrawShadow(x, y, tw, th, 12.0f, 18.0f, 0.0f, 6.0f, Alpha(pal.shadow, a));
    ui.DrawRoundedRect(x, y, tw, th, 12.0f, Alpha(pal.surface, a));
    ui.DrawRoundedRectOutline(x, y, tw, th, 12.0f, 1.0f, Alpha(pal.accent, a));
    DrawWrapped(ui, x + 18.0f, y + 12.0f, tw - 36.0f, toast_, Alpha(pal.text_primary, a), type::kSm, Face::Bold);
}

void AppCore::DrawModal(const Frame& f, float W, float H) {
    if (modal_ == ModalKind::None) { last_modal_ = ModalKind::None; return; }
    // The click that opened a dialog arrives in the same frame; it must not count as "click outside".
    const bool fresh = modal_ != last_modal_;
    last_modal_ = modal_;
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    ui.DrawRect(0, 0, W, H, {0.0f, 0.0f, 0.0f, 0.5f});
    const ::nt::UiInput in = (menu_.open || fresh) ? Blocked(raw_in_) : raw_in_;

    auto frame_box = [&](float mx, float my, float mw, float mh) {
        ui.DrawShadow(mx, my, mw, mh, 14.0f, 30.0f, 0.0f, 10.0f, pal.shadow);
        ui.DrawRoundedRect(mx, my, mw, mh, 14.0f, pal.surface);
        ui.DrawRoundedRectOutline(mx, my, mw, mh, 14.0f, 1.0f, pal.border);
    };
    auto close_if_outside = [&](float mx, float my, float mw, float mh) {
        if (raw_in_.clicked && !fresh && !Over(raw_in_, mx, my, mw, mh) && !menu_.open) { modal_ = ModalKind::None; focus_ = nullptr; }
    };

    if (modal_ == ModalKind::QuickOpen) {
        const float mw = std::min(560.0f, W - 32.0f);
        const float mx = (W - mw) * 0.5f, my = std::max(24.0f, H * 0.16f);
        if (last_quick_query_ != modal_field_.buffer) {
            last_quick_query_ = modal_field_.buffer;
            quick_hits_ = QuickMatches();
            quick_sel_ = 0;
        }
        const int n = static_cast<int>(quick_hits_.size());
        quick_sel_ = n ? std::clamp(quick_sel_, 0, n - 1) : 0;
        const float rows_h = n ? static_cast<float>(n) * 34.0f + 8.0f : 44.0f;
        const float mh = 70.0f + rows_h;
        frame_box(mx, my, mw, mh);
        DrawField(f, modal_field_, mx + 16.0f, my + 14.0f, mw - 32.0f, 40.0f, "Open a note...", in);
        float cy = my + 66.0f;
        if (!n) {
            ui.DrawText(mx + 22.0f, cy + 12.0f, modal_field_.buffer.empty() ? "No notes yet" : "No match - press Enter to create this note", pal.text_faint, type::kSm);
        }
        for (int i = 0; i < n; ++i) {
            const std::string& rel = quick_hits_[static_cast<size_t>(i)];
            const bool hov = Over(in, mx + 8.0f, cy, mw - 16.0f, 34.0f);
            if (hov && (std::fabs(in.mouse_x - raw_in_.mouse_x) < 1.0f)) { /* hover only affects highlight below */ }
            const bool sel = i == quick_sel_;
            ui.DrawRoundedRect(mx + 8.0f, cy, mw - 16.0f, 34.0f, 8.0f, sel ? pal.accent_soft : (hov ? pal.surface_hover : Alpha(pal.surface, 0.0f)));
            const std::string name = Vault::DisplayName(rel);
            ui.DrawText(mx + 20.0f, cy + 9.0f, text::Ellipsize(ui, name, mw * 0.55f, type::kSm, Face::Bold), pal.text_primary, type::kSm, Face::Bold);
            const size_t slash = rel.rfind('/');
            if (slash != std::string::npos) {
                const float nw = std::min(mw * 0.55f, ui.MeasureText(name, type::kSm, Face::Bold));
                ui.DrawText(mx + 32.0f + nw, cy + 10.0f, text::Ellipsize(ui, rel.substr(0, slash), mw - nw - 70.0f, type::kXs), pal.text_faint, type::kXs);
            }
            if (hov && in.clicked) { quick_sel_ = i; Submit(); return; }
            cy += 34.0f;
        }
        close_if_outside(mx, my, mw, mh);
        return;
    }

    if (modal_ == ModalKind::List) {
        const float mw = std::min(640.0f, W - 32.0f);
        const float mx = (W - mw) * 0.5f, my = std::max(24.0f, H * 0.14f);
        if (last_list_query_ != modal_field_.buffer) RebuildList();
        const int n = static_cast<int>(list_items_.size());
        list_sel_ = n ? std::clamp(list_sel_, 0, n - 1) : 0;
        constexpr int kVisible = 10;
        const int first = std::clamp(list_sel_ - (kVisible - 1), 0, std::max(0, n - kVisible));
        const int shown = std::min(kVisible, n - first);
        const float rows_h = shown > 0 ? static_cast<float>(shown) * 36.0f + 8.0f : 44.0f;
        const float mh = 70.0f + rows_h;
        frame_box(mx, my, mw, mh);
        const char* hint = list_mode_ == ListMode::Search ? "Search all notes..." : list_mode_ == ListMode::Backlinks ? "Notes that link here (type to filter)..."
                         : list_mode_ == ListMode::Outline ? "Jump to a heading..." : list_mode_ == ListMode::Tags ? "Find a tag..." : "Type a command...";
        DrawField(f, modal_field_, mx + 16.0f, my + 14.0f, mw - 32.0f, 40.0f, hint, in);
        float cy = my + 66.0f;
        if (n == 0) {
            const char* msg = list_mode_ == ListMode::Search ? (modal_field_.buffer.empty() ? "Type to search the text of every note" : "No notes match")
                            : list_mode_ == ListMode::Backlinks ? "No other note links to this one yet (link with [[Note name]])"
                            : list_mode_ == ListMode::Outline ? "This note has no headings yet" : list_mode_ == ListMode::Tags ? "No #tags yet - type #idea anywhere in a note" : "No matching command";
            ui.DrawText(mx + 22.0f, cy + 12.0f, msg, pal.text_faint, type::kSm);
        }
        for (int i = first; i < first + shown; ++i) {
            const ListItem& it = list_items_[static_cast<size_t>(i)];
            const bool hov = Over(in, mx + 8.0f, cy, mw - 16.0f, 36.0f);
            const bool sel = i == list_sel_;
            ui.DrawRoundedRect(mx + 8.0f, cy, mw - 16.0f, 36.0f, 8.0f, sel ? pal.accent_soft : (hov ? pal.surface_hover : Alpha(pal.surface, 0.0f)));
            const float tx = mx + 20.0f + static_cast<float>(it.indent) * 14.0f;
            const bool commands = list_mode_ == ListMode::Commands;
            const float title_max = commands ? mw - 200.0f : mw * 0.42f;
            const std::string title = text::Ellipsize(ui, it.title, title_max, type::kSm, Face::Bold);
            ui.DrawText(tx, cy + 10.0f, title, pal.text_primary, type::kSm, Face::Bold);
            if (!it.sub.empty()) {
                if (commands || list_mode_ == ListMode::Outline || list_mode_ == ListMode::Tags) {
                    ui.DrawText(mx + mw - 20.0f - ui.MeasureText(it.sub, type::kXs), cy + 12.0f, it.sub, pal.text_faint, type::kXs);
                } else {
                    const float sx = tx + ui.MeasureText(title, type::kSm, Face::Bold) + 14.0f;
                    ui.DrawText(sx, cy + 11.0f, text::Ellipsize(ui, it.sub, mx + mw - 20.0f - sx, type::kXs), pal.text_faint, type::kXs);
                }
            }
            if (hov && in.clicked) { list_sel_ = i; Submit(); return; }
            cy += 36.0f;
        }
        close_if_outside(mx, my, mw, mh);
        return;
    }

    const float mw = std::min(440.0f, W - 32.0f);
    const float mh = modal_ == ModalKind::ConfirmDelete ? 196.0f : 168.0f;
    const float mx = (W - mw) * 0.5f, my = std::max(24.0f, H * 0.3f);
    frame_box(mx, my, mw, mh);

    if (modal_ == ModalKind::ConfirmDelete) {
        ui.DrawText(mx + 22.0f, my + 20.0f, "Delete this?", pal.text_primary, type::kMd, Face::Bold);
        DrawWrapped(ui, mx + 22.0f, my + 54.0f, mw - 44.0f,
                    "\"" + Vault::DisplayName(modal_target_) + "\" will be moved to the .trash folder inside your vault, so you can still get it back. Press and hold the red button to confirm.",
                    pal.text_muted, type::kSm);
        if (widgets::DrawButton(ui, *f.hover, pal, Btn(450010, mx + 22.0f, my + mh - 56.0f, 100, 40, "Cancel", widgets::ButtonStyle::Secondary), in, f.dt)) modal_ = ModalKind::None;
        nexus::HoldState& hold = holds_[450011];
        if (nexus::HoldConfirm(ui, pal, hold, mx + mw - 22.0f - 200.0f, my + mh - 56.0f, 200.0f, 40.0f, "Hold to delete", "Deleting...", in, f.dt, 0.8f)) {
            const std::string rel = modal_target_;
            modal_ = ModalKind::None;
            DeleteEntry(rel);
        }
        close_if_outside(mx, my, mw, mh);
        return;
    }

    const char* title = modal_ == ModalKind::Rename ? "Rename" : (modal_ == ModalKind::NewFolder ? "New folder" : "Add link");
    const char* hint = modal_ == ModalKind::Rename ? "Name" : (modal_ == ModalKind::NewFolder ? "Folder name" : "https://...");
    const char* ok = modal_ == ModalKind::Link ? "Apply" : "Save";
    ui.DrawText(mx + 22.0f, my + 20.0f, title, pal.text_primary, type::kMd, Face::Bold);
    DrawField(f, modal_field_, mx + 22.0f, my + 58.0f, mw - 44.0f, 40.0f, hint, in);
    if (widgets::DrawButton(ui, *f.hover, pal, Btn(450000, mx + mw - 22.0f - 200.0f, my + mh - 56.0f, 90, 36, "Cancel", widgets::ButtonStyle::Ghost), in, f.dt)) { modal_ = ModalKind::None; focus_ = nullptr; }
    if (widgets::DrawButton(ui, *f.hover, pal, Btn(450001, mx + mw - 22.0f - 100.0f, my + mh - 56.0f, 100, 36, ok, widgets::ButtonStyle::Primary), in, f.dt)) Submit();
    close_if_outside(mx, my, mw, mh);
}

}  // namespace nt::notes
