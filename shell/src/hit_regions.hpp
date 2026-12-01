#pragma once

namespace desktop_shell::fx {

using Size = decltype(sizeof(0));
struct Rect { Size x, y, w, h; bool text; };
constexpr Size MAX_HOT = 96;
inline Rect hot[MAX_HOT];
inline Size hot_count = 0;

inline void clear() { hot_count = 0; }

inline void add_region(Size x, Size y, Size w, Size h, bool text) {
    if (w && h && hot_count < MAX_HOT)
        hot[hot_count++] = {x, y, w, h, text};
}
inline void add(Size x, Size y, Size w, Size h) {
    add_region(x, y, w, h, false);
}
inline void add_text(Size x, Size y, Size w, Size h) {
    add_region(x, y, w, h, true);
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
    return index >= 0 && !hot[index].text ? index : -1;
}
inline bool text_at(int px, int py) {
    const int index = region_at(px, py);
    return index >= 0 && hot[index].text;
}

} // namespace desktop_shell::fx
