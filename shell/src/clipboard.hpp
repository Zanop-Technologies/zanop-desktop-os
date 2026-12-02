#pragma once
// The one clipboard shared by every app. It holds either a piece of text
// (letters, numbers, signs...) or a reference to a file or folder, so a copy in
// one app can be pasted in another. Header-only and free of hardware access:
// the kernel Makefile lists source files explicitly, and the name helpers are
// tested on the host (tests/shell/test_clipboard.cpp).
namespace std { using size_t = decltype(sizeof(0)); }

namespace desktop_shell {
namespace clipboard {

constexpr std::size_t TEXT_CAPACITY = 256;   // same as a note
constexpr std::size_t PATH_CAPACITY = 48;    // same as the file system's paths
constexpr std::size_t MAX_ENTRIES = 16;      // files and folders copied at once

enum class Kind { Empty, Text, Entry };

struct Contents {
    Kind kind = Kind::Empty;
    char text[TEXT_CAPACITY] = {};
    std::size_t text_length = 0;
    char path[PATH_CAPACITY] = {};   // the first file or folder, when kind == Entry
    bool is_directory = false;       // ... and whether it is a folder
    // Everything copied (kind == Entry); path/is_directory repeat the first one.
    std::size_t entry_count = 0;
    char paths[MAX_ENTRIES][PATH_CAPACITY] = {};
    bool directories[MAX_ENTRIES] = {};
};

inline Contents current;

inline bool has_contents() { return current.kind != Kind::Empty; }
inline void clear() { current = Contents{}; }

inline std::size_t length(const char* text) {
    std::size_t n = 0;
    while (text[n] != '\0') ++n;
    return n;
}

// Copies up to TEXT_CAPACITY-1 characters. Empty text is not stored (it would
// make "paste" appear in menus with nothing to paste).
inline bool set_text(const char* text, std::size_t count) {
    if (count == 0) return false;
    if (count > TEXT_CAPACITY - 1) count = TEXT_CAPACITY - 1;
    Contents next;
    next.kind = Kind::Text;
    for (std::size_t i = 0; i < count; ++i) next.text[i] = text[i];
    next.text[count] = '\0';
    next.text_length = count;
    current = next;
    return true;
}

// Starts a copy of several files and folders: call add_entry() for each one.
inline void begin_entries() {
    current = Contents{};
    current.kind = Kind::Entry;
}

// Adds one file or folder to the copy begun with begin_entries(). Returns false
// (and adds nothing) if the path is unusable or MAX_ENTRIES are already there.
inline bool add_entry(const char* path, bool is_directory) {
    const std::size_t n = length(path);
    if (current.kind != Kind::Entry || n == 0 || n >= PATH_CAPACITY ||
        current.entry_count >= MAX_ENTRIES) return false;
    char* slot = current.paths[current.entry_count];
    for (std::size_t i = 0; i <= n; ++i) slot[i] = path[i];
    current.directories[current.entry_count] = is_directory;
    if (current.entry_count == 0) {
        for (std::size_t i = 0; i <= n; ++i) current.path[i] = path[i];
        current.is_directory = is_directory;
    }
    ++current.entry_count;
    return true;
}

inline bool set_entry(const char* path, bool is_directory) {
    const std::size_t n = length(path);
    if (n == 0 || n >= PATH_CAPACITY) return false;
    begin_entries();
    return add_entry(path, is_directory);
}

// The last component of a path ("/home/a.txt" -> "a.txt").
inline const char* base_name(const char* path) {
    const char* last = path;
    for (const char* p = path; *p != '\0'; ++p)
        if (*p == '/' && p[1] != '\0') last = p + 1;
    return last;
}

// True if `path` is `folder` itself or lies inside it ("/a/b" is inside "/a").
inline bool is_inside(const char* path, const char* folder) {
    std::size_t n = length(folder);
    while (n > 1 && folder[n - 1] == '/') --n;
    for (std::size_t i = 0; i < n; ++i)
        if (path[i] != folder[i]) return false;
    return path[n] == '\0' || path[n] == '/' || n == 1;
}

// Name for the Nth copy of `name`: "a.txt" -> "a_copy.txt" (n = 1),
// "a_copy2.txt" (n = 2), ... The suffix goes before the extension. Returns
// false if it does not fit in `capacity` characters including the NUL.
inline bool copy_name(const char* name, unsigned n, char* out, std::size_t capacity) {
    std::size_t base = length(name);
    std::size_t dot = base;
    for (std::size_t i = base; i-- > 1;)         // a leading dot is not an extension
        if (name[i] == '.') { dot = i; break; }
    char suffix[16];
    std::size_t s = 0;
    const char tag[] = "_copy";
    for (std::size_t i = 0; tag[i] != '\0'; ++i) suffix[s++] = tag[i];
    if (n > 1) {
        char digits[8];
        std::size_t d = 0;
        unsigned v = n;
        while (v > 0 && d < sizeof(digits)) { digits[d++] = static_cast<char>('0' + v % 10); v /= 10; }
        while (d > 0) suffix[s++] = digits[--d];
    }
    const std::size_t total = base + s;
    if (total + 1 > capacity) return false;
    std::size_t o = 0;
    for (std::size_t i = 0; i < dot; ++i) out[o++] = name[i];
    for (std::size_t i = 0; i < s; ++i) out[o++] = suffix[i];
    for (std::size_t i = dot; i < base; ++i) out[o++] = name[i];
    out[o] = '\0';
    return true;
}

// Characters allowed in a name typed for a new or renamed file or folder.
inline bool valid_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '-' || c == '_' || c == '.';
}

inline bool valid_entry_name(const char* name) {
    const std::size_t n = length(name);
    if (n == 0 || n > 24) return false;
    bool all_dots = true;
    for (std::size_t i = 0; i < n; ++i) {
        if (!valid_name_char(name[i])) return false;
        if (name[i] != '.') all_dots = false;
    }
    return !all_dots;                            // "." and ".." are not names
}

} // namespace clipboard
} // namespace desktop_shell
