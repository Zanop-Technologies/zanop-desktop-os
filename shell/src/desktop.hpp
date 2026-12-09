#pragma once
#include "../../../zanop-kernel/src/types.hpp"

namespace desktop_shell {
void draw_background();
bool warm_theme_enabled();
void set_warm_theme(bool enabled);
// The desktop icon grid, described once and consumed by both the painter
// (desktop.cpp) and the click hit-test (mod.cpp) -- so hiding the install
// shortcut can never leave the two disagreeing about where things are.
struct DesktopTile {
    const char* app;
    std::size_t x;
    std::size_t y;
};

// Icon bitmap (ICON_SIZE square, RGB) and display label for an app name; the
// same ones the desktop tiles use, so the taskbar button matches the tile.
const std::uint8_t* app_icon(const char* app);
const char* app_name(const char* app);

// Visible pinned tiles, shared by painting and hit detection.
const DesktopTile* desktop_tiles(std::size_t& count);
// Selected tiles (a selection rectangle dragged over the desktop): a bit mask by
// tile position. tiles_touching() says which tiles a rectangle covers.
unsigned tile_selection();
void set_tile_selection(unsigned mask);
unsigned tiles_touching(int lo_x, int lo_y, int hi_x, int hi_y);
// All available apps, independent of the pinned tiles.
const char* const* desktop_apps(std::size_t& count);

enum class PinResult { Saved, SessionOnly, Failed };
bool app_pinned(const char* app);
PinResult toggle_desktop_pin(const char* app);

// Installed-state handling for the install shortcut (see desktop.cpp).
void detect_installation();
bool install_shortcut_available();
void dismiss_removal_notice();
bool removal_notice_visible();
}