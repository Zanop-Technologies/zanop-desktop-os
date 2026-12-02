#pragma once

namespace desktop_shell {

void run_graphical_app(const char* name);
void wifi_startup();

// Desktop icons and right-click menu (see apps_gui.cpp).
void draw_desktop_items();
bool desktop_open_at(int x, int y);
bool desktop_press(int x, int y, void (*redraw)(void*), void* context);
void desktop_copy_selected();
void desktop_select_all();
bool desktop_right_click(int x, int y);
void desktop_run_pending();
void desktop_paste();
void desktop_show_notice();

} // namespace desktop_shell