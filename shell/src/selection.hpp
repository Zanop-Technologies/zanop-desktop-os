#pragma once
// Selection logic shared by the apps: a set of marked list rows (files,
// folders, notes, desktop items) and a character range inside a text. Pure
// logic with no hardware access, so it is tested on the host
// (tests/shell/test_selection.cpp).
namespace std { using size_t = decltype(sizeof(0)); }

namespace desktop_shell {
namespace selection {

constexpr std::size_t MAX_MARKS = 256;

// Which rows of a list are selected.
struct Marks {
    unsigned char on[MAX_MARKS] = {};

    void clear() { for (auto& m : on) m = 0; }
    bool get(std::size_t i) const { return i < MAX_MARKS && on[i] != 0; }
    void set(std::size_t i, bool value) { if (i < MAX_MARKS) on[i] = value ? 1 : 0; }
    void toggle(std::size_t i) { set(i, !get(i)); }

    // Selects the rows from `a` to `b` (either order) and nothing else.
    void set_range(std::size_t a, std::size_t b) {
        clear();
        const std::size_t lo = a < b ? a : b;
        const std::size_t hi = a < b ? b : a;
        for (std::size_t i = lo; i <= hi && i < MAX_MARKS; ++i) on[i] = 1;
    }

    void select_all(std::size_t count) {
        clear();
        for (std::size_t i = 0; i < count && i < MAX_MARKS; ++i) on[i] = 1;
    }

    // How many of the first `count` rows are selected.
    std::size_t total(std::size_t count) const {
        std::size_t n = 0;
        for (std::size_t i = 0; i < count && i < MAX_MARKS; ++i) n += on[i];
        return n;
    }
};

// The row under a pointer height: `top` is where row 0 starts, `pitch` the
// distance between rows, `shown` how many rows are on screen. Above the list
// gives row 0 and below it the last shown row, so a drag past either end keeps
// extending the selection to that end.
inline std::size_t row_at(int y, int top, int pitch, std::size_t shown) {
    if (shown == 0) return 0;
    if (y < top) return 0;
    const std::size_t row = static_cast<std::size_t>((y - top) / pitch);
    return row < shown ? row : shown - 1;
}

// A selected stretch of text: `anchor` is where the drag began, `caret` where it
// is now. They are positions between characters, 0..length.
struct Range {
    std::size_t anchor = 0;
    std::size_t caret = 0;
    bool active = false;

    void start(std::size_t at) { anchor = caret = at; active = true; }
    void extend(std::size_t at) { caret = at; }
    void clear() { anchor = caret = 0; active = false; }
    void select_all(std::size_t length) { anchor = 0; caret = length; active = length > 0; }
    std::size_t lo() const { return anchor < caret ? anchor : caret; }
    std::size_t hi() const { return anchor < caret ? caret : anchor; }
    bool empty() const { return !active || anchor == caret; }
    std::size_t length() const { return empty() ? 0 : hi() - lo(); }
    bool contains(std::size_t index) const { return !empty() && index >= lo() && index < hi(); }
    // Keeps the range inside a text that is now `length` characters long.
    void clamp(std::size_t length) {
        if (anchor > length) anchor = length;
        if (caret > length) caret = length;
    }
};

// Removes the selected characters from `text` (NUL-terminated, `length` long);
// returns the new length and leaves the caret where they were. Used when typing
// or pasting replaces a selection.
inline std::size_t erase(char* text, std::size_t length, Range& range) {
    if (range.empty()) return length;
    const std::size_t lo = range.lo();
    const std::size_t hi = range.hi() < length ? range.hi() : length;
    if (lo >= hi) { range.clear(); return length; }
    for (std::size_t i = hi; i <= length; ++i) text[lo + (i - hi)] = text[i];
    const std::size_t next = length - (hi - lo);
    range.start(lo);
    range.active = false;
    return next;
}

} // namespace selection
} // namespace desktop_shell
