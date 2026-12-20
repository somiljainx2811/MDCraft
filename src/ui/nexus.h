// nexus.h - components ported from the Nexus gallery: loaders, skeleton shimmer, animated switch / segmented
// control / slider, accordion, hold-to-confirm, animated checkbox, radial menu and the activity heatmap.
//
// Same rules as widgets.h: state lives in structs / banks the caller owns, input comes as a UiInput, and the
// cursor is requested while something clickable is hovered.

#ifndef MDCRAFT_UI_NEXUS_H
#define MDCRAFT_UI_NEXUS_H

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "ui/cursor.h"
#include "ui/icons.h"
#include "ui/widgets.h"

namespace nt::nexus {

inline UiColor Fade(UiColor c, float a) { c.a *= a; return c; }
inline bool Over(const UiInput& in, float x, float y, float w, float h) { return widgets::PointInRect(in.mouse_x, in.mouse_y, x, y, w, h); }

// ---- loaders ---------------------------------------------------------------------------------------
// Orbiting dots: "something is happening" (saving, scanning, searching).
inline void Spinner(UiRenderer& ui, float cx, float cy, float r, float t, UiColor c, int dots = 8) {
    for (int i = 0; i < dots; ++i) {
        const float a = t * 3.0f - i * (kPi * 2.0f / dots) * 0.55f;
        const float f = 1.0f - static_cast<float>(i) / dots;
        ui.DrawCircle(cx + r * std::cos(a), cy + r * std::sin(a), std::max(0.8f, r * 0.2f * f + 0.5f), Fade(c, 0.15f + 0.85f * f));
    }
}

// Equaliser bars for longer waits.
inline void LoaderBars(UiRenderer& ui, float x, float y, float w, float h, float t, UiColor a, UiColor b, int n = 6) {
    const float step = w / n;
    for (int i = 0; i < n; ++i) {
        const float bh = h * (0.25f + 0.75f * (0.5f + 0.5f * std::sin(t * 5.0f + i * 0.6f)));
        ui.DrawRoundedRect(x + i * step, y + (h - bh) * 0.5f, step * 0.55f, bh, step * 0.27f, LerpColor(a, b, n > 1 ? i / (n - 1.0f) : 0.0f));
    }
}

// ---- skeleton --------------------------------------------------------------------------------------
// A grey placeholder with a light band sweeping across it. `phase` staggers neighbouring bars.
inline void SkeletonBar(UiRenderer& ui, const theme::Palette& pal, float x, float y, float w, float h, float radius, float t, float phase = 0.0f) {
    ui.DrawRoundedRect(x, y, w, h, radius, pal.surface_alt);
    const float sweep = std::fmod(t * 0.7f + phase, 1.6f) - 0.3f;
    ui.PushScissor(x, y, w, h);
    const int steps = std::max(8, static_cast<int>(w / 6.0f));
    for (int i = 0; i < steps; ++i) {
        const float u = static_cast<float>(i) / steps;
        const float d = std::fabs(u - sweep);
        const float k = std::max(0.0f, 1.0f - d * 5.0f);
        if (k > 0.01f) ui.DrawRect(x + w * u, y, w / steps + 0.5f, h, Fade(pal.border, 0.55f * k));
    }
    ui.PopScissor();
}

// ---- switch ----------------------------------------------------------------------------------------
inline bool Switch(UiRenderer& ui, widgets::AnimBank& bank, const theme::Palette& pal, int id, float x, float y, bool on, const UiInput& in, float dt) {
    const float w = 42.0f, h = 24.0f;
    const bool hov = Over(in, x, y, w, h);
    if (hov) RequestCursor(CursorKind::Hand);
    const float k = bank.Go(id, on ? 1.0f : 0.0f, dt, 16.0f);
    ui.DrawRoundedRect(x, y, w, h, h * 0.5f, LerpColor(pal.border, pal.accent, k));
    const float stretch = 5.0f * std::sin(k * kPi);
    ui.DrawShadow(x + 3 + 18 * k - stretch * 0.5f, y + 3, 18 + stretch, 18, 9, 5, 0, 1, Fade(pal.shadow, 0.5f));
    ui.DrawRoundedRect(x + 3 + 18 * k - stretch * 0.5f, y + 3, 18 + stretch, 18, 9, UiColor{1, 1, 1, 1});
    return hov && in.clicked;
}

// ---- segmented control -----------------------------------------------------------------------------
// Returns the clicked segment (or -1). The highlight slides to the selected one.
inline int Segmented(UiRenderer& ui, widgets::AnimBank& bank, const theme::Palette& pal, int id, float x, float y, float w, float h,
                     const std::vector<std::string>& labels, int selected, const UiInput& in, float dt) {
    const int n = static_cast<int>(labels.size());
    if (n == 0) return -1;
    const float sw = w / n;
    ui.DrawRoundedRect(x, y, w, h, 9, pal.surface_alt);
    const float pos = bank.Go(id, static_cast<float>(selected), dt, 18.0f);
    ui.DrawRoundedRect(x + 3 + pos * sw, y + 3, sw - 6, h - 6, 7, pal.accent);
    int clicked = -1;
    for (int i = 0; i < n; ++i) {
        const bool hov = Over(in, x + i * sw, y, sw, h);
        if (hov) RequestCursor(CursorKind::Hand);
        if (hov && in.clicked) clicked = i;
        const float sel = std::max(0.0f, 1.0f - std::fabs(pos - i));
        const UiColor col = LerpColor(hov ? pal.text_primary : pal.text_muted, pal.on_accent, sel);
        const float tw = ui.MeasureText(labels[static_cast<size_t>(i)], type::kSm, Face::Bold);
        ui.DrawText(x + i * sw + (sw - tw) * 0.5f, y + (h - type::kSm) * 0.5f, labels[static_cast<size_t>(i)], col, type::kSm, Face::Bold);
    }
    return clicked;
}

// ---- slider ----------------------------------------------------------------------------------------
// `drag` holds the id of the slider being dragged (0 = none) so only one slider reacts at a time.
inline bool Slider(UiRenderer& ui, const theme::Palette& pal, int& drag, int id, float x, float y, float w, float& v, float lo, float hi, const UiInput& in) {
    const float u = std::clamp((v - lo) / (hi - lo), 0.0f, 1.0f);
    const bool hov = Over(in, x - 8, y - 10, w + 16, 24);
    if (hov) RequestCursor(CursorKind::Hand);
    if (in.pressed && hov) drag = id;
    if (!in.mouse_down && drag == id) drag = 0;
    bool changed = false;
    if (drag == id) {
        RequestCursor(CursorKind::ResizeEW);
        const float nv = lo + (hi - lo) * std::clamp((in.mouse_x - x) / w, 0.0f, 1.0f);
        changed = std::fabs(nv - v) > 0.001f;
        v = nv;
    }
    ui.DrawRoundedRect(x, y + 2, w, 6, 3, pal.surface_alt);
    ui.DrawRoundedRect(x, y + 2, std::max(6.0f, w * u), 6, 3, pal.accent);
    ui.DrawShadow(x + w * u - 8, y - 1, 16, 16, 8, 6, 0, 1, Fade(pal.shadow, 0.6f));
    ui.DrawCircle(x + w * u, y + 5, drag == id ? 9.0f : 8.0f, pal.text_primary);
    return changed;
}

// ---- accordion -------------------------------------------------------------------------------------
// Draws a header row; returns true when it was clicked. `k` (0..1) is the eased open amount: the caller draws
// the body inside PushScissor(x, y + header_h, w, body_h * k) and advances its cursor by header_h + body_h * k.
struct AccordionHeader {
    bool clicked = false;
    float k = 0.0f;
};
constexpr float kAccordionHeaderH = 46.0f;
inline AccordionHeader Accordion(UiRenderer& ui, widgets::AnimBank& bank, widgets::HoverAnimator& hover, const theme::Palette& pal, int id,
                                 float x, float y, float w, const std::string& title, const std::string& subtitle, icons::Icon icon,
                                 bool open, const UiInput& in, float dt) {
    AccordionHeader r;
    r.k = bank.Go(id, open ? 1.0f : 0.0f, dt, 14.0f);
    const bool hov = Over(in, x, y, w, kAccordionHeaderH);
    if (hov) RequestCursor(CursorKind::Hand);
    const float t = hover.Track(id + 500000, hov, dt);
    ui.DrawRoundedRect(x, y, w, kAccordionHeaderH, 12, LerpColor(pal.surface, pal.surface_hover, t * 0.8f));
    ui.DrawRoundedRectOutline(x, y, w, kAccordionHeaderH, 12, 1.0f, LerpColor(pal.border_soft, pal.border, std::max(t, r.k)));
    ui.DrawRoundedRect(x + 10, y + 9, 28, 28, 8, pal.accent_soft);
    icons::DrawIcon(ui, icon, x + 24, y + 23, 15, pal.accent_text);
    ui.DrawText(x + 50, y + (subtitle.empty() ? 15.0f : 9.0f), title, pal.text_primary, type::kBody, Face::Bold);
    if (!subtitle.empty()) ui.DrawText(x + 50, y + 27, subtitle, pal.text_faint, type::kXs);
    // the chevron turns as the section opens: right -> down
    const float cx = x + w - 22, cy = y + kAccordionHeaderH * 0.5f;
    const float a = (1.0f - r.k) * 0.0f;
    (void)a;
    if (r.k < 0.5f) icons::DrawIcon(ui, icons::Icon::ChevronRight, cx, cy, 14, LerpColor(pal.text_faint, pal.text_primary, t));
    else icons::DrawIcon(ui, icons::Icon::ChevronDown, cx, cy, 14, pal.text_primary);
    r.clicked = hov && in.clicked;
    return r;
}

// ---- hold to confirm -------------------------------------------------------------------------------
struct HoldState {
    float k = 0.0f;      // 0..1 fill
    float done = 0.0f;   // seconds the "done" flash remains
};
// Press and hold: the button fills with the danger colour and fires once when full. Returns true on that frame.
inline bool HoldConfirm(UiRenderer& ui, const theme::Palette& pal, HoldState& s, float x, float y, float w, float h, const std::string& label,
                        const std::string& done_label, const UiInput& in, float dt, float seconds = 0.9f) {
    const bool hov = Over(in, x, y, w, h);
    if (hov) RequestCursor(CursorKind::Hand);
    const bool held = in.mouse_down && hov && s.done <= 0.0f;
    const float before = s.k;
    s.k = std::clamp(s.k + dt * (held ? 1.0f / seconds : -2.5f), 0.0f, 1.0f);
    bool fired = false;
    if (s.k >= 1.0f && before < 1.0f + 1e-6f && held) { fired = true; s.done = 1.2f; s.k = 0.0f; }
    if (s.done > 0.0f) s.done -= dt;
    ui.DrawRoundedRect(x, y, w, h, 9, s.done > 0.0f ? Fade(pal.success, 0.25f) : pal.danger_soft);
    ui.DrawRoundedRectOutline(x, y, w, h, 9, 1.0f, s.done > 0.0f ? pal.success : Fade(pal.danger, 0.35f + 0.4f * s.k));
    if (s.k > 0.01f) {
        ui.PushScissor(x, y, w * s.k, h);
        ui.DrawRoundedRect(x, y, w, h, 9, pal.danger);
        ui.PopScissor();
    }
    const std::string& text = s.done > 0.0f ? done_label : label;
    const UiColor col = s.done > 0.0f ? pal.success : (s.k > 0.5f ? pal.on_accent : pal.danger);
    const float tw = ui.MeasureText(text, type::kSm, Face::Bold);
    ui.DrawText(x + (w - tw) * 0.5f, y + (h - type::kSm) * 0.5f, text, col, type::kSm, Face::Bold);
    return fired;
}

// ---- animated checkbox -----------------------------------------------------------------------------
// `k` is the eased checked amount (0..1): the box fills, then the tick draws itself stroke by stroke.
inline void CheckMark(UiRenderer& ui, const theme::Palette& pal, float x, float y, float size, float k) {
    const float r = size * 0.28f;
    ui.DrawRoundedRect(x, y, size, size, r, LerpColor(Fade(pal.text_faint, 0.0f), pal.accent, std::min(1.0f, k * 1.6f)));
    ui.DrawRoundedRectOutline(x, y, size, size, r, 1.6f, LerpColor(pal.text_faint, pal.accent, k));
    const float a = std::min(1.0f, k * 2.0f), b = std::max(0.0f, k * 2.0f - 1.0f);
    const float th = std::max(1.6f, size * 0.13f);
    auto seg = [&](float x0, float y0, float x1, float y1, float u) {
        const int n = std::max(1, static_cast<int>(std::hypot(x1 - x0, y1 - y0) / (th * 0.35f)));
        for (int i = 0; i <= static_cast<int>(n * u); ++i) ui.DrawCircle(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, th * 0.5f, pal.on_accent);
    };
    if (a > 0.02f) seg(x + size * 0.24f, y + size * 0.52f, x + size * 0.43f, y + size * 0.70f, a);
    if (b > 0.02f) seg(x + size * 0.43f, y + size * 0.70f, x + size * 0.76f, y + size * 0.32f, b);
}

// ---- radial menu -----------------------------------------------------------------------------------
struct RadialItem {
    icons::Icon icon = icons::Icon::None;
    std::string label;
    std::function<void()> action;
};
struct RadialMenu {
    bool open = false;
    float cx = 0, cy = 0;
    float k = 0.0f;
    int hover = -1;
    std::vector<RadialItem> items;

