#pragma once
// Rules for moving files and folders by dragging them. Pure logic with no
// hardware access (and no standard headers, like clipboard.hpp), so it is
// tested on the host (tests/shell/test_drag_drop.cpp). The moving itself lives
// in apps_gui.cpp, next to the copy and delete code it reuses.
#include "clipboard.hpp"

namespace desktop_shell {
namespace drag_drop {

// How far the pointer must travel with the button held before a press on an
// item becomes a drag. Below this it is still a click.
constexpr int START_DISTANCE = 6;

inline bool moved_far_enough(int x0, int y0, int x1, int y1) {
    const int dx = x1 - x0, dy = y1 - y0;
    return dx <= -START_DISTANCE || dx >= START_DISTANCE ||
           dy <= -START_DISTANCE || dy >= START_DISTANCE;
}

enum class Verdict {
    Ok,
    SameFolder,    // it is already in that folder
    IntoItself,    // a folder cannot go into itself or something inside it
    Protected,     // /system is read-only
    BadPath,
};

// "/a/b" -> "/a", "/a" -> "/". False if `path` has no parent (the root) or
// the result does not fit in `capacity`.
inline bool parent_of(const char* path, char* out, std::size_t capacity) {
    std::size_t n = clipboard::length(path);
    while (n > 1 && path[n - 1] == '/') --n;           // ignore a trailing slash
    if (n <= 1) return false;
    std::size_t cut = n;
    while (cut > 1 && path[cut - 1] != '/') --cut;      // just after the last '/'
    const std::size_t keep = cut == 1 ? 1 : cut - 1;    // "/a" keeps "/", "/a/b" keeps "/a"
    if (keep + 1 > capacity) return false;
    for (std::size_t i = 0; i < keep; ++i) out[i] = path[i];
    out[keep] = '\0';
    return true;
}

inline bool is_system(const char* path) {
    return clipboard::is_inside(path, "/system");
}

// True if the two paths name the same place ("/a/" equals "/a").
inline bool same_path(const char* a, const char* b) {
    std::size_t na = clipboard::length(a), nb = clipboard::length(b);
    while (na > 1 && a[na - 1] == '/') --na;
    while (nb > 1 && b[nb - 1] == '/') --nb;
    if (na != nb) return false;
    for (std::size_t i = 0; i < na; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

// Can `source` (a file or folder) be moved into the folder `dest`?
inline Verdict check_move(const char* source, bool source_is_dir, const char* dest) {
    if (source[0] != '/' || dest[0] != '/') return Verdict::BadPath;
    if (clipboard::length(source) <= 1) return Verdict::BadPath;      // not the root
    if (is_system(source) || is_system(dest)) return Verdict::Protected;
    char parent[clipboard::PATH_CAPACITY];
    if (parent_of(source, parent, sizeof(parent)) && same_path(parent, dest))
        return Verdict::SameFolder;
    if (source_is_dir && clipboard::is_inside(dest, source)) return Verdict::IntoItself;
    return Verdict::Ok;
}

// The message shown when a move is refused (a leading '!' marks an error).
inline const char* refusal(Verdict verdict) {
    switch (verdict) {
    case Verdict::SameFolder: return "!IT IS ALREADY IN THAT FOLDER";
    case Verdict::IntoItself: return "!CANNOT MOVE A FOLDER INTO ITSELF";
    case Verdict::Protected:  return "!SYSTEM FOLDER PROTECTED";
    case Verdict::BadPath:    return "!CANNOT MOVE THAT";
    case Verdict::Ok:         break;
    }
    return "MOVED";
}

} // namespace drag_drop
} // namespace desktop_shell
