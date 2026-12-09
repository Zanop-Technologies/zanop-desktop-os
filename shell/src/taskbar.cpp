#include "taskbar.hpp"
#include "wifi.hpp"
#include "../../compositor/src/surface.hpp"
#include "../../input/src/input.hpp"
#include "embedded_icons.hpp"
#include "desktop.hpp"
#include "fx.hpp"
#include "menubar.hpp"
#include "windows.hpp"

// NOTE: no live clock here yet -- the kernel's RTC driver's real
// current namespace hasn't been confirmed this session (same risk
// class as the vga::/VGA:: mismatch found earlier). Deliberately not
// guessing a fifth unverified cross-repo namespace on top of the ones
// already in play. Add the clock once rtc.hpp is confirmed.

namespace desktop_shell {

const char* BUILD_NAME = "Zanop Desktop OS -- Build \"Chicago\" (C++)";

namespace {
const char* g_open_app = nullptr;
int g_open_progress = 100;   // 0..100: how far the button has grown in
} // namespace

void set_open_app(const char* app) { g_open_app = app; g_open_progress = 100; }
void set_open_progress(int percent) { g_open_progress = percent < 0 ? 0 : (percent > 100 ? 100 : percent); }

namespace {
constexpr int STATUS_RIGHT_GAP = 100;     // the READY / MOUSE column and some air
constexpr int STATUS_LEFT_GAP = 276;
}

bool wifi_status_hit(int x, int y) {
    if (!surface::graphics_available() || surface::pixel_width() < 800) return false;
    const int width = static_cast<int>(surface::pixel_width());
    return y >= 4 && y < 38 && x >= width - STATUS_LEFT_GAP && x < width - STATUS_RIGHT_GAP;
}

void draw_top_bar() {
    if (surface::graphics_available()) {
        const std::size_t width = surface::pixel_width();
        surface::fill_pixel_rect(0, 0, width, 42, {12, 24, 36});
        surface::fill_pixel_rect(0, 40, width, 2, {83, 220, 206});
        surface::draw_rgb_bitmap(18, 1, ICON_SIZE, ICON_SIZE, ICON_LAUNCHER_RGB);
        surface::draw_text(64, 15, "ZANOP", {238, 245, 248}, 2);
        surface::draw_text(190, 18, "FILE   VIEW   APPS   SYSTEM", {165, 184, 193}, 1);
        for (int m = menubar::FILE; m <= menubar::SYSTEM; ++m) {     // same boxes label_at() hits
            const std::size_t left = menubar::menu_x(m);
            const std::size_t right = menubar::LABEL_X +
                (menubar::label_offset(m) + menubar::label_length(m)) * menubar::CHAR_WIDTH + 8;
            fx::add(left, 6, right - left, 30);
        }
        if (width >= 800) {
            const wifi::Manager& net = wifi::manager();
            char text[32];
            std::size_t n = 0;
            const char* lead = net.connected() ? "WIFI " : "WIFI NOT CONNECTED";
            for (std::size_t i = 0; lead[i]; ++i) text[n++] = lead[i];
            if (net.connected()) {
                for (std::size_t i = 0; net.connected_ssid()[i] && n < 22; ++i)
                    text[n++] = net.connected_ssid()[i];
                text[n++] = ' ';
                int s = net.connected_signal();
                if (s >= 100) { text[n++] = '1'; text[n++] = '0'; text[n++] = '0'; }
                else {
                    if (s >= 10) text[n++] = static_cast<char>('0' + s / 10);
                    text[n++] = static_cast<char>('0' + s % 10);
                }
            }
            text[n] = '\0';
            fx::add(width - STATUS_LEFT_GAP, 6, STATUS_LEFT_GAP - STATUS_RIGHT_GAP, 30);   // clickable: opens Wi-Fi
            surface::draw_text(width - 270, 18, text,
                               net.connected() ? surface::Color{83, 220, 206}
                                               : surface::Color{165, 184, 193}, 1);
        }
        surface::draw_text(width > 100 ? width - 92 : 8, 18, "READY", {83, 220, 206}, 1);
        const char* mouse_status = "MOUSE OK";
        switch (input::mouse_init_error()) {
            case 1: mouse_status = "PS2 CTRL"; break;
            case 2: mouse_status = "PS2 CFG"; break;
            case 3: mouse_status = "PS2 DEF"; break;
            case 4: mouse_status = "PS2 DATA"; break;
            default: break;
        }
        surface::draw_text(width > 100 ? width - 92 : 8, 29, mouse_status,
                           input::mouse_available() ? surface::Color{165, 184, 193}
                                                    : surface::Color{226, 106, 94}, 1);
        return;
    }

    surface::fill_rect(0, 0, surface::SCREEN_WIDTH, 2, ' ');
    surface::put_str_clipped(2, 0, BUILD_NAME, surface::SCREEN_WIDTH - 4);
    surface::put_str_clipped(2, 1, "File   View   Apps   System", 30);
    surface::put_str_clipped(62, 1, "status: ready", 14);
}

void draw_bottom_bar() {
    if (surface::graphics_available()) {
        const std::size_t width = surface::pixel_width();
        const std::size_t height = surface::pixel_height();
        const std::size_t bar_y = height > 56 ? height - 56 : 0;
        surface::fill_pixel_rect(0, bar_y, width, height - bar_y, {12, 24, 36});
        surface::fill_pixel_rect(18, bar_y + 10, 116, 36, {83, 220, 206});
        fx::add(18, bar_y + 10, 116, 36);
        fx::add(156, bar_y + 10, 84, 36);
        if (width > 112) fx::add(width - 112, bar_y + 10, 104, 36);
        surface::draw_text(38, bar_y + 22, "START", {12, 24, 36}, 1);
        surface::fill_pixel_rect(150, bar_y + 10, 2, 36, {62, 83, 94});
        surface::draw_text(172, bar_y + 22, "DESKTOP", {238, 245, 248}, 1);
        // One button per open window, in the order they were opened. The one
        // showing is bright with a cyan underline; a minimised one is dim, and
        // clicking it brings it back. (windows.hpp lays the buttons out and
        // handles the clicks.)
        wm::set_screen(static_cast<int>(width), static_cast<int>(height));
        for (int k = 0; k < wm::open_count(); ++k) {
            const int slot = wm::dock[k];
            const wm::Frame b = wm::dock_button(k);
            const bool showing = wm::state_of(slot) == wm::State::Active;
            const bool growing = g_open_app != nullptr && wm::app_of(slot) == g_open_app;
            const std::size_t grown_w = growing
                ? static_cast<std::size_t>(b.w) * static_cast<std::size_t>(g_open_progress) / 100
                : static_cast<std::size_t>(b.w);
            surface::fill_pixel_rect(b.x, b.y, grown_w, b.h,
                                     showing ? surface::Color{30, 52, 66} : surface::Color{19, 35, 47});
            surface::fill_pixel_rect(b.x, b.y + b.h - 3, grown_w, 3,
                                     showing ? surface::Color{83, 220, 206} : surface::Color{62, 83, 94});
            if (!growing || g_open_progress >= 100) {          // the icon appears once it has grown
                surface::draw_rgb_bitmap(b.x + (b.w - static_cast<int>(ICON_SIZE)) / 2, b.y + 4,
                                         ICON_SIZE, ICON_SIZE, app_icon(wm::app_of(slot)));
            }
            fx::add(b.x, b.y, b.w, b.h);
        }
        std::size_t app_count = 0;
        desktop_apps(app_count);
        char apps_text[12] = {0};
        apps_text[0] = static_cast<char>('0' + app_count % 10);
        const char* suffix = " APPS";
        for (std::size_t i = 0; suffix[i]; ++i) apps_text[1 + i] = suffix[i];
        surface::draw_text(width > 112 ? width - 102 : 8, bar_y + 22,
                           apps_text, {165, 184, 193}, 1);
        return;
    }

    std::size_t row = surface::SCREEN_HEIGHT - 1;
    surface::fill_rect(0, row, surface::SCREEN_WIDTH, 1, ' ');
    surface::put_str_clipped(1, row, "[ Start ]   Home   Documents   Run   Power", 52);
}

} // namespace desktop_shell