// cursor.h - which mouse cursor the window should show this frame.
//
// Widgets call RequestCursor() while they are hovered; main.cpp resets it at the start of a frame and applies
// whatever was asked for last (panes are drawn bottom-to-top, so popups win over what they cover).

#ifndef MDCRAFT_UI_CURSOR_H
#define MDCRAFT_UI_CURSOR_H

namespace nt {

enum class CursorKind {
    Arrow,
    IBeam,       // over editable text
    Hand,        // over anything clickable
    ResizeEW,    // dividers, column edges
    ResizeNS,
    ResizeNWSE,  // image corner handle
    ResizeNESW,
    ResizeAll,   // dragging / moving something
    NotAllowed,
    Crosshair,
};

namespace detail {
inline CursorKind& CursorSlot() {
    static CursorKind k = CursorKind::Arrow;
    return k;
}
}  // namespace detail

inline void ResetCursor() { detail::CursorSlot() = CursorKind::Arrow; }
inline void RequestCursor(CursorKind k) { detail::CursorSlot() = k; }
inline CursorKind RequestedCursor() { return detail::CursorSlot(); }

}  // namespace nt

#endif  // MDCRAFT_UI_CURSOR_H
