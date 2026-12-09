#pragma once

namespace desktop_shell::fx {

using Size = decltype(sizeof(0));

// Which pointer drawing to show. `automatic` lets the pointer choose: text over
// a text region, hand over a highlighted (clickable) one, arrow elsewhere.
enum class Shape { automatic, arrow, hand, text, grab, grabbing, resize, wait, forbidden };

// `text` marks a text field; `highlight` means the hover/press tint applies;
// `shape` is the cursor this region asks for (automatic = decide from the rest).
struct Rect { Size x, y, w, h; bool text; bool highlight; Shape shape; };
constexpr Size MAX_HOT = 96;
inline Rect hot[MAX_HOT];
inline Size hot_count = 0;

// While a window is smaller than its app was laid out for, the part of the app
// that falls outside the window is cut off (see apps_gui.cpp), so what is
// clickable is cut off with it: set_clip() makes later regions fit the window.
inline bool clip_on = false;
inline Size clip_x = 0, clip_y = 0, clip_w = 0, clip_h = 0;
inline void set_clip(Size x, Size y, Size w, Size h) { clip_on = true; clip_x = x; clip_y = y; clip_w = w; clip_h = h; }
inline void clear() { hot_count = 0; clip_on = false; }

inline void add_region(Size x, Size y, Size w, Size h, bool text,
                       bool highlight = false, Shape shape = Shape::automatic) {
    if (clip_on) {                                  // (signed: windows may hang past the left edge)
        long long cx0 = static_cast<long long>(x), cy0 = static_cast<long long>(y);
        long long cx1 = cx0 + static_cast<long long>(w), cy1 = cy0 + static_cast<long long>(h);
        const long long kx0 = static_cast<long long>(clip_x), ky0 = static_cast<long long>(clip_y);
        const long long kx1 = kx0 + static_cast<long long>(clip_w), ky1 = ky0 + static_cast<long long>(clip_h);
        if (cx0 < kx0) cx0 = kx0;
        if (cy0 < ky0) cy0 = ky0;
        if (cx1 > kx1) cx1 = kx1;
        if (cy1 > ky1) cy1 = ky1;
        if (cx1 <= cx0 || cy1 <= cy0) return;
        x = static_cast<Size>(cx0);
        y = static_cast<Size>(cy0);
        w = static_cast<Size>(cx1 - cx0);
        h = static_cast<Size>(cy1 - cy0);
    }
    if (w && h && hot_count < MAX_HOT)
        hot[hot_count++] = {x, y, w, h, text, highlight, shape};
}
inline void add(Size x, Size y, Size w, Size h) {
    add_region(x, y, w, h, false, true);
}
inline void add_text(Size x, Size y, Size w, Size h) {
    add_region(x, y, w, h, true);
}
// A region that shows a specific cursor, for apps to reuse: a scrollbar thumb
// asks for Shape::grab, a control that cannot be used right now for
// Shape::forbidden, and so on. `highlight` also gives it the hover tint.
inline void add_shape(Size x, Size y, Size w, Size h, Shape shape, bool highlight = false) {
    add_region(x, y, w, h, shape == Shape::text, highlight, shape);
}

// Last registered region wins, including non-highlighted text fields.
inline int region_at(int px, int py) {
    // A region of a window that hangs past the left edge starts "before" 0: its x
    // is stored wrapped around, and read back here as a negative number.
    for (Size i = hot_count; i-- > 0;) {
        const Rect& r = hot[i];
        const long long rx = static_cast<long long>(r.x), ry = static_cast<long long>(r.y);
        if (px >= rx && px - rx < static_cast<long long>(r.w) && py >= ry && py - ry < static_cast<long long>(r.h))
            return static_cast<int>(i);
    }
    return -1;
}

inline int hot_at(int px, int py) {
    const int index = region_at(px, py);
    return index >= 0 && hot[index].highlight ? index : -1;
}
inline bool text_at(int px, int py) {
    const int index = region_at(px, py);
    return index >= 0 && hot[index].text;
}

// The cursor the pointer should show at (px, py). A region's own choice wins;
// otherwise text over text fields, hand over highlighted ones, arrow elsewhere.
inline Shape shape_at(int px, int py) {
    const int index = region_at(px, py);
    if (index < 0) return Shape::arrow;
    const Rect& r = hot[index];
    if (r.shape != Shape::automatic) return r.shape;
    return r.text ? Shape::text : (r.highlight ? Shape::hand : Shape::arrow);
}

} // namespace desktop_shell::fx
