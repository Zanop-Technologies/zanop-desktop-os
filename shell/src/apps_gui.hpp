#pragma once

namespace desktop_shell {

void run_graphical_app(const char* name);

// Windows: apps stay open when minimised and show on the bottom bar.
// app_window_exists(): is an app already open (shown or minimised)?
// open_app_window(): makes room for the app's window and returns its canonical
// name, or nullptr if it is not an app or the bottom bar is full.
// set_desktop_painter(): how to repaint the desktop (and flip it to the display
// only if `present`) when windows move, change size or are switched.
bool app_window_exists(const char* name);
const char* open_app_window(const char* name);
void set_desktop_painter(void (*paint)(bool present));
void wifi_startup();

// Desktop icons and right-click menu (see apps_gui.cpp).
void draw_desktop_items();
bool desktop_open_at(int x, int y);
bool desktop_press(int x, int y, void (*redraw)(void*), void* context);
void desktop_copy_selected();
void desktop_select_all();
bool desktop_right_click(int x, int y);
// Right click on a desktop app icon: offers "UNPIN FROM DESKTOP". True if chosen.
bool desktop_icon_menu(int x, int y);
// Message for desktop_show_notice(); a leading "!" marks an error.
void desktop_notice(const char* message);
void desktop_run_pending();
void desktop_paste();
void desktop_show_notice();

} // namespace desktop_shell