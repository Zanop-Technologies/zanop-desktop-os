#pragma once
#include "../../compositor/src/window.hpp"

namespace desktop_shell {
compositor::Window make_start_menu();
// Maps a typed digit ('1'-'9') to an app name, or nullptr if out of range.
const char* app_for_key(char key);
const char* app_for_pointer(std::size_t x, std::size_t y);
void register_start_menu_hot();
// Screen rectangle the Start menu covers when open.
void start_menu_bounds(std::size_t& x, std::size_t& y, std::size_t& w, std::size_t& h);
}