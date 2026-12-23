// ui_common.h - small drawing helpers shared by every pane.

#ifndef NOTES_NOTES_UI_COMMON_H
#define NOTES_NOTES_UI_COMMON_H

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "ui/geom.h"
#include "ui/text_input.h"
#include "ui/text_layout.h"
#include "ui/theme.h"
#include "ui/typography.h"
#include "ui/ui_renderer.h"
#include "ui/widgets.h"

namespace nt::notes {

// Everything a pane needs to draw one frame.
struct Frame {
    ::nt::UiRenderer* ui = nullptr;
    widgets::HoverAnimator* hover = nullptr;
    const theme::Palette* pal = nullptr;
    float dt = 0.016f;
    double wheel = 0.0;
    ::nt::UiInput in;  // real input; panes pass Masked() copies down
};

// Input that reacts to nothing: used under popups and outside a pane's rectangle.
inline ::nt::UiInput Blocked(const ::nt::UiInput& in) {
    ::nt::UiInput b = in;
    b.mouse_x = b.mouse_y = -10000.0f;
    b.clicked = b.pressed = b.mouse_down = b.right_clicked = false;
    return b;
}
inline ::nt::UiInput Masked(const ::nt::UiInput& in, bool allow) { return allow ? in : Blocked(in); }
inline bool Over(const ::nt::UiInput& in, float x, float y, float w, float h) {
    return widgets::PointInRect(in.mouse_x, in.mouse_y, x, y, w, h);
}

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool Contains(float px, float py) const { return widgets::PointInRect(px, py, x, y, w, h); }
};

inline ::nt::UiColor Alpha(::nt::UiColor c, float a) { return {c.r, c.g, c.b, a}; }

// Wrapped plain text; returns its height. Pass draw=false to only measure.
inline float DrawWrapped(::nt::UiRenderer& ui, float x, float y, float w, const std::string& s, ::nt::UiColor color,
                         float size, Face face = Face::Regular, bool draw = true, float lh_mul = 1.45f) {
    if (s.empty()) return 0.0f;
    const float lh = std::round(size * lh_mul);
    auto lines = text::WrapPlain(ui, s, std::max(20.0f, w), size, face);
    if (draw) {
        for (size_t i = 0; i < lines.size(); ++i) {
            std::string line = s.substr(lines[i].start, lines[i].end - lines[i].start);
            while (!line.empty() && (line.back() == ' ' || line.back() == '\n')) line.pop_back();
            ui.DrawText(x, y + static_cast<float>(i) * lh + (lh - size) * 0.5f, line, color, size, face);
        }
    }
    return static_cast<float>(lines.size()) * lh;
}

inline widgets::ButtonSpec Btn(int id, float x, float y, float w, float h, const std::string& label,
                               widgets::ButtonStyle style = widgets::ButtonStyle::Secondary) {
    widgets::ButtonSpec b;
    b.id = id; b.x = x; b.y = y; b.w = w; b.h = h; b.label = label; b.style = style;
    return b;
}

}  // namespace nt::notes

#endif  // NOTES_NOTES_UI_COMMON_H
