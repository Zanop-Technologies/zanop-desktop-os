#include "mod.hpp"
#include "desktop.hpp"
#include "taskbar.hpp"
#include "launcher.hpp"
#include "apps_gui.hpp"
#include "pointer.hpp"
#include "menubar.hpp"
#include "windows.hpp"
#include "fx.hpp"
#include "../../compositor/src/window.hpp"
#include "../../compositor/src/surface.hpp"
#include "../../input/src/input.hpp"
#include "../../login/src/login_screen.hpp"
#include "../../installer/src/installer.hpp"
#include "../../../zanop-kernel/src/drivers/vga.hpp"
#include "../../../zanop-kernel/src/apps/apps.hpp"

namespace desktop_shell {
namespace {

constexpr std::uint8_t SC_ESC = 0x01;
constexpr std::uint8_t SC_S   = 0x1F;
// Modifier scancodes (make/break pairs) for the Ctrl+Alt+T terminal
// shortcut. The kernel keyboard driver ignores these, so the desktop loop
// tracks the modifier state itself.
constexpr std::uint8_t SC_CTRL_MAKE  = 0x1D;  constexpr std::uint8_t SC_CTRL_BREAK  = 0x9D;
constexpr std::uint8_t SC_ALT_MAKE   = 0x38;  constexpr std::uint8_t SC_ALT_BREAK   = 0xB8;
constexpr std::uint8_t SC_T_MAKE     = 0x14;

// The desktop tiles -- and with them the app list -- shrink when the OS is
// already installed, since the Setup/install shortcut is no longer offered.
constexpr std::size_t ICON_SPAN = 56;
void redraw(bool menu_open, compositor::Window* menu);
void redraw_opening(bool menu_open, compositor::Window* menu);

// The start menu window, so switching between windows can repaint the desktop.
compositor::Window* g_menu_window = nullptr;

// Which top-bar drop-down (menubar::FILE ...) is open, or menubar::NONE.
int g_dropdown = menubar::NONE;

const char* app_at(int x, int y) {
    // Reads the same tile table the desktop painter uses, so removing the
    // install shortcut cannot desync the hit-test from what is on screen.
    std::size_t count = 0;
    const DesktopTile* tiles = desktop_tiles(count);
    for (std::size_t index = 0; index < count; ++index) {
        const int left = static_cast<int>(tiles[index].x);
        const int top = static_cast<int>(tiles[index].y);
        const int span = static_cast<int>(ICON_SPAN);
        if (x >= left - 8 && x < left + span && y >= top - 4 && y < top + 64) {
            return tiles[index].app;
        }
    }
    return nullptr;
}

void launch_app(const char* app, bool& menu_open, compositor::Window& menu) {
    menu_open = false;
    redraw(menu_open, &menu);
    if (app[0] == 's' && app[1] == 'e' && app[2] == 't' &&
        app[3] == 'u' && app[4] == 'p') {
        // Setup draws and tracks its own pointer; keep ours out of the way.
        pointer::enabled = false;
        installer::run_graphical();
        pointer::enabled = true;
        pointer::left_down = false; // Setup consumed the button events itself
    }
    else if (surface::graphics_available()) {
        // An app stays on the bottom bar for as long as it is open, even when
        // minimised. A new one gets its button first, growing in; one that is
        // already open is just shown again.
        const bool already_open = app_window_exists(app);
        if (const char* window = open_app_window(app)) {
            if (!already_open) {
                set_open_app(window);
                const std::size_t screen_width = surface::pixel_width();
                const std::size_t screen_height = surface::pixel_height();
                const std::size_t bar_y = screen_height > 56 ? screen_height - 56 : 0;
                for (int percent = 25; percent <= 100; percent += 25) {   // button grows in
                    set_open_progress(percent);
                    draw_bottom_bar();
                    surface::present_rect(0, bar_y, screen_width, screen_height - bar_y);
                    if (percent < 100) fx::delay_ms(18);
                }
            }
            run_graphical_app(app);
            set_open_app(nullptr);
        }
    }
    else Apps::launch(app);
    redraw(menu_open, &menu);
}

// Runs one drop-down item: a theme switch, or an app / screen to open.
void run_action(const char* action, bool& menu_open, compositor::Window& menu) {
    if (g_dropdown == menubar::PINS) {
        const PinResult result = toggle_desktop_pin(action);
        if (result == PinResult::Failed) menubar::pin_status = "SAVE FAILED";
        else if (result == PinResult::SessionOnly)
            menubar::pin_status = app_pinned(action) ? "PINNED (SESSION ONLY)" : "UNPINNED (SESSION ONLY)";
        else menubar::pin_status = app_pinned(action) ? "APP PINNED" : "APP UNPINNED";
        redraw(menu_open, &menu);
        return;
    }
    if (menubar::same(action, "desktop-pins")) {
        g_dropdown = menubar::PINS;
        menubar::pin_status = "CLICK TO TOGGLE";
        redraw_opening(menu_open, &menu);
        return;
    }
    g_dropdown = menubar::NONE;
    if (menubar::same(action, "users")) {
        login_screen::open_users();
        redraw(menu_open, &menu);
    }
    else if (menubar::same(action, "theme-ocean")) { set_warm_theme(false); redraw(menu_open, &menu); }
    else if (menubar::same(action, "theme-ember")) { set_warm_theme(true); redraw(menu_open, &menu); }
    else launch_app(action, menu_open, menu);
}

// Paints the whole desktop (and any open menu) into the back buffer only.
void paint_desktop(bool menu_open, compositor::Window* menu) {
    VGA::writer.clear_screen();
    fx::clear();                       // clickable areas are re-registered as things draw
    draw_background();
    draw_desktop_items();
    draw_top_bar();
    draw_bottom_bar();
    if (menu_open && menu) {
        menu->draw();
        register_start_menu_hot();
    }
    menubar::draw(g_dropdown);
}

void redraw(bool menu_open, compositor::Window* menu) {
    paint_desktop(menu_open, menu);
    // Everything above landed in the back buffer; one present() flips the
    // finished frame out, so the user never sees a half-drawn desktop.
    pointer::present();
}

// Like redraw(), but a menu that has just opened slides down instead of
// appearing at once.
void redraw_opening(bool menu_open, compositor::Window* menu) {
    if (!surface::graphics_available() || (g_dropdown == menubar::NONE && !menu_open)) {
        redraw(menu_open, menu);
        return;
    }
    paint_desktop(menu_open, menu);
    if (g_dropdown != menubar::NONE) {
        menubar::Item list[12];
        const std::size_t n = menubar::items(g_dropdown, list);
        fx::slide_down(menubar::menu_x(g_dropdown), menubar::BAR_HEIGHT,
                       menubar::MENU_WIDTH + 6, n * menubar::ITEM_HEIGHT + 14);
    } else {
        std::size_t x, y, w, h;
        start_menu_bounds(x, y, w, h);
        fx::slide_down(x, y, w + 10, h + 12);
    }
    pointer::present();                // settle the whole frame (hides any leftovers)
}

} // namespace

void run() {
    VGA::init();
    // Before the first paint: an installed system must not offer the install
    // shortcut, and wants the "may be removed" banner for this boot only.
    detect_installation();
    // From here on the pointer is composited after every present(), so it
    // shows (and clicks work) on the desktop and inside every app.
    pointer::enabled = true;
    pointer::center();
    pointer::install();
    wm::set_screen(static_cast<int>(surface::pixel_width()), static_cast<int>(surface::pixel_height()));
    wifi_startup();
    draw_background();
    draw_top_bar();
    draw_bottom_bar();
    pointer::present();

    bool menu_open = false;
    compositor::Window menu = make_start_menu(); // constructed once, reused
    g_menu_window = &menu;
    set_desktop_painter([](bool present) {
        paint_desktop(false, g_menu_window);
        if (present) pointer::present();
    });
    if (surface::graphics_available() && install_shortcut_available()) {
        launch_app("setup", menu_open, menu);
        detect_installation();
        menu = make_start_menu();
        redraw(menu_open, &menu);
    }
    bool ctrl_down = false;
    bool alt_down = false;

    while (true) {
        if (login_screen::relogin_requested()) {
            login_screen::clear_relogin_request();
            wm::reset();                  // the next person must not find this one's windows open
            pointer::enabled = false;
            surface::set_present_hook(nullptr);
            input::set_mouse_sink(nullptr);
            return;
        }
        if (auto scancode = input::try_read_scancode()) {
            const std::uint8_t sc = *scancode;
            if (sc == input::SC_MOUSE_CLICK) {
                const int click_x = input::last_click_x();
                const int click_y = input::last_click_y();
                const std::size_t screen_height = surface::pixel_height();
                const bool start_clicked = click_x >= 18 && click_x < 134 &&
                    click_y >= static_cast<int>(screen_height > 56 ? screen_height - 46 : 0) &&
                    click_y < static_cast<int>(screen_height > 10 ? screen_height - 10 : screen_height);
                const int label = menubar::label_at(click_x, click_y);
                const bool bar_row = click_y >= static_cast<int>(screen_height > 56 ? screen_height - 56 : 0);
                const std::size_t screen_width = surface::pixel_width();
                const bool desktop_clicked = bar_row && click_x >= 156 && click_x < 240;
                const bool apps_count_clicked = bar_row && screen_width > 112 &&
                    click_x >= static_cast<int>(screen_width - 112);
                if (start_clicked) {
                    g_dropdown = menubar::NONE;
                    menu_open = !menu_open;
                    if (menu_open) menu = make_start_menu();
                    redraw_opening(menu_open, &menu);
                } else if (label != menubar::NONE) {
                    // Clicking the open label again closes it.
                    g_dropdown = (g_dropdown == label || (g_dropdown == menubar::PINS && label == menubar::VIEW))
                        ? menubar::NONE : label;
                    menu_open = false;
                    redraw_opening(menu_open, &menu);
                } else if (wifi_status_hit(click_x, click_y)) {
                    g_dropdown = menubar::NONE;          // the Wi-Fi status in the top bar opens the Wi-Fi screen
                    menu_open = false;
                    launch_app("wifi", menu_open, menu);
                } else if (g_dropdown != menubar::NONE) {
                    const int item = menubar::item_at(g_dropdown, click_x, click_y);
                    if (item >= 0) {
                        menubar::Item list[12];
                        menubar::items(g_dropdown, list);
                        run_action(list[item].action, menu_open, menu);
                    } else {
                        g_dropdown = menubar::NONE;      // click elsewhere closes it
                        redraw(menu_open, &menu);
                    }
                } else if (desktop_clicked) {
                    menu_open = false;                   // DESKTOP: back to the bare desktop
                    redraw(menu_open, &menu);
                } else if (apps_count_clicked) {
                    g_dropdown = menubar::APPS;          // "N APPS": the apps list
                    menu_open = false;
                    redraw_opening(menu_open, &menu);
                } else if (const int window = wm::dock_hit(click_x, click_y); window >= 0) {
                    launch_app(wm::app_of(window), menu_open, menu);   // a window's bottom-bar button
                } else if (menu_open) {
                    if (const char* app = app_for_pointer(
                            static_cast<std::size_t>(click_x),
                            static_cast<std::size_t>(click_y))) {
                        launch_app(app, menu_open, menu);
                    }
                } else if (const char* app = app_at(click_x, click_y)) {
                    launch_app(app, menu_open, menu);
                } else if (!bar_row && surface::graphics_available() &&
                           click_y >= static_cast<int>(menubar::BAR_HEIGHT)) {
                    // Desktop items: click opens, drag selects, Ctrl+click adds.
                    struct Repaint { bool menu_open; compositor::Window* menu; } repaint{menu_open, &menu};
                    const bool open_files = desktop_press(click_x, click_y, [](void* context) {
                        auto* r = static_cast<Repaint*>(context);
                        redraw(r->menu_open, r->menu);
                    }, &repaint);
                    desktop_show_notice();                     // the result of a drag-and-drop move
                    if (open_files) launch_app("files", menu_open, menu);
                }
                continue;
            }
            if (sc == input::SC_MOUSE_RIGHT) {
                const int rx = input::last_click_x();
                const int ry = input::last_click_y();
                const std::size_t sh = surface::pixel_height();
                const bool on_bars = ry < static_cast<int>(menubar::BAR_HEIGHT) ||
                                     ry >= static_cast<int>(sh > 56 ? sh - 56 : 0);
                const char* icon_app = (!on_bars && !menu_open && g_dropdown == menubar::NONE)
                    ? app_at(rx, ry) : nullptr;
                if (surface::graphics_available() && icon_app) {
                    if (desktop_icon_menu(rx, ry)) {
                        const PinResult result = toggle_desktop_pin(icon_app);
                        set_tile_selection(0);
                        redraw(menu_open, &menu);
                        desktop_notice(result == PinResult::Failed ? "!COULD NOT UNPIN (SAVE FAILED)"
                            : result == PinResult::SessionOnly ? "UNPINNED (THIS SESSION ONLY)"
                            : "UNPINNED - USE THE APPS MENU TO OPEN IT");
                        desktop_show_notice();
                        redraw(menu_open, &menu);
                    } else redraw(menu_open, &menu);
                } else if (surface::graphics_available() && !on_bars && !menu_open &&
                    g_dropdown == menubar::NONE && !app_at(rx, ry)) {
                    const bool open_files = desktop_right_click(rx, ry);
                    if (open_files) launch_app("files", menu_open, menu);
                    else {
                        redraw(menu_open, &menu);        // clears the menu first
                        desktop_run_pending();
                        redraw(menu_open, &menu);        // shows the change
                        desktop_show_notice();
                        redraw(menu_open, &menu);        // then removes the notice
                    }
                }
                continue;
            }
            // Track Ctrl/Alt for the Ctrl+Alt+T terminal shortcut.
            if (sc == SC_CTRL_MAKE) { ctrl_down = true; continue; }
            if (sc == SC_CTRL_BREAK) { ctrl_down = false; continue; }
            if (sc == SC_ALT_MAKE) { alt_down = true; continue; }
            if (sc == SC_ALT_BREAK) { alt_down = false; continue; }
            if (sc == SC_T_MAKE && ctrl_down && alt_down) {
                // Ctrl+Alt+T: open the Terminal app (same entry point the
                // desktop tile and Start menu use).
                g_dropdown = menubar::NONE;
                launch_app("terminal", menu_open, menu);
                continue;
            }
            // Ctrl+V pastes what was copied onto the desktop.
            const auto ascii = input::scancode_to_ascii(sc);
            if (ascii && *ascii == input::KEY_COPY && !menu_open && g_dropdown == menubar::NONE) {
                desktop_copy_selected();
                redraw(menu_open, &menu);
                desktop_show_notice();
                redraw(menu_open, &menu);
                continue;
            }
            if (ascii && *ascii == input::KEY_SELECT_ALL && !menu_open && g_dropdown == menubar::NONE) {
                desktop_select_all();
                redraw(menu_open, &menu);
                continue;
            }
            if (ascii && *ascii == input::KEY_PASTE && !menu_open && g_dropdown == menubar::NONE) {
                desktop_paste();
                redraw(menu_open, &menu);
                desktop_show_notice();
                redraw(menu_open, &menu);
                continue;
            }
            // Any keypress acknowledges the "install shortcut may be removed"
            // banner; it never comes back on later boots.
            if (removal_notice_visible()) {
                dismiss_removal_notice();
                redraw(menu_open, &menu);
            }
            if (sc == SC_S && !menu_open) {
                g_dropdown = menubar::NONE;
                menu = make_start_menu();
                menu_open = true;
                redraw_opening(menu_open, &menu);
            } else if (sc == SC_ESC && (menu_open || g_dropdown != menubar::NONE)) {
                menu_open = false;
                g_dropdown = menubar::NONE;
                redraw(menu_open, &menu);
            } else if (menu_open) {
                if (ascii) {
                    if (const char* app = app_for_key(*ascii)) {
                        launch_app(app, menu_open, menu);
                    }
                }
            }
        }

        // Nothing to do until a key or the mouse says so: sleep until the next
        // interrupt instead of spinning, so an idle desktop does not use a whole
        // CPU (which a laptop or a virtual machine throttles after a while).
        __asm__ volatile("hlt");
    }
}

} // namespace desktop_shell
