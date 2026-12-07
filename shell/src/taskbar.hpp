#pragma once
namespace desktop_shell {
extern const char* BUILD_NAME;
void draw_top_bar();
void draw_bottom_bar();
// True when (x, y) is on the Wi-Fi status text of the top bar; clicking it opens the Wi-Fi screen.
bool wifi_status_hit(int x, int y);
// The app currently open in the foreground (its button shows on the bottom
// bar), or nullptr when only the desktop is showing.
void set_open_app(const char* app);
// 0..100: grows the open-app button in (used for the pop-in animation).
void set_open_progress(int percent);
}