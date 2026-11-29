#pragma once
// Naming and ordering rules for the Notes app's files (one note per .txt file).
//
// Pure functions with no dependencies, so they build both freestanding (the
// kernel's build) and as a normal program for tests/notes/test_notes_files.cpp.
// Header-only on purpose: the kernel's Makefile lists source files explicitly.

namespace desktop_shell {
namespace notes_files {

using usize = __SIZE_TYPE__;

constexpr usize MAX_BASE = 12;        // longest name a user can type, without ".txt"
constexpr usize NAME_CAPACITY = 48;   // the file system's name size

inline char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

inline usize length(const char* s) { usize n = 0; while (s[n]) ++n; return n; }

inline bool equal_ignore_case(const char* a, const char* b) {
    while (*a && lower(*a) == lower(*b)) { ++a; ++b; }
    return lower(*a) == lower(*b);
}

inline int compare_ignore_case(const char* a, const char* b) {
    while (*a && lower(*a) == lower(*b)) { ++a; ++b; }
    return static_cast<int>(static_cast<unsigned char>(lower(*a))) -
           static_cast<int>(static_cast<unsigned char>(lower(*b)));
}

// True for "x.txt", "X.TXT", ... (at least one character before the dot).
inline bool has_txt_extension(const char* name) {
    const usize n = length(name);
    if (n < 5) return false;
    return name[n - 4] == '.' && lower(name[n - 3]) == 't' &&
           lower(name[n - 2]) == 'x' && lower(name[n - 1]) == 't';
}

inline bool valid_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_';
}

// A name the user may type: 1..MAX_BASE letters, digits, '-' or '_'.
inline bool valid_base_name(const char* base) {
    const usize n = length(base);
    if (n == 0 || n > MAX_BASE) return false;
    for (usize i = 0; i < n; ++i) if (!valid_char(base[i])) return false;
    return true;
}

// "meeting" -> "meeting.txt". False (and out untouched) if the name is invalid
// or `cap` is too small.
inline bool make_file_name(const char* base, char* out, usize cap) {
    if (!valid_base_name(base)) return false;
    const usize n = length(base);
    if (cap < n + 5) return false;
    for (usize i = 0; i < n; ++i) out[i] = base[i];
    out[n] = '.'; out[n + 1] = 't'; out[n + 2] = 'x'; out[n + 3] = 't'; out[n + 4] = '\0';
    return true;
}

// "meeting.txt" -> "meeting" (a name without .txt is copied as it is).
inline void base_name(const char* file, char* out, usize cap) {
    usize n = length(file);
    if (has_txt_extension(file)) n -= 4;
    if (cap == 0) return;
    if (n > cap - 1) n = cap - 1;
    for (usize i = 0; i < n; ++i) out[i] = file[i];
    out[n] = '\0';
}

// Sorts names alphabetically, ignoring case (insertion sort; the list is short).
inline void sort_names(char (*names)[NAME_CAPACITY], usize count) {
    for (usize i = 1; i < count; ++i) {
        char key[NAME_CAPACITY];
        for (usize k = 0; k < NAME_CAPACITY; ++k) key[k] = names[i][k];
        usize j = i;
        while (j > 0 && compare_ignore_case(names[j - 1], key) > 0) {
            for (usize k = 0; k < NAME_CAPACITY; ++k) names[j][k] = names[j - 1][k];
            --j;
        }
        for (usize k = 0; k < NAME_CAPACITY; ++k) names[j][k] = key[k];
    }
}

// Index of `name` in the list (ignoring case), or -1.
inline int find_name(const char (*names)[NAME_CAPACITY], usize count, const char* name) {
    for (usize i = 0; i < count; ++i)
        if (equal_ignore_case(names[i], name)) return static_cast<int>(i);
    return -1;
}

} // namespace notes_files
} // namespace desktop_shell
