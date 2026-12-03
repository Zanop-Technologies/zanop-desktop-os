#pragma once
// Text formatting for the Notes app. A note stays a plain .TXT file; the
// formatting is a few marks typed in the text itself, using only characters the
// desktop font can draw (letters, digits and - : . / + * = _ ! ? ,):
//
//   **bold**   *italic*   __underline__
//   = Heading        == Subheading
//   - bullet         1. numbered
//   :c: centred line   :r: right-aligned line   (:l: = left, the default)
//   http://...  https://...  www....   links (styled; nothing to open them in)
//
// The marks stay visible (drawn dim) so a note reads the same everywhere. This
// file is pure logic with no hardware access, so it is tested on the host
// (tests/shell/test_note_format.cpp) and builds freestanding.
#include "selection.hpp"

namespace desktop_shell {
namespace note_format {

enum Style : unsigned short {
    BOLD = 1,
    ITALIC = 2,
    UNDERLINE = 4,
    DIM = 8,        // a formatting mark itself
    HEAD1 = 16,
    HEAD2 = 32,
    LINK = 64,
    MARKER = 128,   // a bullet or number
};

enum class Align : unsigned char { Left, Center, Right };

namespace detail {
inline char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
inline bool is_digit(char c) { return c >= '0' && c <= '9'; }
inline bool matches(const char* text, std::size_t length, std::size_t at, const char* word) {
    std::size_t i = 0;
    for (; word[i] != '\0'; ++i)
        if (at + i >= length || lower(text[at + i]) != word[i]) return false;
    return true;
}
}  // namespace detail

// Where the line containing `index` starts and ends (end = the '\n' or length).
inline std::size_t line_start(const char* text, std::size_t index) {
    while (index > 0 && text[index - 1] != '\n') --index;
    return index;
}
inline std::size_t line_end(const char* text, std::size_t length, std::size_t index) {
    while (index < length && text[index] != '\n') ++index;
    return index;
}

// The marks at the start of a line.
struct LineInfo {
    Align align = Align::Left;
    std::size_t align_len = 0;     // ":c: " characters
    int heading = 0;               // 0 none, 1 "= ", 2 "== "
    bool bullet = false;           // "- "
    unsigned number = 0;           // N in "N. ", 0 if not numbered
    std::size_t marker_len = 0;    // the heading, bullet or number mark
    std::size_t body = 0;          // offset of the line's text after the marks
};

inline LineInfo parse_line(const char* text, std::size_t length, std::size_t start) {
    LineInfo info;
    std::size_t at = start;
    if (at + 2 < length && text[at] == ':' && text[at + 2] == ':') {
        const char kind = detail::lower(text[at + 1]);
        if (kind == 'c' || kind == 'r' || kind == 'l') {
            info.align = kind == 'c' ? Align::Center : kind == 'r' ? Align::Right : Align::Left;
            info.align_len = 3;
            if (at + 3 < length && text[at + 3] == ' ') info.align_len = 4;
            at += info.align_len;
        }
    }
    if (detail::matches(text, length, at, "== ")) { info.heading = 2; info.marker_len = 3; }
    else if (detail::matches(text, length, at, "= ")) { info.heading = 1; info.marker_len = 2; }
    else if (detail::matches(text, length, at, "- ")) { info.bullet = true; info.marker_len = 2; }
    else {
        std::size_t digits = 0;
        unsigned value = 0;
        while (at + digits < length && detail::is_digit(text[at + digits]) && digits < 3) {
            value = value * 10 + static_cast<unsigned>(text[at + digits] - '0');
            ++digits;
        }
        if (digits > 0 && detail::matches(text, length, at + digits, ". ")) {
            info.number = value == 0 ? 1 : value;
            info.marker_len = digits + 2;
        }
    }
    info.body = info.align_len + info.marker_len;
    return info;
}

inline Align line_align(const char* text, std::size_t length, std::size_t start) {
    return parse_line(text, length, start).align;
}

namespace detail {
// Is there a closing `mark` on this line at or after `from`?
inline bool has_close(const char* text, std::size_t end, std::size_t from, const char* mark,
                      std::size_t mark_len) {
    for (std::size_t j = from; j + mark_len <= end; ++j) {
        if (matches(text, end, j, mark)) {
            // A lone '*' must not be one half of '**'.
            if (mark_len == 1 && mark[0] == '*' && j + 1 < end && text[j + 1] == '*') { ++j; continue; }
            return true;
        }
    }
    return false;
}

inline bool url_start(const char* text, std::size_t length, std::size_t at) {
    if (at > 0 && text[at - 1] != ' ' && text[at - 1] != '\n') return false;
    return matches(text, length, at, "http://") || matches(text, length, at, "https://") ||
           matches(text, length, at, "www.");
}
}  // namespace detail

// Fills style[0..length) with the Style bits of every character.
inline void analyze(const char* text, std::size_t length, unsigned short* style) {
    for (std::size_t i = 0; i < length; ++i) style[i] = 0;
    std::size_t start = 0;
    while (start <= length) {
        const std::size_t end = line_end(text, length, start);
        const LineInfo info = parse_line(text, length, start);
        for (std::size_t i = 0; i < info.align_len; ++i) style[start + i] = DIM;
        for (std::size_t i = 0; i < info.marker_len; ++i) {
            const std::size_t at = start + info.align_len + i;
            style[at] = info.heading ? DIM : MARKER;
        }
        unsigned short base = info.heading == 1 ? (HEAD1 | BOLD | UNDERLINE)
                            : info.heading == 2 ? (HEAD2 | BOLD) : 0;
        bool bold = false, italic = false, underline = false;
        for (std::size_t i = start + info.body; i < end;) {
            auto toggle = [&](bool& flag, const char* mark, std::size_t n) {
                if (!detail::matches(text, end, i, mark)) return false;
                if (!flag && !detail::has_close(text, end, i + n, mark, n)) return false;
                if (n == 1 && mark[0] == '*' && i + 1 < end && text[i + 1] == '*') return false;
                flag = !flag;
                for (std::size_t k = 0; k < n; ++k) style[i + k] = DIM;
                i += n;
                return true;
            };
            if (toggle(bold, "**", 2) || toggle(underline, "__", 2) || toggle(italic, "*", 1)) continue;
            if (detail::url_start(text, end, i)) {
                while (i < end && text[i] != ' ') style[i++] = LINK | UNDERLINE;
                continue;
            }
            style[i] = static_cast<unsigned short>(base | (bold ? BOLD : 0) | (italic ? ITALIC : 0) |
                                                   (underline ? UNDERLINE : 0));
            ++i;
        }
        if (end >= length) break;
        start = end + 1;
    }
}

// The link containing `index`, if any: [first, last).
inline bool link_at(const char* text, std::size_t length, std::size_t index,
                    std::size_t& first, std::size_t& last) {
    if (index >= length) return false;
    std::size_t s = index;
    while (s > 0 && text[s - 1] != ' ' && text[s - 1] != '\n') --s;
    if (!detail::url_start(text, length, s)) return false;
    std::size_t e = s;
    while (e < length && text[e] != ' ' && text[e] != '\n') ++e;
    if (index >= e) return false;
    first = s;
    last = e;
    return true;
}

// ---- editing --------------------------------------------------------------

// Replaces `old_n` characters at `pos` with `repl_n` characters. Positions in
// the cursor and selection after the change move with the text. Returns false
// (changing nothing) when the result would not fit in `capacity` bytes.
inline bool replace_range(char* text, std::size_t& length, std::size_t capacity, std::size_t pos,
                          std::size_t old_n, const char* repl, std::size_t repl_n,
                          std::size_t& cursor, selection::Range& sel) {
    if (pos + old_n > length || length - old_n + repl_n + 1 > capacity) return false;
    const long delta = static_cast<long>(repl_n) - static_cast<long>(old_n);
    if (delta > 0) {
        for (std::size_t i = length + 1; i > pos + old_n; --i) text[i - 1 + static_cast<std::size_t>(delta)] = text[i - 1];
    } else if (delta < 0) {
        for (std::size_t i = pos + old_n; i <= length; ++i) text[i - static_cast<std::size_t>(-delta)] = text[i];
    }
    for (std::size_t i = 0; i < repl_n; ++i) text[pos + i] = repl[i];
    length = static_cast<std::size_t>(static_cast<long>(length) + delta);
    text[length] = '\0';
    auto move = [&](std::size_t& p) {
        if (p >= pos + old_n) p = static_cast<std::size_t>(static_cast<long>(p) + delta);
        else if (p > pos) p = pos + (p - pos < repl_n ? p - pos : repl_n);
    };
    move(cursor);
    if (sel.active) { move(sel.anchor); move(sel.caret); }
    return true;
}

// Wraps the selection in `mark` ("**", "*", "__"), or removes the mark when the
// selection is already wrapped. With nothing selected it inserts a pair of
// marks and puts the cursor between them.
inline bool toggle_inline(char* text, std::size_t& length, std::size_t capacity, std::size_t& cursor,
                          selection::Range& sel, const char* mark) {
    std::size_t n = 0;
    while (mark[n] != '\0') ++n;
    if (sel.empty()) {
        // Just before the closing mark of a pair opened earlier on this line: step over it.
        if (cursor + n <= length && detail::matches(text, length, cursor, mark)) {
            unsigned opened = 0;
            for (std::size_t i = line_start(text, cursor); i < cursor;) {
                if (detail::matches(text, length, i, "**")) { if (n == 2 && mark[0] == '*') ++opened; i += 2; }
                else if (text[i] == '*') { if (n == 1) ++opened; ++i; }
                else if (detail::matches(text, length, i, "__")) { if (n == 2 && mark[0] == '_') ++opened; i += 2; }
                else ++i;
            }
            if (opened % 2 == 1) { cursor += n; return true; }
        }
        if (length + 2 * n + 1 > capacity) return false;
        for (std::size_t i = length + 1; i > cursor; --i) text[i - 1 + 2 * n] = text[i - 1];
        for (std::size_t i = 0; i < n; ++i) { text[cursor + i] = mark[i]; text[cursor + n + i] = mark[i]; }
        length += 2 * n;
        cursor += n;
        return true;
    }
    const std::size_t lo = sel.lo(), hi = sel.hi();
    auto at = [&](std::size_t p) { return p + n <= length && detail::matches(text, length, p, mark); };
    if (lo >= n && at(lo - n) && at(hi)) {                 // marks just outside the selection
        std::size_t dummy = cursor;
        selection::Range none;
        replace_range(text, length, capacity, hi, n, "", 0, dummy, none);
        replace_range(text, length, capacity, lo - n, n, "", 0, dummy, none);
        sel.anchor = lo - n;
        sel.caret = hi - n;
        cursor = sel.caret;
        return true;
    }
    if (hi - lo >= 2 * n && at(lo) && at(hi - n)) {        // marks inside the selection
        std::size_t dummy = cursor;
        selection::Range none;
        replace_range(text, length, capacity, hi - n, n, "", 0, dummy, none);
        replace_range(text, length, capacity, lo, n, "", 0, dummy, none);
        sel.anchor = lo;
        sel.caret = hi - 2 * n;
        cursor = sel.caret;
        return true;
    }
    if (length + 2 * n + 1 > capacity) return false;
    std::size_t dummy = cursor;
    selection::Range none;
    replace_range(text, length, capacity, hi, 0, mark, n, dummy, none);
    replace_range(text, length, capacity, lo, 0, mark, n, dummy, none);
    sel.anchor = lo + n;
    sel.caret = hi + n;
    cursor = sel.caret;
    return true;
}

enum class LineKind { Heading1, Heading2, Bullet, Numbered, Left, Center, Right };

// Applies a line mark to the line holding the cursor, or to every line touched
// by the selection. Applying the mark a line already has removes it.
inline bool toggle_line(char* text, std::size_t& length, std::size_t capacity, std::size_t& cursor,
                        selection::Range& sel, LineKind kind) {
    const std::size_t from = sel.empty() ? cursor : sel.lo();
    const std::size_t to = sel.empty() ? cursor : (sel.hi() > sel.lo() ? sel.hi() - 1 : sel.hi());
    constexpr std::size_t MAX_LINES = 64;
    std::size_t starts[MAX_LINES];
    std::size_t count = 0;
    for (std::size_t s = line_start(text, from); count < MAX_LINES;) {
        starts[count++] = s;
        const std::size_t e = line_end(text, length, s);
        if (e >= to || e >= length) break;
        s = e + 1;
    }
    // Does every line already have this mark? Then the mark comes off.
    bool all_have = true;
    for (std::size_t k = 0; k < count; ++k) {
        const LineInfo info = parse_line(text, length, starts[k]);
        const bool has = kind == LineKind::Heading1 ? info.heading == 1
                       : kind == LineKind::Heading2 ? info.heading == 2
                       : kind == LineKind::Bullet ? info.bullet
                       : kind == LineKind::Numbered ? info.number != 0
                       : kind == LineKind::Center ? (info.align == Align::Center && info.align_len)
                       : kind == LineKind::Right ? (info.align == Align::Right && info.align_len)
                       : info.align_len == 0;
        if (!has) all_have = false;
    }
    bool changed = false;
    for (std::size_t k = count; k-- > 0;) {                // last line first: earlier offsets stay valid
        const std::size_t s = starts[k];
        const LineInfo info = parse_line(text, length, s);
        if (kind == LineKind::Left || kind == LineKind::Center || kind == LineKind::Right) {
            const char* token = kind == LineKind::Center ? ":c: " : kind == LineKind::Right ? ":r: " : "";
            const std::size_t token_len = kind == LineKind::Left ? 0 : 4;
            const bool remove = all_have && kind != LineKind::Left;
            if (remove) changed |= replace_range(text, length, capacity, s, info.align_len, "", 0, cursor, sel);
            else changed |= replace_range(text, length, capacity, s, info.align_len, token, token_len, cursor, sel);
            continue;
        }
        char mark[8];
        std::size_t mark_len = 0;
        if (!all_have) {
            if (kind == LineKind::Heading1) { mark[0] = '='; mark[1] = ' '; mark_len = 2; }
            else if (kind == LineKind::Heading2) { mark[0] = '='; mark[1] = '='; mark[2] = ' '; mark_len = 3; }
            else if (kind == LineKind::Bullet) { mark[0] = '-'; mark[1] = ' '; mark_len = 2; }
            else {
                unsigned n = static_cast<unsigned>(k) + 1;
                if (n > 99) n = 99;
                if (n >= 10) mark[mark_len++] = static_cast<char>('0' + n / 10);
                mark[mark_len++] = static_cast<char>('0' + n % 10);
                mark[mark_len++] = '.';
                mark[mark_len++] = ' ';
            }
        }
        changed |= replace_range(text, length, capacity, s + info.align_len, info.marker_len, mark, mark_len,
                                 cursor, sel);
    }
    return changed;
}

// Enter at the end of a list line starts the next item ("- " or the next
// number). Enter on an empty item removes the mark instead and ends the list.
// Returns true when it handled the key; false means "insert a plain newline".
inline bool continue_list(char* text, std::size_t& length, std::size_t capacity, std::size_t& cursor,
                          selection::Range& sel) {
    const std::size_t s = line_start(text, cursor);
    if (line_end(text, length, s) != cursor) return false;
    const LineInfo info = parse_line(text, length, s);
    if (!info.bullet && info.number == 0) return false;
    if (cursor == s + info.body) {                          // empty item
        replace_range(text, length, capacity, s + info.align_len, info.marker_len, "", 0, cursor, sel);
        return true;
    }
    char next[16];
    std::size_t n = 0;
    next[n++] = '\n';
    for (std::size_t i = 0; i < info.align_len; ++i) next[n++] = text[s + i];
    if (info.bullet) { next[n++] = '-'; next[n++] = ' '; }
    else {
        unsigned value = info.number + 1;
        if (value > 999) value = 999;
        if (value >= 100) next[n++] = static_cast<char>('0' + value / 100);
        if (value >= 10) next[n++] = static_cast<char>('0' + value / 10 % 10);
        next[n++] = static_cast<char>('0' + value % 10);
        next[n++] = '.';
        next[n++] = ' ';
    }
    // replace_range moves the cursor to the end of what it inserted.
    return replace_range(text, length, capacity, cursor, 0, next, n, cursor, sel);
}

}  // namespace note_format
}  // namespace desktop_shell
