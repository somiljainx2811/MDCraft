// icons.h - the app's small vector icon set, drawn from the renderer's primitives (circles, rounded rects).
//
// Every icon is designed on a 16 x 16 grid centred on (cx, cy) and scales with `size`, so toolbars, menus and
// cards all share one visual language. Colour comes from the caller (usually the palette's text colours).

#ifndef MDCRAFT_UI_ICONS_H
#define MDCRAFT_UI_ICONS_H

#include <algorithm>
#include <cmath>

#include "ui/anim.h"
#include "ui/ui_renderer.h"

namespace nt::icons {

enum class Icon {
    None, Plus, Close, ChevronRight, ChevronDown, ChevronUp, ChevronLeft, Search, Gear, Home, Folder, FolderPlus, File, FilePlus,
    Table, ListBullet, Checklist, Quote, CodeBlock, Divider, Image, Undo, Redo, Share, Sun, Moon, Menu, Sidebar, Check,
    Trash, Grip, Sort, Pencil, Copy, SplitH, SplitV, More, Link, Clock, Book, Spark, Rows, Columns, AlignLeft, AlignCenter,
    AlignRight, Palette, Type, Keyboard, Database, Info, Warning, Download, ArrowUp, ArrowDown, Heading, Tag,
};

namespace detail {

// A line of the given thickness: crisp rounded rects when axis aligned, a chain of discs otherwise.
inline void Seg(UiRenderer& ui, float x0, float y0, float x1, float y1, float th, UiColor c) {
    const float dx = x1 - x0, dy = y1 - y0;
    if (std::fabs(dy) < 0.01f) { ui.DrawRoundedRect(std::min(x0, x1) - th * 0.5f, y0 - th * 0.5f, std::fabs(dx) + th, th, th * 0.5f, c); return; }
    if (std::fabs(dx) < 0.01f) { ui.DrawRoundedRect(x0 - th * 0.5f, std::min(y0, y1) - th * 0.5f, th, std::fabs(dy) + th, th * 0.5f, c); return; }
    const float len = std::hypot(dx, dy);
    const int n = std::max(1, static_cast<int>(len / std::max(0.45f, th * 0.35f)));
    for (int i = 0; i <= n; ++i) ui.DrawCircle(x0 + dx * i / n, y0 + dy * i / n, th * 0.5f, c);
}

inline void Arc(UiRenderer& ui, float cx, float cy, float r, float a0, float a1, float th, UiColor c) {
    const float len = std::fabs(a1 - a0) * r;
    const int n = std::max(3, static_cast<int>(len / std::max(0.45f, th * 0.35f)));
    for (int i = 0; i <= n; ++i) {
        const float a = a0 + (a1 - a0) * i / n;
        ui.DrawCircle(cx + r * std::cos(a), cy + r * std::sin(a), th * 0.5f, c);
    }
}

inline void Ring(UiRenderer& ui, float cx, float cy, float r, float th, UiColor c) { Arc(ui, cx, cy, r, 0.0f, 2.0f * kPi, th, c); }

}  // namespace detail

inline void DrawIcon(UiRenderer& ui, Icon icon, float cx, float cy, float size, UiColor c) {
    using namespace detail;
    const float k = size / 16.0f;
    const float th = std::max(1.3f, 1.5f * k);
    auto X = [&](float v) { return cx + v * k; };
    auto Y = [&](float v) { return cy + v * k; };
    auto L = [&](float x0, float y0, float x1, float y1) { Seg(ui, X(x0), Y(y0), X(x1), Y(y1), th, c); };
    auto Box = [&](float x, float y, float w, float h, float r) { ui.DrawRoundedRectOutline(X(x), Y(y), w * k, h * k, r * k, th, c); };
    auto Fill = [&](float x, float y, float w, float h, float r) { ui.DrawRoundedRect(X(x), Y(y), w * k, h * k, r * k, c); };
    auto Dot = [&](float x, float y, float r) { ui.DrawCircle(X(x), Y(y), r * k, c); };

    switch (icon) {
        case Icon::None: break;
        case Icon::Plus: L(-5.5f, 0, 5.5f, 0); L(0, -5.5f, 0, 5.5f); break;
        case Icon::Close: L(-4.5f, -4.5f, 4.5f, 4.5f); L(-4.5f, 4.5f, 4.5f, -4.5f); break;
        case Icon::ChevronRight: L(-2.5f, -5, 2.5f, 0); L(2.5f, 0, -2.5f, 5); break;
        case Icon::ChevronLeft: L(2.5f, -5, -2.5f, 0); L(-2.5f, 0, 2.5f, 5); break;
        case Icon::ChevronDown: L(-5, -2.5f, 0, 2.5f); L(0, 2.5f, 5, -2.5f); break;
        case Icon::ChevronUp: L(-5, 2.5f, 0, -2.5f); L(0, -2.5f, 5, 2.5f); break;
        case Icon::Search: Ring(ui, X(-1.5f), Y(-1.5f), 4.8f * k, th, c); L(2.2f, 2.2f, 6.5f, 6.5f); break;
        case Icon::Gear:
            Ring(ui, X(0), Y(0), 2.6f * k, th, c);
            Ring(ui, X(0), Y(0), 5.2f * k, th * 1.15f, c);
            for (int i = 0; i < 8; ++i) {
                const float a = i * kPi / 4.0f;
                Seg(ui, X(5.4f * std::cos(a)), Y(5.4f * std::sin(a)), X(7.3f * std::cos(a)), Y(7.3f * std::sin(a)), th * 1.5f, c);
            }
            break;
        case Icon::Home:
            L(-7, 0, 0, -6.5f); L(0, -6.5f, 7, 0);
            L(-5, -1.5f, -5, 6); L(5, -1.5f, 5, 6); L(-5, 6, 5, 6);
            L(-1.5f, 6, -1.5f, 2.2f); L(1.5f, 6, 1.5f, 2.2f); L(-1.5f, 2.2f, 1.5f, 2.2f);
            break;
        case Icon::Folder: Box(-7, -4.5f, 14, 10.5f, 2.0f); L(-7, -2.5f, 7, -2.5f); Fill(-7, -6.5f, 5.5f, 2.6f, 1.0f); break;
        case Icon::FolderPlus: Box(-7, -4.5f, 14, 10.5f, 2.0f); Fill(-7, -6.5f, 5.5f, 2.6f, 1.0f); L(0, -0.5f, 0, 4); L(-2.2f, 1.7f, 2.2f, 1.7f); break;
        case Icon::File: Box(-5, -7, 10, 14, 2.0f); L(-2.5f, -2, 2.5f, -2); L(-2.5f, 1, 2.5f, 1); L(-2.5f, 4, 0.5f, 4); break;
        case Icon::FilePlus: Box(-5, -7, 10, 14, 2.0f); L(0, -2.5f, 0, 3.5f); L(-3, 0.5f, 3, 0.5f); break;
        case Icon::Table: Box(-7, -6, 14, 12, 2.0f); L(-7, -2, 7, -2); L(-7, 2, 7, 2); L(-2.3f, -6, -2.3f, 6); L(2.3f, -6, 2.3f, 6); break;
        case Icon::ListBullet: Dot(-5.5f, -4.5f, 1.3f); Dot(-5.5f, 0, 1.3f); Dot(-5.5f, 4.5f, 1.3f); L(-1.5f, -4.5f, 6.5f, -4.5f); L(-1.5f, 0, 6.5f, 0); L(-1.5f, 4.5f, 6.5f, 4.5f); break;
        case Icon::Checklist:
            Box(-7, -7, 6, 6, 1.5f); L(-5.8f, -3.8f, -4.5f, -2.5f); L(-4.5f, -2.5f, -2.5f, -5.2f);
            Box(-7, 1.2f, 6, 6, 1.5f); L(2, -4, 7, -4); L(2, 4.2f, 7, 4.2f);
            break;
        case Icon::Quote: Fill(-6.5f, -4, 5, 5.5f, 1.2f); Fill(1.5f, -4, 5, 5.5f, 1.2f); L(-5.5f, 1.5f, -5.5f, 5); L(2.5f, 1.5f, 2.5f, 5); break;
        case Icon::CodeBlock: L(-3, -4.5f, -7, 0); L(-7, 0, -3, 4.5f); L(3, -4.5f, 7, 0); L(7, 0, 3, 4.5f); L(1.2f, -6, -1.2f, 6); break;
        case Icon::Divider: L(-7, 0, 7, 0); Dot(-5, -4.5f, 1.2f); Dot(0, -4.5f, 1.2f); Dot(5, -4.5f, 1.2f); Dot(-5, 4.5f, 1.2f); Dot(0, 4.5f, 1.2f); Dot(5, 4.5f, 1.2f); break;
        case Icon::Image:
            Box(-7, -6, 14, 12, 2.0f); Dot(-3.2f, -2.2f, 1.5f);
            L(-7, 4.5f, -2.5f, 0.5f); L(-2.5f, 0.5f, 0.5f, 3.5f); L(0.5f, 3.5f, 3, 1.5f); L(3, 1.5f, 7, 5);
            break;
        case Icon::Undo: Arc(ui, X(0.5f), Y(1.5f), 5.0f * k, -kPi * 0.95f, kPi * 0.32f, th, c); L(-4.5f, -3.5f, -4.5f, 0.5f); L(-4.5f, -3.5f, -0.5f, -3.5f); break;
        case Icon::Redo: Arc(ui, X(-0.5f), Y(1.5f), 5.0f * k, kPi * 0.68f, kPi * 1.95f, th, c); L(4.5f, -3.5f, 4.5f, 0.5f); L(4.5f, -3.5f, 0.5f, -3.5f); break;
        case Icon::Share:
            Dot(-5, 0, 2.0f); Dot(5, -5, 2.0f); Dot(5, 5, 2.0f);
            L(-3.3f, -0.9f, 3.3f, -4.1f); L(-3.3f, 0.9f, 3.3f, 4.1f);
            break;
        case Icon::Sun:
            Ring(ui, X(0), Y(0), 3.2f * k, th, c);
            for (int i = 0; i < 8; ++i) { const float a = i * kPi / 4; Seg(ui, X(5.2f * std::cos(a)), Y(5.2f * std::sin(a)), X(7 * std::cos(a)), Y(7 * std::sin(a)), th, c); }
            break;
        case Icon::Moon: Arc(ui, X(0.5f), Y(0), 6.0f * k, kPi * 0.42f, kPi * 1.58f + kPi * 0.0f, th, c); Arc(ui, X(2.6f), Y(-1.2f), 4.6f * k, kPi * 0.62f, kPi * 1.5f, th, c); break;
        case Icon::Menu: L(-6, -4.5f, 6, -4.5f); L(-6, 0, 6, 0); L(-6, 4.5f, 6, 4.5f); break;
        case Icon::Sidebar: Box(-7, -6, 14, 12, 2.0f); L(-2.5f, -6, -2.5f, 6); break;
        case Icon::Check: L(-5.5f, 0.5f, -1.8f, 4.2f); L(-1.8f, 4.2f, 5.8f, -4.2f); break;
        case Icon::Trash: L(-6, -3.5f, 6, -3.5f); L(-2, -3.5f, -2, -6); L(2, -3.5f, 2, -6); L(-2, -6, 2, -6); L(-4.5f, -3.5f, -3.8f, 6.5f); L(4.5f, -3.5f, 3.8f, 6.5f); L(-3.8f, 6.5f, 3.8f, 6.5f); L(-1.2f, -0.5f, -1.2f, 3.5f); L(1.2f, -0.5f, 1.2f, 3.5f); break;
        case Icon::Grip: for (int i = 0; i < 3; ++i) { Dot(-2.2f, -4.5f + i * 4.5f, 1.2f); Dot(2.2f, -4.5f + i * 4.5f, 1.2f); } break;
        case Icon::Sort: L(-3, -6, -3, 6); L(-3, 6, -6, 3); L(-3, 6, 0, 3); L(4, 6, 4, -6); L(4, -6, 1, -3); L(4, -6, 7, -3); break;
        case Icon::Pencil: L(-5.5f, 6, -4.8f, 2.4f); L(-4.8f, 2.4f, 3.6f, -6); L(3.6f, -6, 6, -3.6f); L(6, -3.6f, -2.4f, 4.8f); L(-2.4f, 4.8f, -5.5f, 6); break;
        case Icon::Copy: Box(-3, -3, 10, 10, 2.0f); L(-6, 3, -6, -5); L(-6, -5, 1, -5); break;
        case Icon::SplitH: Box(-7, -6, 14, 12, 2.0f); L(0, -6, 0, 6); break;
        case Icon::SplitV: Box(-7, -6, 14, 12, 2.0f); L(-7, 0, 7, 0); break;
        case Icon::More: Dot(-5, 0, 1.4f); Dot(0, 0, 1.4f); Dot(5, 0, 1.4f); break;
        case Icon::Link:
            ui.DrawRoundedRectOutline(X(-7.5f), Y(-2.8f), 9.5f * k, 5.6f * k, 2.8f * k, th, c);
            ui.DrawRoundedRectOutline(X(-2), Y(-2.8f), 9.5f * k, 5.6f * k, 2.8f * k, th, c);
            break;
        case Icon::Clock: Ring(ui, X(0), Y(0), 6.3f * k, th, c); L(0, -3.2f, 0, 0); L(0, 0, 2.8f, 1.8f); break;
        case Icon::Book: Box(-7, -5.5f, 14, 11, 1.5f); L(0, -5.5f, 0, 5.5f); L(-4.5f, -2, -2.5f, -2); L(2.5f, -2, 4.5f, -2); L(-4.5f, 1, -2.5f, 1); L(2.5f, 1, 4.5f, 1); break;
        case Icon::Spark: L(0, -7, 0, 7); L(-7, 0, 7, 0); L(-3.8f, -3.8f, 3.8f, 3.8f); L(-3.8f, 3.8f, 3.8f, -3.8f); break;
        case Icon::Rows: Box(-7, -6, 14, 12, 2.0f); L(-7, 0, 7, 0); L(0, 0, 0, 0); Dot(0, 3.2f, 0.8f); break;
        case Icon::Columns: Box(-7, -6, 14, 12, 2.0f); L(0, -6, 0, 6); Dot(-3.5f, 0, 0.8f); break;
        case Icon::AlignLeft: L(-6, -4.5f, 6, -4.5f); L(-6, -1.5f, 2, -1.5f); L(-6, 1.5f, 6, 1.5f); L(-6, 4.5f, 2, 4.5f); break;
        case Icon::AlignCenter: L(-6, -4.5f, 6, -4.5f); L(-3, -1.5f, 3, -1.5f); L(-6, 1.5f, 6, 1.5f); L(-3, 4.5f, 3, 4.5f); break;
        case Icon::AlignRight: L(-6, -4.5f, 6, -4.5f); L(-2, -1.5f, 6, -1.5f); L(-6, 1.5f, 6, 1.5f); L(-2, 4.5f, 6, 4.5f); break;
        case Icon::Palette: Ring(ui, X(0), Y(0), 6.4f * k, th, c); Dot(-2.5f, -2.5f, 1.2f); Dot(1.8f, -3, 1.2f); Dot(3.8f, 1, 1.2f); Dot(-3.4f, 2, 1.2f); break;
        case Icon::Type: L(-6, -5, 6, -5); L(0, -5, 0, 6); L(-2.5f, 6, 2.5f, 6); break;
        case Icon::Keyboard: Box(-7.5f, -5, 15, 10, 2.0f); for (int i = 0; i < 4; ++i) Dot(-4.5f + i * 3, -1.6f, 0.8f); L(-3.8f, 2, 3.8f, 2); break;
        case Icon::Database: Box(-6, -6.5f, 12, 4, 2.0f); L(-6, -4.5f, -6, 4.5f); L(6, -4.5f, 6, 4.5f); L(-6, 0, 6, 0); L(-6, 4.5f, -3, 6.5f); L(-3, 6.5f, 3, 6.5f); L(3, 6.5f, 6, 4.5f); break;
        case Icon::Info: Ring(ui, X(0), Y(0), 6.4f * k, th, c); Dot(0, -2.8f, 0.95f); L(0, -0.4f, 0, 3.6f); break;
        case Icon::Warning: L(0, -6.5f, -7, 5.5f); L(0, -6.5f, 7, 5.5f); L(-7, 5.5f, 7, 5.5f); L(0, -2, 0, 2); Dot(0, 3.8f, 0.9f); break;
        case Icon::Download: L(0, -6, 0, 3); L(-3.5f, 0, 0, 3.5f); L(3.5f, 0, 0, 3.5f); L(-6, 6.5f, 6, 6.5f); break;
        case Icon::ArrowUp: L(0, 6, 0, -6); L(-4, -2, 0, -6); L(4, -2, 0, -6); break;
        case Icon::ArrowDown: L(0, -6, 0, 6); L(-4, 2, 0, 6); L(4, 2, 0, 6); break;
        case Icon::Heading: L(-5, -5.5f, -5, 5.5f); L(5, -5.5f, 5, 5.5f); L(-5, 0, 5, 0); break;
        case Icon::Tag: L(-6, -1, -1, -6.5f); L(-1, -6.5f, 6, -6.5f); L(6, -6.5f, 6, 0.5f); L(6, 0.5f, 0.5f, 6.5f); L(0.5f, 6.5f, -6, -1); Dot(2.5f, -3.5f, 1.2f); break;
    }
}

}  // namespace nt::icons

#endif  // MDCRAFT_UI_ICONS_H