    void Open(float x, float y, std::vector<RadialItem> its) { open = true; cx = x; cy = y; items = std::move(its); hover = -1; k = 0.0f; }
    void Close() { open = false; }

    // Draws the menu above everything. Returns the action to run (the menu closes itself) or an empty function.
    std::function<void()> Draw(UiRenderer& ui, const theme::Palette& pal, const UiInput& in, float dt, float W, float H, bool fresh) {
        k += ((open ? 1.0f : 0.0f) - k) * (1.0f - std::exp(-14.0f * dt));
        if (k < 0.02f) { if (!open) k = 0.0f; return nullptr; }
        const int n = static_cast<int>(items.size());
        const float radius = 78.0f;
        cx = std::clamp(cx, radius + 34.0f, std::max(radius + 34.0f, W - radius - 34.0f));
        cy = std::clamp(cy, radius + 34.0f, std::max(radius + 34.0f, H - radius - 34.0f));
        ui.DrawRect(0, 0, W, H, UiColor{0, 0, 0, 0.28f * k});
        ui.DrawShadow(cx - radius - 30, cy - radius - 30, (radius + 30) * 2, (radius + 30) * 2, radius + 30, 30, 0, 8, Fade(pal.shadow, k));
        ui.DrawCircle(cx, cy, (radius + 30) * k, Fade(pal.surface, 0.96f * k));
        ui.DrawCircle(cx, cy, 34.0f * k, pal.surface_alt);
        int new_hover = -1;
        const float dx = in.mouse_x - cx, dy = in.mouse_y - cy, dist = std::hypot(dx, dy);
        if (open && n > 0 && dist > 36.0f && dist < radius + 40.0f) {
            float ang = std::atan2(dy, dx) + kPi * 0.5f;
            if (ang < 0) ang += 2 * kPi;
            new_hover = static_cast<int>(std::floor(ang / (2 * kPi / n) + 0.5f)) % n;
        }
        hover = new_hover;
        if (hover >= 0) RequestCursor(CursorKind::Hand);
        for (int i = 0; i < n; ++i) {
            const float a = i * 2 * kPi / n - kPi * 0.5f + (1.0f - k) * 1.5f;
            const float px = cx + std::cos(a) * radius * k, py = cy + std::sin(a) * radius * k;
            const bool h = i == hover;
            ui.DrawCircle(px, py, (h ? 25.0f : 21.0f) * k, h ? pal.accent : pal.surface_hover);
            icons::DrawIcon(ui, items[static_cast<size_t>(i)].icon, px, py, 17.0f * k, h ? pal.on_accent : pal.text_primary);
        }
        const std::string label = hover >= 0 ? items[static_cast<size_t>(hover)].label : "Quick actions";
        ui.DrawText(cx - ui.MeasureText(label, type::kXs, Face::Bold) * 0.5f, cy - 6.0f, label, Fade(hover >= 0 ? pal.text_primary : pal.text_muted, k), type::kXs, Face::Bold);
        std::function<void()> run;
        if (open && !fresh && in.clicked) {
            if (hover >= 0) run = items[static_cast<size_t>(hover)].action;
            open = false;
            if (!run) run = [] {};
        }
        if (open && !fresh && in.right_clicked) open = false;
        return run;
    }
};

// ---- activity heatmap ------------------------------------------------------------------------------
// `counts` holds weeks * 7 values, oldest first (column by column). Cells pop in left to right as `reveal` grows.
// Returns the index of the hovered cell or -1.
inline int Heatmap(UiRenderer& ui, const theme::Palette& pal, float x, float y, float cell, float gap, int weeks, const std::vector<int>& counts,
                   float reveal, const UiInput& in) {
    int hovered = -1;
    int maxc = 1;
    for (int c : counts) maxc = std::max(maxc, c);
    for (int i = 0; i < weeks * 7 && i < static_cast<int>(counts.size()); ++i) {
        const int col = i / 7, row = i % 7;
        const float px = x + col * (cell + gap), py = y + row * (cell + gap);
        const bool hov = Over(in, px, py, cell, cell);
        if (hov) hovered = i;
        const float in_k = std::clamp(reveal * 3.0f - col * (2.0f / std::max(1, weeks)), 0.0f, 1.0f);
        const float s = cell * EaseOutBack(in_k) * (hov ? 1.0f : 0.94f);
        const int n = counts[static_cast<size_t>(i)];
        const float level = n <= 0 ? 0.0f : 0.28f + 0.72f * std::min(1.0f, static_cast<float>(n) / std::max(3, maxc));
        UiColor c = n <= 0 ? pal.surface_alt : LerpColor(pal.surface_alt, pal.success, level);
        ui.DrawRoundedRect(px + (cell - s) * 0.5f, py + (cell - s) * 0.5f, s, s, 3.0f, c);
        if (hov) ui.DrawRoundedRectOutline(px - 1, py - 1, cell + 2, cell + 2, 4.0f, 1.5f, pal.text_muted);
    }
    return hovered;
}

}  // namespace nt::nexus

#endif  // MDCRAFT_UI_NEXUS_H
