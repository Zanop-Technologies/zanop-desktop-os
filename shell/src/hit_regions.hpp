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

inline void clear() { hot_count = 0; }

inline void add_region(Size x, Size y, Size w, Size h, bool text,
                       bool highlight = false, Shape shape = Shape::automatic) {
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
    if (px < 0 || py < 0) return -1;
    const auto x = static_cast<Size>(px);
    const auto y = static_cast<Size>(py);
    for (Size i = hot_count; i-- > 0;) {
        const Rect& r = hot[i];
        if (x >= r.x && x - r.x < r.w && y >= r.y && y - r.y < r.h)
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
