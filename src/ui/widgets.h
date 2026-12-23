// widgets.h - small reusable, stateful UI pieces built on UiRenderer +
// theme.h + anim.h: hover animation, a clipped scroll panel, buttons.
// State lives in structs the caller owns (no globals), so several
// instances never collide.

#ifndef NOTES_UI_WIDGETS_H
#define NOTES_UI_WIDGETS_H

#include <algorithm>
#include <string>
#include <unordered_map>

#include "ui/anim.h"
#include "ui/cursor.h"
#include "ui/icons.h"
#include "ui/geom.h"
#include "ui/text_layout.h"
#include "ui/theme.h"
#include "ui/typography.h"
#include "ui/ui_renderer.h"

namespace nt::widgets {

// Eased 0..1 hover value per integer id. Call Track() once per
// interactive element per frame.
class HoverAnimator {
public:
    float Track(int id, bool hovered, float dt, float speed = 14.0f) {
        AnimFloat& a = state_[id];
        a.speed = speed;
        a.Set(hovered ? 1.0f : 0.0f);
        a.Update(dt);
        return EaseOutCubic(a.value);
    }

private:
    std::unordered_map<int, AnimFloat> state_;
};

// A bag of eased values keyed by id (switch knobs, accordion heights, check marks...).
class AnimBank {
public:
    float Go(int id, float target, float dt, float speed = 14.0f) {
        auto it = state_.find(id);
        if (it == state_.end()) { AnimFloat a; a.SnapTo(target); it = state_.emplace(id, a).first; }
        AnimFloat& a = it->second;
        a.speed = speed;
        a.Set(target);
        a.Update(dt);
        return a.value;
    }
    void Snap(int id, float v) { state_[id].SnapTo(v); }
    float Peek(int id, float fallback = 0.0f) const { auto it = state_.find(id); return it == state_.end() ? fallback : it->second.value; }

private:
    std::unordered_map<int, AnimFloat> state_;
};

// ---- ScrollPanel -----------------------------------------------------------
//   scroll.Begin(ui, state, x, y, w, h, input, wheel_dy);
//   ... draw content at y - state.offset.value ...
//   scroll.End(ui, state, total_content_height, dt);
// Clipping is a real GPU scissor.
struct ScrollState {
    AnimFloat offset{0, 0, 20.0f};
    float content_height = 0.0f;
    float viewport_height = 0.0f;

    float MaxOffset() const { return std::max(0.0f, content_height - viewport_height); }
    bool NearBottom(float slack = 24.0f) const { return offset.target >= MaxOffset() - slack; }
    void ScrollToBottom(bool snap = false) {
        offset.target = MaxOffset();
        if (snap) offset.value = offset.target;
    }
};

class ScrollPanel {
public:
    void Begin(UiRenderer& ui, ScrollState& s, float x, float y, float w, float h, const UiInput& input,
               double wheel_dy) {
        x_ = x; y_ = y; w_ = w; h_ = h;
        s.viewport_height = h;
        float max_offset = s.MaxOffset();
        if (PointInRect(input.mouse_x, input.mouse_y, x, y, w, h) && wheel_dy != 0.0) {
            s.offset.target = s.offset.target - static_cast<float>(wheel_dy) * 56.0f;
        }
        s.offset.target = std::clamp(s.offset.target, 0.0f, max_offset);
        s.offset.value = std::clamp(s.offset.value, 0.0f, max_offset);
        ui.PushScissor(x, y, w, h);
    }

