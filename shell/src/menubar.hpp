// Drop-down menus for the labels in the top bar (FILE VIEW APPS SYSTEM).
//
// Header-only so no build list needs to change. The label positions mirror
// the single text run drawn by draw_top_bar() ("FILE   VIEW   APPS   SYSTEM"
// at x=190, 6 pixels per character), so a click lands on the word it hits.
#pragma once

#include "../../../zanop-kernel/src/types.hpp"
#include "../../compositor/src/surface.hpp"
#include "desktop.hpp"
#include "fx.hpp"

namespace desktop_shell {
namespace menubar {

constexpr int NONE = -1;
constexpr int FILE = 0;
constexpr int VIEW = 1;
constexpr int APPS = 2;
constexpr int SYSTEM = 3;
constexpr int PINS = 4;
inline const char* pin_status = "CLICK TO TOGGLE";

constexpr std::size_t BAR_HEIGHT = 42;
constexpr std::size_t ITEM_HEIGHT = 26;
constexpr std::size_t MENU_WIDTH = 190;
constexpr std::size_t LABEL_X = 190;     // start of the text run in the top bar
constexpr std::size_t CHAR_WIDTH = 6;

struct Item {
    const char* label;
    const char* action;   // app id, or "theme-ocean", "theme-ember", "wifi", "about"
};

inline std::size_t label_offset(int menu) {            // characters from LABEL_X
    switch (menu) { case PINS: case VIEW: return 7; case APPS: return 14; case SYSTEM: return 21; default: return 0; }
}
inline std::size_t label_length(int menu) { return menu == SYSTEM ? 6 : 4; }
inline std::size_t menu_x(int menu) { return LABEL_X + label_offset(menu) * CHAR_WIDTH - 8; }

inline bool same(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

inline const char* app_label(const char* app) {
    if (same(app, "clock")) return "CLOCK";
    if (same(app, "calc")) return "CALCULATOR";
    if (same(app, "snake")) return "SNAKE";
    if (same(app, "notes")) return "NOTES";
    if (same(app, "setup")) return "SETUP";
    if (same(app, "files")) return "FILES";
    if (same(app, "settings")) return "SETTINGS";
    if (same(app, "terminal")) return "TERMINAL";
    return app;
}

// Fills `out` (room for 12) with the items of `menu`; returns how many.
inline std::size_t items(int menu, Item* out) {
    std::size_t n = 0;
    switch (menu) {
    case FILE:
        out[n++] = {"FILES", "files"};
        out[n++] = {"NOTES", "notes"};
        out[n++] = {"TERMINAL", "terminal"};
        break;
    case VIEW:
        out[n++] = {warm_theme_enabled() ? "  OCEAN THEME" : "> OCEAN THEME", "theme-ocean"};
        out[n++] = {warm_theme_enabled() ? "> EMBER THEME" : "  EMBER THEME", "theme-ember"};
        out[n++] = {"DESKTOP PINS >", "desktop-pins"};
        break;
    case PINS: {
        static char labels[8][32];
        std::size_t count = 0;
        const char* const* apps = desktop_apps(count);
        for (std::size_t i = 0; i < count && i < 8; ++i) {
            char* dest = labels[i];
            const char* prefix = app_pinned(apps[i]) ? "[X] " : "[ ] ";
            while (*prefix) *dest++ = *prefix++;
            const char* name = app_label(apps[i]);
            while (*name && dest < labels[i] + sizeof(labels[i]) - 1) *dest++ = *name++;
            *dest = '\0';
            out[n++] = {labels[i], apps[i]};
        }
        out[n++] = {pin_status, nullptr};
        break;
    }
    case APPS: {
        std::size_t count = 0;
        const char* const* apps = desktop_apps(count);
        for (std::size_t i = 0; i < count && n < 12; ++i) out[n++] = {app_label(apps[i]), apps[i]};
        break;
    }
    case SYSTEM:
        out[n++] = {"SETTINGS", "settings"};
        out[n++] = {"USERS", "users"};
        out[n++] = {"WI-FI", "wifi"};
        out[n++] = {"ABOUT", "about"};
        break;
    default: break;
    }
    return n;
}

// Which top-bar label (FILE/VIEW/APPS/SYSTEM) is at (x, y), or NONE.
inline int label_at(int x, int y) {
    if (y < 0 || y >= static_cast<int>(BAR_HEIGHT)) return NONE;
    for (int m = FILE; m <= SYSTEM; ++m) {
        const int left = static_cast<int>(menu_x(m));
        const int right = static_cast<int>(LABEL_X + (label_offset(m) + label_length(m)) * CHAR_WIDTH + 8);
        if (x >= left && x < right) return m;
    }
    return NONE;
}

// Index of the item of the open `menu` at (x, y), or -1.
inline int item_at(int menu, int x, int y) {
    Item list[12];
    const std::size_t n = items(menu, list);
    const int left = static_cast<int>(menu_x(menu));
    const int top = static_cast<int>(BAR_HEIGHT) + 4;
    if (x < left || x >= left + static_cast<int>(MENU_WIDTH)) return -1;
    if (y < top) return -1;
    const int index = (y - top) / static_cast<int>(ITEM_HEIGHT);
    return index < static_cast<int>(n) && list[index].action ? index : -1;
}

inline void draw(int menu) {
    if (menu == NONE || !surface::graphics_available()) return;
    Item list[12];
    const std::size_t n = items(menu, list);
    const std::size_t x = menu_x(menu);
    const std::size_t y = BAR_HEIGHT;
    const std::size_t height = n * ITEM_HEIGHT + 8;
    surface::fill_pixel_rect(x + 5, y + 6, MENU_WIDTH, height, {7, 16, 25});       // shadow
    surface::fill_pixel_rect(x, y, MENU_WIDTH, height, {83, 220, 206});            // border
    surface::fill_pixel_rect(x + 2, y + 2, MENU_WIDTH - 4, height - 4, {12, 24, 36});
    for (std::size_t i = 0; i < n; ++i)
        if (list[i].action) fx::add(x, y + 4 + i * ITEM_HEIGHT, MENU_WIDTH, ITEM_HEIGHT);
    for (std::size_t i = 0; i < n; ++i)
        surface::draw_text(x + 16, y + 4 + i * ITEM_HEIGHT + 9, list[i].label, {238, 245, 248}, 1);
}

} // namespace menubar
} // namespace desktop_shell