    void End(UiRenderer& ui, const theme::Palette& pal, ScrollState& s, float content_height, float dt) {
        s.content_height = content_height;
        s.offset.Update(dt);
        ui.PopScissor();

        if (content_height > h_ + 0.5f) {
            float ratio = h_ / content_height;
            float thumb_h = std::max(28.0f, h_ * ratio);
            float range = content_height - h_;
            float t = range > 0.0f ? std::clamp(s.offset.value / range, 0.0f, 1.0f) : 0.0f;
            float thumb_y = y_ + t * (h_ - thumb_h);
            UiColor c = pal.text_faint;
            c.a = 0.45f;
            ui.DrawRoundedRect(x_ + w_ - 6.0f, thumb_y, 4.0f, thumb_h, 2.0f, c);
        }
    }

private:
    float x_ = 0, y_ = 0, w_ = 0, h_ = 0;
};

// ---- Buttons ---------------------------------------------------------------------
enum class ButtonStyle { Primary, Secondary, Ghost, Danger };

struct ButtonSpec {
    int id = 0;
    float x = 0, y = 0, w = 0, h = 32;
    std::string label;
    ButtonStyle style = ButtonStyle::Secondary;
    bool enabled = true;
    float size = type::kSm;
    Face face = Face::Bold;
    float radius = 8.0f;
    bool align_left = false;  // left-align the label (with `left_pad`) instead of centering
    float left_pad = 14.0f;
    icons::Icon icon = icons::Icon::None;  // drawn before the label (or alone, centred, when the label is empty)
    float icon_size = 15.0f;
    bool active = false;      // "on" state for toggle-like buttons
    const char* tooltip = nullptr;
};

// Draws the button and returns true on the frame it is clicked.
//   hover: lifts the button 1px and brightens it; press: sinks it back with a darker fill; the cursor becomes a hand.
inline bool DrawButton(UiRenderer& ui, HoverAnimator& hover, const theme::Palette& pal, const ButtonSpec& b,
                       const UiInput& input, float dt) {
    const bool over = PointInRect(input.mouse_x, input.mouse_y, b.x, b.y, b.w, b.h);
    const bool hovered = b.enabled && over;
    const bool pressed = hovered && input.mouse_down;
    if (hovered) RequestCursor(CursorKind::Hand);
    else if (over && !b.enabled) RequestCursor(CursorKind::NotAllowed);
    const float t = hover.Track(b.id, hovered, dt);
    const float lift = pressed ? 0.0f : t * 1.0f;
    const float y = b.y - lift + (pressed ? 0.5f : 0.0f);

    UiColor fill{0, 0, 0, 0}, text = pal.text_primary, border{0, 0, 0, 0};
    bool shadow = false;
    switch (b.style) {
        case ButtonStyle::Primary:
            fill = LerpColor(pal.accent, pal.accent_hover, t);
            if (pressed) fill = LerpColor(fill, UiColor{0, 0, 0, 1}, 0.16f);
            text = pal.on_accent;
            shadow = true;
            break;
        case ButtonStyle::Secondary:
            fill = LerpColor(pal.surface, pal.surface_hover, t);
            if (pressed) fill = LerpColor(fill, pal.surface_alt, 0.7f);
            border = LerpColor(pal.border_soft, pal.border, t);
            shadow = t > 0.02f;
            break;
        case ButtonStyle::Ghost:
            fill = LerpColor(UiColor{pal.surface_hover.r, pal.surface_hover.g, pal.surface_hover.b, 0.0f}, pal.surface_hover, t);
            if (pressed) fill = pal.surface_alt;
            text = LerpColor(pal.text_muted, pal.text_primary, t);
            break;
        case ButtonStyle::Danger:
            fill = LerpColor(pal.danger_soft, UiColor{pal.danger.r, pal.danger.g, pal.danger.b, 0.28f}, t);
            text = pal.danger;
            border = UiColor{pal.danger.r, pal.danger.g, pal.danger.b, 0.25f + 0.25f * t};
            break;
    }
    if (b.active) {
        fill = pal.accent_soft;
        text = pal.accent_text;
        border = UiColor{pal.accent.r, pal.accent.g, pal.accent.b, 0.45f};
    }
    if (!b.enabled) {
        fill.a *= 0.45f;
        text = pal.text_faint;
        border.a *= 0.5f;
        shadow = false;
    }

    if (shadow) ui.DrawShadow(b.x, y + 1.0f, b.w, b.h, b.radius, 6.0f + 4.0f * t, 0.0f, 2.0f,
                              UiColor{pal.shadow.r, pal.shadow.g, pal.shadow.b, pal.shadow.a * (b.style == ButtonStyle::Primary ? 0.55f : 0.35f) * (0.5f + 0.5f * t)});
    if (fill.a > 0.001f) ui.DrawRoundedRect(b.x, y, b.w, b.h, b.radius, fill);
    if (border.a > 0.001f) ui.DrawRoundedRectOutline(b.x, y, b.w, b.h, b.radius, 1.0f, border);

    const bool has_icon = b.icon != icons::Icon::None;
    const float tw = b.label.empty() ? 0.0f : ui.MeasureText(b.label, b.size, b.face);
    const float gap = has_icon && !b.label.empty() ? 7.0f : 0.0f;
    const float content = (has_icon ? b.icon_size : 0.0f) + gap + tw;
    float cx = b.align_left ? b.x + b.left_pad : b.x + (b.w - content) * 0.5f;
    if (has_icon) {
        icons::DrawIcon(ui, b.icon, cx + b.icon_size * 0.5f, y + b.h * 0.5f, b.icon_size, text);
        cx += b.icon_size + gap;
    }
    if (!b.label.empty()) ui.DrawText(cx, y + (b.h - b.size) * 0.5f, b.label, text, b.size, b.face);

    return hovered && input.clicked;
}

// A square icon-only button (toolbars, headers).
inline bool DrawIconButton(UiRenderer& ui, HoverAnimator& hover, const theme::Palette& pal, int id, float x, float y, float s,
                           icons::Icon icon, const UiInput& input, float dt, bool active = false, bool enabled = true,
                           ButtonStyle style = ButtonStyle::Ghost) {
    ButtonSpec b;
    b.id = id; b.x = x; b.y = y; b.w = s; b.h = s; b.icon = icon; b.style = style; b.active = active; b.enabled = enabled;
    b.radius = 7.0f; b.icon_size = std::max(12.0f, s * 0.54f);
    return DrawButton(ui, hover, pal, b, input, dt);
}

// A small rounded label (status chips, counts).
inline void DrawPill(UiRenderer& ui, float x, float y, float h, const std::string& label, UiColor fill,
                     UiColor text, float size = type::kXs, Face face = Face::Bold, float pad = 8.0f) {
    float w = ui.MeasureText(label, size, face) + pad * 2.0f;
    ui.DrawRoundedRect(x, y, w, h, h * 0.5f, fill);
    ui.DrawText(x + pad, y + (h - size) * 0.5f, label, text, size, face);
}

}  // namespace nt::widgets

#endif  // NOTES_UI_WIDGETS_H
