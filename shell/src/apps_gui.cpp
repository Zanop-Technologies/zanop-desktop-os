#include "apps_gui.hpp"
#include "clock_offset.hpp"
#include "timezones.hpp"
#include "desktop.hpp"
#include "taskbar.hpp"
#include "legacy_shell.hpp"
#include "menubar.hpp"
#include "pointer.hpp"
#include "selection.hpp"
#include "note_format.hpp"
#include "fx.hpp"
#include "scrollbar.hpp"
#include "windows.hpp"
#include "wifi.hpp"
#include "notes_files.hpp"
#include "clipboard.hpp"
#include "drag_drop.hpp"
#include "../../../zanop-kernel/src/fs/bastion.hpp"
#include "embedded_cards.hpp"
#include "terminal_font.hpp"
#include "../../compositor/src/surface.hpp"
#include "../../input/src/input.hpp"
#include "../../login/src/login_screen.hpp"
#include "../../../zanop-kernel/src/fs/fs.hpp"
#include "../../../zanop-kernel/src/drivers/e1000.hpp"
#include "../../../zanop-kernel/src/net/arp.hpp"

namespace desktop_shell {
namespace {

using surface::Color;

constexpr Color DARK{12, 24, 36};
constexpr Color PANEL{237, 243, 245};
constexpr Color INK{29, 48, 58};
constexpr Color MUTED{103, 126, 136};
constexpr Color TEAL{83, 220, 206};
constexpr Color CORAL{226, 106, 94};
constexpr Color AMBER{240, 184, 84};
constexpr Color GREEN{104, 196, 124};

std::uint8_t read_rtc(std::uint8_t reg) {
    __asm__ volatile("outb %0, %1" : : "a"(reg), "Nd"(static_cast<std::uint16_t>(0x70)));
    std::uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(static_cast<std::uint16_t>(0x71)));
    return value;
}

std::uint8_t bcd_to_binary(std::uint8_t value) {
    return static_cast<std::uint8_t>((value & 0x0f) + ((value >> 4) * 10));
}

struct AppFrame {
    std::size_t x;
    std::size_t y;
    std::size_t width;
    std::size_t height;
};

std::size_t text_length(const char* text) {
    std::size_t length = 0;
    while (text[length] != '\0') ++length;
    return length;
}

void clear_text(char* text, std::size_t capacity) {
    for (std::size_t index = 0; index < capacity; ++index) text[index] = '\0';
}

bool append_path(char* output, std::size_t capacity, const char* parent,
                 const char* child) {
    std::size_t length = 0;
    while (parent[length] != '\0' && length + 1 < capacity) {
        output[length] = parent[length];
        ++length;
    }
    if (parent[length] != '\0') return false;
    if (length > 1) {
        if (length + 1 >= capacity) return false;
        output[length++] = '/';
    }
    for (std::size_t index = 0; child[index] != '\0'; ++index) {
        if (length + 1 >= capacity) return false;
        output[length++] = child[index];
    }
    output[length] = '\0';
    return true;
}

void move_to_parent(char* path) {
    std::size_t length = text_length(path);
    if (length <= 1) return;
    while (length > 1 && path[length - 1] != '/') --length;
    path[length == 1 ? 1 : length - 1] = '\0';
}

bool is_system_path(const char* path) {
    const char prefix[] = "/system/";
    if (text_length(path) == 7) {
        for (std::size_t index = 0; index < 7; ++index) {
            if (path[index] != prefix[index]) return false;
        }
        return true;
    }
    for (std::size_t index = 0; index < sizeof(prefix) - 1; ++index) {
        if (path[index] != prefix[index]) return false;
    }
    return true;
}

bool in_rect(int px, int py, std::size_t x, std::size_t y, std::size_t w, std::size_t h) {
    return px >= static_cast<int>(x) && px < static_cast<int>(x + w) &&
           py >= static_cast<int>(y) && py < static_cast<int>(y + h);
}

// The window pop-up menus must stay inside (the desktop turns this off).
// Without it a menu near the window's edge would leave a piece of itself on
// the screen, because apps only repaint their own window.
bool g_menu_limited = false;
std::size_t g_menu_left = 0, g_menu_top = 0, g_menu_right = 0, g_menu_bottom = 0;

// The apps are laid out for a window of 640 by 440. In a smaller window the
// rest of the content would hang out over the desktop, so what lies outside the
// window (but inside that 640 by 440 area) is kept before the app draws and put
// back just before the screen is flipped. The same is done for the bottom bar
// when a window hangs over it, so the bar's buttons are never covered.
constexpr int OVERFLOW_W = 640, OVERFLOW_H = 440;
constexpr std::size_t BAR_PIXELS = 2560 * 96;
std::uint32_t g_ring[OVERFLOW_W * OVERFLOW_H];
std::uint32_t g_bar[BAR_PIXELS];
bool g_ring_valid = false;                                        // the area around a small window is kept
bool g_bar_valid = false;                                         // the bottom bar is kept
int g_ring_slot = -1;
int g_ring_x = 0, g_ring_y = 0, g_ring_w = 0, g_ring_h = 0;       // the area kept (on the screen)
int g_ring_fx = 0, g_ring_fy = 0, g_ring_fw = 0, g_ring_fh = 0;   // the window (may reach past the screen)
int g_bar_y = 0, g_bar_w = 0;

void ring_capture(int fx0, int fy0, int fw, int fh) {
    g_ring_valid = false;
    g_bar_valid = false;
    const int sw = static_cast<int>(surface::pixel_width());
    const int sh = static_cast<int>(surface::pixel_height());
    g_ring_fx = fx0; g_ring_fy = fy0; g_ring_fw = fw; g_ring_fh = fh;
    g_ring_slot = wm::cur;
    g_bar_y = sh - wm::BOTTOM_BAR_H;
    g_bar_w = sw;
    if (fy0 + fh > g_bar_y && static_cast<std::size_t>(sw) * static_cast<std::size_t>(wm::BOTTOM_BAR_H) <= BAR_PIXELS) {
        surface::read_pixels(0, static_cast<std::size_t>(g_bar_y), static_cast<std::size_t>(sw),
                             static_cast<std::size_t>(wm::BOTTOM_BAR_H), g_bar, static_cast<std::size_t>(sw));
        g_bar_valid = true;
    }
    if (fw >= OVERFLOW_W && fh >= OVERFLOW_H) return;
    g_ring_x = fx0 < 0 ? 0 : fx0;
    g_ring_y = fy0 < 0 ? 0 : fy0;
    const int x1 = fx0 + OVERFLOW_W > sw ? sw : fx0 + OVERFLOW_W;
    const int y1 = fy0 + OVERFLOW_H > sh ? sh : fy0 + OVERFLOW_H;
    g_ring_w = x1 - g_ring_x;
    g_ring_h = y1 - g_ring_y;
    if (g_ring_w <= 0 || g_ring_h <= 0) return;
    surface::read_pixels(static_cast<std::size_t>(g_ring_x), static_cast<std::size_t>(g_ring_y),
                         static_cast<std::size_t>(g_ring_w), static_cast<std::size_t>(g_ring_h),
                         g_ring, OVERFLOW_W);
    g_ring_valid = true;
}

void ring_apply() {
    if ((!g_ring_valid && !g_bar_valid) || wm::cur < 0 || wm::cur != g_ring_slot) return;
    const wm::Frame now = wm::slots[wm::cur].frame;
    if (now.x != g_ring_fx || now.y != g_ring_fy || now.w != g_ring_fw || now.h != g_ring_fh) return;
    if (g_ring_valid) {
        const int right = g_ring_fx + g_ring_fw, bottom = g_ring_fy + g_ring_fh;      // the window's edges
        const int box_r = g_ring_x + g_ring_w, box_b = g_ring_y + g_ring_h;
        if (right < box_r) {                                       // what lies right of the window
            const int x0 = right > g_ring_x ? right : g_ring_x;
            surface::write_pixels(static_cast<std::size_t>(x0), static_cast<std::size_t>(g_ring_y),
                                  static_cast<std::size_t>(box_r - x0), static_cast<std::size_t>(g_ring_h),
                                  g_ring + (x0 - g_ring_x), OVERFLOW_W);
        }
        if (bottom < box_b) {                                      // and what lies below it
            const int y0 = bottom > g_ring_y ? bottom : g_ring_y;
            const int x1 = right < box_r ? right : box_r;
            if (x1 > g_ring_x)
                surface::write_pixels(static_cast<std::size_t>(g_ring_x), static_cast<std::size_t>(y0),
                                      static_cast<std::size_t>(x1 - g_ring_x), static_cast<std::size_t>(box_b - y0),
                                      g_ring + (y0 - g_ring_y) * OVERFLOW_W, OVERFLOW_W);
        }
        // the window's shadow is part of it
        const surface::Color shadow{7, 16, 25};
        surface::fill_pixel_rect(static_cast<std::size_t>(g_ring_fx + g_ring_fw), static_cast<std::size_t>(g_ring_fy + 10),
                                 9, static_cast<std::size_t>(g_ring_fh), shadow);
        surface::fill_pixel_rect(static_cast<std::size_t>(g_ring_fx + 9), static_cast<std::size_t>(g_ring_fy + g_ring_fh),
                                 static_cast<std::size_t>(g_ring_fw), 10, shadow);
    }
    if (g_bar_valid)                                               // the bottom bar stays on top of the window
        surface::write_pixels(0, static_cast<std::size_t>(g_bar_y), static_cast<std::size_t>(g_bar_w),
                              static_cast<std::size_t>(wm::BOTTOM_BAR_H), g_bar, static_cast<std::size_t>(g_bar_w));
}

AppFrame draw_frame(const char* title, const char* subtitle, bool dark_theme = false) {
    // Where the window is (centred until it is moved), and how big (see windows.hpp).
    const wm::Frame place = wm::current_frame();
    AppFrame frame{static_cast<std::size_t>(place.x), static_cast<std::size_t>(place.y),
                   static_cast<std::size_t>(place.w), static_cast<std::size_t>(place.h)};
    const bool maximised = wm::cur >= 0 && wm::slots[wm::cur].maximised;
    g_menu_limited = true;
    {   // pop-up menus stay on the part of the window that is on the screen
        const int menu_sw = static_cast<int>(surface::pixel_width());
        const int menu_sh = static_cast<int>(surface::pixel_height());
        g_menu_left = place.x > 0 ? static_cast<std::size_t>(place.x) : 0;
        g_menu_top = static_cast<std::size_t>(place.y);
        g_menu_right = static_cast<std::size_t>(place.x + place.w < menu_sw ? place.x + place.w : menu_sw);
        g_menu_bottom = static_cast<std::size_t>(place.y + place.h < menu_sh ? place.y + place.h : menu_sh);
    }
    wm::set_frame({static_cast<int>(frame.x), static_cast<int>(frame.y),
                   static_cast<int>(frame.width), static_cast<int>(frame.height)});
    if (wm::cur >= 0 && !maximised)
        ring_capture(static_cast<int>(frame.x), static_cast<int>(frame.y),
                     static_cast<int>(frame.width), static_cast<int>(frame.height));
    else g_ring_valid = false;
    fx::clear();                                   // a fresh screen: re-register what is clickable
    if (frame.width > 100 && !maximised)           // the title bar drags the window
        fx::add_shape(frame.x, frame.y, frame.width - 98, wm::TITLE_H, fx::Shape::grab);
    fx::add(frame.x + frame.width - 46, frame.y + 8, 40, 40);   // close square
    if (frame.width >= 120) {
        fx::add(frame.x + frame.width - 72, frame.y + 8, 26, 40);   // maximise square (see windows.hpp)
        fx::add(frame.x + frame.width - 98, frame.y + 8, 26, 40);   // minimise square
    }
    for (int k = 0; k < wm::open_count(); ++k) {   // the windows' buttons on the bottom bar
        const wm::Frame b = wm::dock_button(k);
        fx::add(b.x, b.y, b.w, b.h);
    }

    if (!maximised && frame.width >= 120 && frame.height >= 120) {   // edges and corners resize (see windows.hpp)
        const std::size_t o = wm::GRIP_OUT, i = wm::GRIP_IN;
        const std::size_t gx = frame.x - o;                      // (may be "below" 0: regions are signed)
        const std::size_t gy = frame.y - o;
        fx::add_shape(gx, gy, o + i, frame.height + 2 * o, fx::Shape::resize);
        fx::add_shape(frame.x + frame.width - i, gy, o + i, frame.height + 2 * o, fx::Shape::resize);
        fx::add_shape(gx, gy, frame.width + 2 * o, o + i, fx::Shape::resize);
        fx::add_shape(gx, frame.y + frame.height - i, frame.width + 2 * o, o + i, fx::Shape::resize);
    }
    if (g_ring_valid) fx::set_clip(frame.x, frame.y, frame.width, frame.height);   // cut-off content is not clickable
    surface::fill_pixel_rect(frame.x + 9, frame.y + 10, frame.width, frame.height, {7, 16, 25});
    surface::fill_pixel_rect(frame.x, frame.y, frame.width, frame.height, dark_theme ? DARK : PANEL);
    surface::fill_pixel_rect(frame.x, frame.y, frame.width, 58, DARK);
    surface::fill_pixel_rect(frame.x, frame.y + 56, frame.width, 2, TEAL);
    surface::draw_text(frame.x + 24, frame.y + 18, title, {238, 245, 248}, 2);
    surface::draw_text(frame.x + 24, frame.y + 76, subtitle, dark_theme ? Color{172, 188, 198} : MUTED, 1);
    surface::fill_pixel_rect(frame.x + frame.width - 36, frame.y + 20, 14, 14, CORAL);
    if (frame.width >= 120) {
        // Minimise: amber square with a dash. Maximise: green square with a
        // box, or two boxes (restore) when the window is already maximised.
        surface::fill_pixel_rect(frame.x + frame.width - 88, frame.y + 20, 14, 14, AMBER);
        surface::fill_pixel_rect(frame.x + frame.width - 85, frame.y + 30, 8, 2, DARK);
        const std::size_t gx = frame.x + frame.width - 62, gy = frame.y + 20;
        surface::fill_pixel_rect(gx, gy, 14, 14, GREEN);
        if (!maximised) {
            surface::fill_pixel_rect(gx + 3, gy + 3, 8, 8, DARK);
            surface::fill_pixel_rect(gx + 5, gy + 5, 4, 4, GREEN);
        } else {
            surface::fill_pixel_rect(gx + 5, gy + 2, 7, 7, DARK);
            surface::fill_pixel_rect(gx + 7, gy + 4, 3, 3, GREEN);
            surface::fill_pixel_rect(gx + 2, gy + 5, 7, 7, DARK);
            surface::fill_pixel_rect(gx + 4, gy + 7, 3, 3, GREEN);
        }
    }
    surface::draw_text(frame.x + 24, frame.y + frame.height - 25,
                       "ESC BACK", dark_theme ? Color{172, 188, 198} : MUTED, 1);
    // No flip here: the caller paints its content on top and flips once with
    // present_frame(). Flipping the bare frame first showed an empty window
    // for a moment on every redraw, which looked like a glitch on each click.
    return frame;
}

// Flips a finished app window to the display, once. The whole screen is
// flipped, not just the window: hover and press highlights are painted straight
// onto the display (see fx.hpp), and a highlight left on the desktop icon that
// opened the app would stay behind if only the window area were redrawn.
void present_frame(const AppFrame&) {
    pointer::present();
}

// Like input::read_scancode(), but key releases are swallowed. A release changes
// nothing on screen, yet it used to redraw the whole window (every key press
// makes two events). scancode_to_ascii() still sees them so Shift keeps working.
std::uint8_t read_press() {
    while (true) {
        const std::uint8_t code = input::read_scancode();
        if (code >= 0x80 && code < 0xE0) {
            (void)input::scancode_to_ascii(code);
            continue;
        }
        return code;
    }
}

// True if `code` is a mouse click on the red close square draw_frame() paints
// (with a more forgiving hit area). Every app treats it like pressing ESC to leave.
bool is_close_click(const AppFrame& frame, std::uint8_t code) {
    return code == input::SC_MOUSE_CLICK &&
           in_rect(input::last_click_x(), input::last_click_y(),
                   frame.x + frame.width - 46, frame.y + 8, 40, 40);
}

// Busy-waits about `spins` pause instructions, but looks at the keyboard and
// mouse every few hundred of them, so the pointer keeps moving smoothly in apps
// that animate on a timer (a single long uninterrupted delay made it jump).
// Returns a key press or mouse click as soon as one arrives, else nullopt.
std::optional<std::uint8_t> wait_for_input(unsigned spins) {
    constexpr unsigned CHUNK = 1500;
    while (true) {
        const unsigned n = spins > CHUNK ? CHUNK : spins;
        for (unsigned i = 0; i < n; ++i) __asm__ volatile("pause");
        spins -= n;
        if (auto code = input::try_read_scancode()) return code;
        if (spins == 0) return std::nullopt;
    }
}

// -- mouse-aware input for the Settings and Wi-Fi screens -------------------
struct UiEvent {
    bool is_click;
    std::uint8_t scancode;
    int x;
    int y;
};

// A clickable button: filled box with a label.
void draw_button(std::size_t x, std::size_t y, std::size_t w, const char* label) {
    fx::add(x, y, w, 26);
    surface::fill_pixel_rect(x, y, w, 26, {208, 222, 226});
    surface::fill_pixel_rect(x, y + 24, w, 2, TEAL);
    surface::draw_text(x + 10, y + 7, label, INK, 1);
}

// A small pop-up menu at the pointer (right-click). Shows `count` labels, waits,
// and returns the index of the item clicked, or -1 if the person clicked
// elsewhere, pressed ESC or right-clicked again. The caller redraws its screen
// afterwards, which also removes the menu. A label starting with '~' is shown
// greyed out (without the '~'): it cannot be chosen, and the pointer shows the
// not-allowed cursor over it; clicking it leaves the menu open.
int context_menu(int at_x, int at_y, const char* const* labels, std::size_t count) {
    struct PopupScope { PopupScope() { wm::popup_open = true; } ~PopupScope() { wm::popup_open = false; } } popup_scope;
    constexpr std::size_t ITEM_H = 26;
    constexpr std::size_t WIDTH = 120;
    const std::size_t height = count * ITEM_H;
    const std::size_t hot_before = fx::hot_count;   // the menu's hover areas go away with it
    auto forget_menu = [&]() {
        fx::hot_count = hot_before;
        if (fx::cur >= static_cast<int>(hot_before)) fx::cur = -1;
    };
    std::size_t x = at_x > 0 ? static_cast<std::size_t>(at_x) : 0;
    std::size_t y = at_y > 0 ? static_cast<std::size_t>(at_y) : 0;
    if (x + WIDTH + 6 > surface::pixel_width()) x = surface::pixel_width() - WIDTH - 6;
    if (y + height + 6 > surface::pixel_height()) y = surface::pixel_height() - height - 6;
    if (g_menu_limited) {
        // Keep clear of the window's outer 12 pixels (frame and shadow), which
        // apps do not repaint when the menu closes.
        constexpr std::size_t MARGIN = 12;
        if (x + WIDTH + MARGIN > g_menu_right) x = g_menu_right > WIDTH + MARGIN ? g_menu_right - WIDTH - MARGIN : 0;
        if (y + height + MARGIN > g_menu_bottom) y = g_menu_bottom > height + MARGIN ? g_menu_bottom - height - MARGIN : 0;
        if (x < g_menu_left + MARGIN) x = g_menu_left + MARGIN;
        if (y < g_menu_top + 60) y = g_menu_top + 60;
    }
    surface::fill_pixel_rect(x + 4, y + 4, WIDTH, height, {7, 16, 25});      // shadow
    surface::fill_pixel_rect(x - 2, y - 2, WIDTH + 4, height + 4, TEAL);     // border
    for (std::size_t i = 0; i < count; ++i) {
        const bool off = labels[i][0] == '~';
        surface::fill_pixel_rect(x, y + i * ITEM_H, WIDTH, ITEM_H, {232, 240, 242});
        surface::draw_text(x + 12, y + i * ITEM_H + 8, off ? labels[i] + 1 : labels[i],
                           off ? MUTED : INK, 1);
        if (off) fx::add_shape(x, y + i * ITEM_H, WIDTH, ITEM_H, fx::Shape::forbidden);
        else fx::add(x, y + i * ITEM_H, WIDTH, ITEM_H);
    }
    surface::present_rect(x - 2, y - 2, WIDTH + 10, height + 10);
    while (true) {
        const std::uint8_t code = read_press();
        if (code == input::SC_MOUSE_CLICK) {
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            bool on_unavailable = false;
            for (std::size_t i = 0; i < count; ++i) {
                if (!in_rect(cx, cy, x, y + i * ITEM_H, WIDTH, ITEM_H)) continue;
                if (labels[i][0] == '~') { on_unavailable = true; break; }
                forget_menu();
                return static_cast<int>(i);
            }
            if (on_unavailable) continue;      // greyed out: nothing happens, the menu stays
            forget_menu();
            return -1;
        }
        if (code == input::SC_MOUSE_RIGHT || code == 0x01) { forget_menu(); return -1; }
    }
}

// Waits for a key press or a mouse click (the pointer is handled by the input layer).
UiEvent wait_ui_event() {
    const std::uint8_t code = read_press();
    if (code == input::SC_MOUSE_CLICK) return {true, 0, input::last_click_x(), input::last_click_y()};
    return {false, code, 0, 0};
}

bool close_clicked(const AppFrame& frame, const UiEvent& e) {
    return e.is_click &&
           in_rect(e.x, e.y, frame.x + frame.width - 46, frame.y + 8, 40, 40);
}

int clock_offset_minutes = 0;
constexpr char CLOCK_PATH[] = "/system/CLOCK.CFG";
bool clock_config_loaded = false;
std::size_t clock_config_device = 0;
const char* clock_config_status = "SESSION ONLY";

void load_clock_offset() {
    if (!FS::is_mounted()) {
        clock_config_loaded = false;
        clock_config_status = "SESSION ONLY (NO DISK)";
        return;
    }
    const auto device = FS::mounted_device();
    if (clock_config_loaded && clock_config_device == device) return;
    clock_config_loaded = true;
    clock_config_device = device;
    clock_offset_minutes = 0;
    clock_config_status = "NO SAVED OFFSET";
    std::uint8_t data[clock_offset::SIZE]{};
    std::size_t size = 0;
    if (FS::read_file(CLOCK_PATH, data, sizeof(data), size) &&
        size == sizeof(data) && clock_offset::decode(data, clock_offset_minutes)) {
        clock_config_status = "OFFSET SAVED";
    }
}

void save_clock_offset() {
    if (!FS::is_mounted()) {
        clock_config_loaded = false;
        clock_config_status = "SESSION ONLY (NO DISK)";
        return;
    }
    const pointer::Busy busy;
    std::uint8_t data[clock_offset::SIZE]{};
    const bool saved = clock_offset::encode(clock_offset_minutes, data) &&
                       FS::write_file(CLOCK_PATH, data, sizeof(data));
    clock_config_status = saved ? "OFFSET SAVED" : "SESSION ONLY (SAVE FAILED)";
}

bool pick_timezone();   // defined with the list helpers below

void draw_clock() {
    load_clock_offset();
    constexpr Color ORANGE{246, 166, 105};
    // Chrome is static, so paint it once. The poll loop below runs hundreds of
    // times a second; rebuilding the whole window every one of those is what
    // made the clock feel slow and stuttery.
    AppFrame frame = draw_frame("CLOCK", "HARDWARE CLOCK READ AS UTC, PLUS YOUR TIME ZONE");
    auto draw_chrome = [&]() {
        frame = draw_frame("CLOCK", "HARDWARE CLOCK READ AS UTC, PLUS YOUR TIME ZONE");
        surface::fill_pixel_rect(frame.x + 80, frame.y + 350, frame.width - 160, 2,
                                 {207, 220, 223});
        draw_button(frame.x + frame.width - 32 - 120, frame.y + 276, 120, "TIME ZONE");
        surface::draw_text(frame.x + 90, frame.y + 366,
                           "Z OR CLICK TIME ZONE TO PICK A ZONE", INK, 1);
        surface::draw_text(frame.x + 90, frame.y + 384,
                           "USE + / - TO FINE TUNE BY 15 MINUTES", INK, 1);
        pointer::present();
    };
    draw_chrome();
    std::uint8_t previous_second = 0xFF;
    while (true) {
        const int rtc_hour = bcd_to_binary(read_rtc(0x04));
        const int rtc_minute = bcd_to_binary(read_rtc(0x02));
        const int adjusted = (rtc_hour * 60 + rtc_minute + clock_offset_minutes + 1440) % 1440;
        const int hour = adjusted / 60;
        const int minute = adjusted % 60;
        const std::uint8_t second = bcd_to_binary(read_rtc(0x00));
        if (second != previous_second) {
            char time[9] = {
                static_cast<char>('0' + hour / 10), static_cast<char>('0' + hour % 10), ':',
                static_cast<char>('0' + minute / 10), static_cast<char>('0' + minute % 10), ':',
                static_cast<char>('0' + second / 10), static_cast<char>('0' + second % 10), '\0'
            };
            surface::fill_pixel_rect(frame.x + 32, frame.y + 176,
                                     frame.width - 64, 92, PANEL);
            surface::draw_text(frame.x + 32, frame.y + 190, time, ORANGE, 12);
            const int magnitude = clock_offset_minutes < 0 ? -clock_offset_minutes : clock_offset_minutes;
            (void)magnitude;
            char offset[10];
            timezones::format_offset(clock_offset_minutes, offset);
            const int zone = timezones::find(clock_offset_minutes);
            surface::fill_pixel_rect(frame.x + 32, frame.y + 280, frame.width - 64 - 130, 24, PANEL);
            surface::draw_text(frame.x + 32, frame.y + 280, offset, INK, 1);
            surface::draw_text(frame.x + 32 + 11 * 6, frame.y + 280,
                               zone >= 0 ? timezones::ZONES[zone].name : "CUSTOM OFFSET", TEAL, 1);
            surface::fill_pixel_rect(frame.x + 32, frame.y + 310, frame.width - 64, 18, PANEL);
            surface::draw_text(frame.x + 32, frame.y + 310, clock_config_status, MUTED, 1);
            previous_second = second;
            pointer::present();
        }

        auto code = wait_for_input(300000);
        if (code && (*code == 0x01 || is_close_click(frame, *code))) return;
        if (code && *code == input::SC_REDRAW) {     // the window moved or changed size
            draw_chrome();
            previous_second = 0xFF;
            continue;
        }
        if (code) {
            auto key = input::scancode_to_ascii(*code);
            const bool zone_button = *code == input::SC_MOUSE_CLICK &&
                in_rect(input::last_click_x(), input::last_click_y(),
                        frame.x + frame.width - 32 - 120, frame.y + 276, 120, 26);
            if (zone_button || (key && (*key == 'z' || *key == 'Z'))) {
                if (pick_timezone()) save_clock_offset();
                draw_chrome();
                previous_second = 0xFF;
                continue;
            }
            if (key && (*key == '+' || *key == '=') && clock_offset_minutes < clock_offset::MAX) {
                clock_offset_minutes += clock_offset::STEP;
                save_clock_offset();
                previous_second = 0xFF;
            } else if (key && *key == '-' && clock_offset_minutes > clock_offset::MIN) {
                clock_offset_minutes -= clock_offset::STEP;
                save_clock_offset();
                previous_second = 0xFF;
            }
        }
    }
}

void draw_integer(int value, char* output, std::size_t capacity) {
    char reversed[16];
    std::size_t length = 0;
    bool negative = value < 0;
    unsigned magnitude = negative ? 0u - static_cast<unsigned>(value) : static_cast<unsigned>(value);
    do {
        reversed[length++] = static_cast<char>('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude != 0 && length < sizeof(reversed));
    if (negative && length < sizeof(reversed)) reversed[length++] = '-';
    std::size_t out = 0;
    while (length > 0 && out + 1 < capacity) output[out++] = reversed[--length];
    output[out] = '\0';
}

bool evaluate(const char* expression, char* result, std::size_t capacity) {
    constexpr long long max_value = __INT_MAX__;
    constexpr long long min_value = -max_value - 1;
    long long left = 0;
    long long right = 0;
    std::size_t index = 0;
    if (expression[index] < '0' || expression[index] > '9') return false;
    while (expression[index] >= '0' && expression[index] <= '9') {
        left = left * 10 + expression[index++] - '0';
        if (left > max_value) return false;
    }
    const char operation = expression[index++];
    if (operation != '+' && operation != '-' && operation != '*' && operation != '/') return false;
    if (expression[index] < '0' || expression[index] > '9') return false;
    while (expression[index] >= '0' && expression[index] <= '9') {
        right = right * 10 + expression[index++] - '0';
        if (right > max_value) return false;
    }
    if (expression[index] != '\0') return false;
    if (operation == '+') left += right;
    else if (operation == '-') left -= right;
    else if (operation == '*') left *= right;
    else {
        if (right == 0) return false;
        left /= right;
    }
    if (left < min_value || left > max_value) return false;
    draw_integer(static_cast<int>(left), result, capacity);
    return true;
}

// What a paste puts into a text box: copied text; a copied file's contents when
// `file_contents` is set; otherwise the path of a copied file or folder.
const char* clipboard_as_text(bool file_contents) {
    using namespace clipboard;
    if (current.kind == Kind::Text) return current.text;
    if (current.kind != Kind::Entry) return "";
    if (file_contents && !current.is_directory) {
        const char* content = FS::read_file(current.path);
        return content != nullptr ? content : "";
    }
    if (current.entry_count > 1) {            // several paths, separated by spaces
        static char joined[clipboard::MAX_ENTRIES * (clipboard::PATH_CAPACITY + 1)];
        std::size_t o = 0;
        for (std::size_t i = 0; i < current.entry_count; ++i) {
            if (i) joined[o++] = ' ';
            for (std::size_t k = 0; current.paths[i][k] != '\0'; ++k) joined[o++] = current.paths[i][k];
        }
        joined[o] = '\0';
        return joined;
    }
    return current.path;
}

// Pastes into the calculator's expression; only 0-9 + - * / are kept.
void calc_paste(char* expression, std::size_t capacity) {
    if (clipboard::current.kind == clipboard::Kind::Entry && clipboard::current.is_directory) return;
    const char* source = clipboard_as_text(true);
    std::size_t length = text_length(expression);
    for (std::size_t i = 0; source[i] != '\0' && length + 1 < capacity; ++i) {
        const char c = source[i];
        if ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '*' || c == '/') expression[length++] = c;
    }
    expression[length] = '\0';
}

// Removes the selected part of the calculator's expression.
void erase_selection(char* expression, selection::Range& sel) {
    selection::erase(expression, text_length(expression), sel);
}

void draw_calculator() {
    char expression[32];
    char result[32];
    clear_text(expression, sizeof(expression));
    clear_text(result, sizeof(result));
    bool has_result = false;
    selection::Range sel;                    // part of the expression picked by dragging
    bool dragging = false;
    const char* keys[] = {"7", "8", "9", "/", "4", "5", "6", "*",
                          "1", "2", "3", "-", "0", "", "=", "+"};
    while (true) {
        AppFrame frame = draw_frame("CALCULATOR", "CLICK THE KEYS OR TYPE, THEN ENTER");
        const std::size_t tool_x = frame.x + frame.width - 32 - 56;
        draw_button(tool_x - 64, frame.y + 70, 56, "CLR");
        draw_button(tool_x, frame.y + 70, 56, "DEL");
        surface::fill_pixel_rect(frame.x + 32, frame.y + 112, frame.width - 64, 62, {218, 231, 233});
        const std::size_t columns = frame.width > 100
            ? (frame.width - 100) / surface::text_advance(1) : 1;
        const std::size_t length = text_length(expression);
        const std::size_t offset = length > columns ? length - columns : 0;
        sel.clamp(length);
        if (!sel.empty()) {
            const std::size_t adv = surface::text_advance(1);
            const std::size_t lo = sel.lo() > offset ? sel.lo() - offset : 0;
            const std::size_t hi = sel.hi() > offset ? sel.hi() - offset : 0;
            if (hi > lo) surface::fill_pixel_rect(frame.x + 50 + lo * adv, frame.y + 119,
                                                  (hi - lo) * adv, 17, {170, 214, 210});
        }
        surface::draw_text(frame.x + 50, frame.y + 122,
                           expression[0] ? expression + offset : "0", INK, 1);
        if (has_result) {
            surface::draw_text(frame.x + 50, frame.y + 142, result,
                               result[0] == 'E' ? Color{145, 28, 28} : INK, 1);
        }

        const std::size_t key_width = (frame.width - 96) / 4;
        const std::size_t key_height = 42;
        for (std::size_t index = 0; index < 16; ++index) {
            const std::size_t col = index % 4;
            const std::size_t row = index / 4;
            const std::size_t x = frame.x + 32 + col * (key_width + 8);
            const std::size_t y = frame.y + 198 + row * (key_height + 8);
            const Color key_color = col == 3 ? Color{83, 180, 194} : Color{220, 231, 233};
            fx::add(x, y, key_width, key_height);
            surface::fill_pixel_rect(x, y, key_width, key_height, key_color);
            surface::draw_text(x + key_width / 2 - 3, y + 17, keys[index], INK, 1);
        }

        present_frame(frame);
        auto index_at_pointer = [&]() -> std::size_t {
            const std::size_t adv = surface::text_advance(1);
            const int rel = pointer::cursor_x - static_cast<int>(frame.x + 50);
            std::size_t at = rel <= 0 ? 0 : (static_cast<std::size_t>(rel) + adv / 2) / adv;
            at += offset;
            return at > length ? length : at;
        };
        std::uint8_t code = 0;
        while (true) {
            if (dragging) {
                (void)input::try_read_scancode();
                if (!pointer::left_down) { dragging = false; break; }
                const std::size_t at = index_at_pointer();
                if (at != sel.caret) { sel.extend(at); break; }
                continue;
            }
            code = read_press();
            break;
        }
        if (code == 0) continue;
        if (code == 0x01 || is_close_click(frame, code)) return;
        if (code == input::SC_MOUSE_CLICK &&
            in_rect(input::last_click_x(), input::last_click_y(), frame.x + 32, frame.y + 112,
                    frame.width - 64, 28)) {
            // Press on the typed numbers: dragging selects part of them.
            sel.start(index_at_pointer());
            dragging = true;
            continue;
        }
        if (code == input::SC_MOUSE_RIGHT) {
            // Right-click: copy what is typed or the answer, paste numbers and
            // signs, or clear. Only 0-9 + - * / are kept when pasting.
            enum { C_SEL, C_EXPR, C_RESULT, C_PASTE, C_CLEAR };
            const char* labels[5];
            int actions[5];
            std::size_t n = 0;
            if (!sel.empty()) { labels[n] = "COPY SELECTION"; actions[n++] = C_SEL; }
            if (expression[0]) { labels[n] = "COPY EXPRESSION"; actions[n++] = C_EXPR; }
            if (has_result && result[0] != 'E') { labels[n] = "COPY RESULT"; actions[n++] = C_RESULT; }
            labels[n] = clipboard::has_contents() ? "PASTE" : "~PASTE"; actions[n++] = C_PASTE;
            if (expression[0]) { labels[n] = "CLEAR"; actions[n++] = C_CLEAR; }
            if (n == 0) continue;
            const int choice = context_menu(input::last_click_x(), input::last_click_y(), labels, n);
            if (choice < 0) continue;
            if (actions[choice] == C_SEL) clipboard::set_text(expression + sel.lo(), sel.length());
            else if (actions[choice] == C_EXPR) clipboard::set_text(expression, text_length(expression));
            else if (actions[choice] == C_RESULT) clipboard::set_text(result, text_length(result));
            else if (actions[choice] == C_CLEAR) {
                clear_text(expression, sizeof(expression));
                sel.clear();
                has_result = false;
            } else {
                if (!sel.empty()) erase_selection(expression, sel);
                calc_paste(expression, sizeof(expression));
                has_result = false;
            }
            continue;
        }
        std::optional<char> character;
        if (code == input::SC_MOUSE_CLICK) {
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            if (in_rect(cx, cy, tool_x, frame.y + 70, 56, 26)) {
                character = '\b';
            } else if (in_rect(cx, cy, tool_x - 64, frame.y + 70, 56, 26)) {
                clear_text(expression, sizeof(expression));
                has_result = false;
                continue;
            } else {
                for (std::size_t index = 0; index < 16; ++index) {
                    const std::size_t kx = frame.x + 32 + (index % 4) * (key_width + 8);
                    const std::size_t ky = frame.y + 198 + (index / 4) * (key_height + 8);
                    if (in_rect(cx, cy, kx, ky, key_width, key_height)) {
                        character = keys[index][0] == '=' ? '\n' : keys[index][0];
                        break;
                    }
                }
            }
        } else {
            character = input::scancode_to_ascii(code);
        }
        if (!character) continue;
        if (*character == input::KEY_COPY || *character == input::KEY_CUT) {
            // Ctrl+C copies the answer (or what is typed); Ctrl+X cuts what is typed.
            if (!sel.empty()) clipboard::set_text(expression + sel.lo(), sel.length());
            else if (*character == input::KEY_COPY && has_result && result[0] != 'E')
                clipboard::set_text(result, text_length(result));
            else if (expression[0]) clipboard::set_text(expression, text_length(expression));
            if (*character == input::KEY_CUT && !sel.empty()) {
                erase_selection(expression, sel);
                has_result = false;
            } else if (*character == input::KEY_CUT && expression[0]) {
                clear_text(expression, sizeof(expression));
                has_result = false;
            }
            continue;
        }
        if (*character == input::KEY_SELECT_ALL) { sel.select_all(text_length(expression)); continue; }
        if (*character == input::KEY_PASTE) {
            if (!sel.empty()) erase_selection(expression, sel);
            calc_paste(expression, sizeof(expression));
            has_result = false;
            continue;
        }
        if (*character == '\n') {
            sel.clear();
            has_result = evaluate(expression, result, sizeof(result));
            if (!has_result) {
                const char* error = "ERROR";
                for (std::size_t i = 0; error[i] != '\0'; ++i) result[i] = error[i];
                result[text_length(error)] = '\0';
                has_result = true;
            }
        } else if (*character == '\b') {
            const std::size_t length = text_length(expression);
            if (!sel.empty()) erase_selection(expression, sel);
            else if (length > 0) expression[length - 1] = '\0';
            has_result = false;
        } else if (((*character >= '0' && *character <= '9') ||
                    *character == '+' || *character == '-' || *character == '*' ||
                    *character == '/') && text_length(expression) - sel.length() < sizeof(expression) - 1) {
            // Typing over a selection replaces it where it was.
            std::size_t at = text_length(expression);
            if (!sel.empty()) { at = sel.lo(); erase_selection(expression, sel); }
            const std::size_t length = text_length(expression);
            for (std::size_t i = length + 1; i > at; --i) expression[i] = expression[i - 1];
            expression[at] = *character;
            has_result = false;
        }
    }
}

// -- NOTES ------------------------------------------------------------------
// One note per .txt file in /home/Documents. The list screen picks a note (or
// makes, renames or deletes one); the editor edits a single note. The file the
// app always used (note.txt) is simply the first note, so nothing is lost.
constexpr const char* NOTES_DIR = "/home/Documents";
constexpr const char* OLD_NOTES_DIR = "/home/DOCS";   // where earlier versions kept notes
constexpr std::size_t NOTES_MAX = 32;
constexpr std::size_t NOTE_SIZE = 256;     // the file system holds 255 characters per file

struct NoteList {
    char names[NOTES_MAX][notes_files::NAME_CAPACITY];
    std::size_t count;
};

void notes_path(char* out, std::size_t capacity, const char* file_name) {
    std::size_t length = 0;
    for (const char* p = NOTES_DIR; *p && length + 1 < capacity; ++p) out[length++] = *p;
    if (length + 1 < capacity) out[length++] = '/';
    for (std::size_t i = 0; file_name[i] && length + 1 < capacity; ++i) out[length++] = file_name[i];
    out[length] = '\0';
}

// Notes written by the old Notes app may sit in the root as /note.txt; copy
// that into the notes folder once (the original is left alone).
void notes_migrate_legacy() {
    if (!FS::is_directory(NOTES_DIR)) FS::create_directory(NOTES_DIR);   // a disk made by an older version
    if (FS::read_file("/home/Documents/NOTE.TXT") == nullptr) {
        if (const char* old_note = FS::read_file("/note.txt")) FS::create_file("/home/Documents/NOTE.TXT", old_note);
    }
    // Notes saved in /home/DOCS by earlier versions move to /home/Documents.
    if (!FS::is_directory(OLD_NOTES_DIR) || !FS::is_directory(NOTES_DIR)) return;
    FS::DirectoryEntry entry{};
    for (std::size_t i = 0; FS::directory_entry(OLD_NOTES_DIR, 0, entry); ++i) {
        if (entry.is_directory || i >= NOTES_MAX) break;
        char from[48], to[48];
        std::size_t n = 0;
        for (const char* p = OLD_NOTES_DIR; *p; ++p) from[n++] = *p;
        from[n++] = '/';
        for (const char* p = entry.name; *p && n + 1 < sizeof(from); ++p) from[n++] = *p;
        from[n] = '\0';
        notes_path(to, sizeof(to), entry.name);
        std::uint8_t data[NOTE_SIZE];
        std::size_t size = 0;
        const bool have = FS::read_file(from, data, sizeof(data), size);
        std::size_t existing = 0;
        if (have && !FS::file_size(to, existing)) FS::write_file(to, data, size);
        if (!FS::remove_file(from)) break;                    // keep going only while files can be moved
    }
}

const char* paste_into(const char* dir);   // defined with the Files app below
// Where a file dropped at (px, py) outside the Files window lands: the folder item
// under it on the desktop, else the desktop folder. False off the desktop proper.
bool desktop_drop_target(int px, int py, char* out, std::size_t capacity);
const char* count_message(std::size_t n, const char* what, const char* tail = "",
                          char* buffer = nullptr, std::size_t capacity = 0);

// True if what is on the clipboard can go into the notes folder: some text, or
// a .txt file (folders and other files are not notes).
bool notes_can_paste() {
    using namespace clipboard;
    if (current.kind == Kind::Text) return true;
    if (current.kind != Kind::Entry) return false;
    for (std::size_t i = 0; i < current.entry_count; ++i)
        if (current.directories[i] || !notes_files::has_txt_extension(base_name(current.paths[i]))) return false;
    return current.entry_count > 0;
}

void notes_load_list(NoteList& list) {
    list.count = 0;
    const std::size_t entries = FS::directory_entry_count(NOTES_DIR);
    for (std::size_t index = 0; index < entries && list.count < NOTES_MAX; ++index) {
        FS::DirectoryEntry entry{};
        if (!FS::directory_entry(NOTES_DIR, index, entry)) continue;
        if (entry.is_directory || !notes_files::has_txt_extension(entry.name)) continue;
        std::size_t k = 0;
        for (; entry.name[k] && k + 1 < notes_files::NAME_CAPACITY; ++k) list.names[list.count][k] = entry.name[k];
        list.names[list.count][k] = '\0';
        ++list.count;
    }
    notes_files::sort_names(list.names, list.count);
}

// Asks for a note name. `name` holds the starting text and receives the result
// (without ".txt"). Returns false if cancelled. `existing` is checked so two
// notes never share a name (`keep` is the note being renamed, which may keep its own).
bool notes_prompt_name(const char* title, char* name, std::size_t capacity,
                       const NoteList& existing, const char* keep) {
    const char* error = nullptr;
    while (true) {
        AppFrame frame = draw_frame("NOTES", title);
        surface::fill_pixel_rect(frame.x + 28, frame.y + 112, frame.width - 56,
                                 frame.height - 164, {250, 249, 239});
        surface::draw_text(frame.x + 46, frame.y + 132, "NAME", MUTED, 1);
        const std::size_t length = text_length(name);
        surface::fill_pixel_rect(frame.x + 46, frame.y + 152, 300, 30, {218, 231, 233});
        surface::draw_text(frame.x + 56, frame.y + 160, name, INK, 2);
        surface::fill_pixel_rect(frame.x + 56 + length * 12, frame.y + 160, 2, 16, TEAL);
        surface::draw_text(frame.x + 356, frame.y + 160, ".TXT", MUTED, 2);
        surface::draw_text(frame.x + 46, frame.y + 206,
                           "LETTERS, NUMBERS, - AND _   UP TO 12 CHARACTERS", MUTED, 1);
        surface::draw_text(frame.x + 46, frame.y + 226, "ENTER OK   ESC CANCEL", MUTED, 1);
        draw_button(frame.x + 46, frame.y + 256, 64, "OK");
        draw_button(frame.x + 122, frame.y + 256, 88, "CANCEL");
        if (error) surface::draw_text(frame.x + 46, frame.y + frame.height - 55, error, CORAL, 1);
        present_frame(frame);

        const std::uint8_t code = read_press();
        if (code == 0x01 || is_close_click(frame, code)) return false;
        std::optional<char> character;
        if (code == input::SC_MOUSE_CLICK) {
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            if (in_rect(cx, cy, frame.x + 46, frame.y + 256, 64, 26)) character = '\n';
            else if (in_rect(cx, cy, frame.x + 122, frame.y + 256, 88, 26)) return false;
        } else {
            character = input::scancode_to_ascii(code);
        }
        if (!character) continue;
        error = nullptr;
        if (*character == input::KEY_COPY || *character == input::KEY_CUT) {
            clipboard::set_text(name, length);
            if (*character == input::KEY_CUT) clear_text(name, capacity);
            continue;
        }
        if (*character == input::KEY_PASTE) {
            const char* source = clipboard::current.kind == clipboard::Kind::Entry
                ? clipboard::base_name(clipboard::current.path) : clipboard_as_text(false);
            std::size_t at = length;
            for (std::size_t i = 0; source[i] != '\0' && at < notes_files::MAX_BASE && at + 1 < capacity; ++i) {
                if (source[i] == '.' && clipboard::current.kind == clipboard::Kind::Entry) break;  // leave off ".TXT"
                if (notes_files::valid_char(source[i])) name[at++] = source[i];
            }
            name[at] = '\0';
            continue;
        }
        if (*character == '\n') {
            if (!notes_files::valid_base_name(name)) {
                error = length == 0 ? "TYPE A NAME FIRST" : "ONLY LETTERS, NUMBERS, - AND _";
                continue;
            }
            char file_name[notes_files::NAME_CAPACITY];
            notes_files::make_file_name(name, file_name, sizeof(file_name));
            const bool is_keep = keep && notes_files::equal_ignore_case(file_name, keep);
            if (!is_keep && notes_files::find_name(existing.names, existing.count, file_name) >= 0) {
                error = "A NOTE WITH THAT NAME EXISTS";
                continue;
            }
            return true;
        } else if (*character == '\b') {
            if (length > 0) name[length - 1] = '\0';
        } else if (length < notes_files::MAX_BASE && length + 1 < capacity &&
                   notes_files::valid_char(*character)) {
            name[length] = *character;
            name[length + 1] = '\0';
        } else if (length >= notes_files::MAX_BASE) {
            error = "NAMES CAN BE 12 CHARACTERS AT MOST";
        }
    }
}

// -- scrollbar shared by the lists (Files, Notes) ---------------------------
// Lists show 8 rows at a time. The scrollbar sits at the right edge of the
// list, from the first row down: an arrow button at each end and a track with
// a thumb between them. See scrollbar.hpp for the arithmetic.
constexpr std::size_t SB_HEIGHT = 232;
constexpr std::size_t LIST_ROWS = 8;

std::size_t list_row_width(const AppFrame& frame, std::size_t total) {
    return frame.width - (total > LIST_ROWS ? 108 : 80);
}

// Draws a scrollbar `h` pixels tall at (x, y) for `total` rows of which
// `visible` show, the first being `first`. Nothing if everything fits.
void draw_scrollbar(std::size_t x, std::size_t y, std::size_t h, std::size_t total,
                    std::size_t visible, std::size_t first) {
    if (total <= visible) return;
    const std::size_t track_y = y + 22;
    const std::size_t track_h = h - 44;
    surface::fill_pixel_rect(x, track_y, 20, track_h, {226, 224, 212});
    const std::size_t thumb_h = scrollbar::thumb_height(track_h, total, visible);
    const std::size_t thumb_y = track_y + scrollbar::thumb_offset(track_h, total, visible, first);
    surface::fill_pixel_rect(x + 2, thumb_y, 16, thumb_h, {83, 160, 150});
    draw_button(x, y, 20, "");
    draw_button(x, y + h - 20, 20, "");
    // Little triangles: the bitmap font has no arrow glyphs.
    for (std::size_t i = 0; i < 4; ++i) {
        surface::fill_pixel_rect(x + 9 - i, y + 6 + i, 2 + 2 * i, 1, INK);
        surface::fill_pixel_rect(x + 9 - i, y + h - 7 - i, 2 + 2 * i, 1, INK);
    }
    fx::add(x, y, 20, 20);
    fx::add(x, y + h - 20, 20, 20);
    fx::add_shape(x, track_y, 20, track_h, fx::Shape::hand);   // clicking the track jumps there
    fx::add_shape(x + 2, thumb_y, 16, thumb_h, fx::Shape::grab); // the thumb can be dragged
}

// A click at (cx, cy): if it hit that scrollbar, scrolls `first` and returns true.
bool scrollbar_click(std::size_t x, std::size_t y, std::size_t h, int cx, int cy,
                     std::size_t total, std::size_t visible, std::size_t& first) {
    if (total <= visible || !in_rect(cx, cy, x, y, 20, h)) return false;
    const std::size_t last = scrollbar::max_first(total, visible);
    if (cy < static_cast<int>(y + 22)) {
        if (first > 0) --first;
    } else if (cy >= static_cast<int>(y + h - 22)) {
        if (first < last) ++first;
    } else if (!pointer::thumb_drag.active &&
               scrollbar::thumb_hit(cy, static_cast<int>(y + 22), h - 44, total, visible, first)) {
        // A press on the thumb grabs it; it moves with the pointer, not under it.
        pointer::begin_thumb_drag(static_cast<int>(x + 10), static_cast<int>(y + 22), h - 44,
            scrollbar::thumb_grab(cy, static_cast<int>(y + 22), h - 44, total, visible, first));
    } else {
        first = scrollbar::first_for_click(h - 44, total, visible,
                                           static_cast<std::size_t>(cy) - (y + 22));
    }
    return true;
}

// One notch of the mouse wheel moves `first` by three rows.
void wheel_scroll(std::uint8_t code, std::size_t total, std::size_t visible, std::size_t& first) {
    if (total <= visible) return;
    const std::size_t last = scrollbar::max_first(total, visible);
    if (code == input::SC_WHEEL_UP) first = first > 3 ? first - 3 : 0;
    else first = first + 3 > last ? last : first + 3;
}

// The time zone list: pick a zone and its offset becomes the clock's offset.
// Returns true when a zone was chosen.
bool pick_timezone() {
    constexpr std::size_t total = timezones::COUNT;
    std::size_t selected = 0;
    const int current = timezones::find(clock_offset_minutes);
    if (current >= 0) selected = static_cast<std::size_t>(current);
    const std::size_t last_first = scrollbar::max_first(total, LIST_ROWS);
    std::size_t first = selected > LIST_ROWS / 2 ? selected - LIST_ROWS / 2 : 0;
    if (first > last_first) first = last_first;
    while (true) {
        AppFrame frame = draw_frame("CLOCK", "CHOOSE A TIME ZONE");
        surface::fill_pixel_rect(frame.x + 28, frame.y + 112, frame.width - 56,
                                 frame.height - 156, {250, 249, 239});
        surface::draw_text(frame.x + 48, frame.y + 132,
                           "ENTER OR CLICK TO CHOOSE   ESC BACK   NO DAYLIGHT SAVING", MUTED, 1);
        draw_scrollbar(frame.x + frame.width - 60, frame.y + 154, SB_HEIGHT, total, LIST_ROWS, first);
        for (std::size_t row = 0; row < LIST_ROWS && first + row < total; ++row) {
            const std::size_t index = first + row;
            const std::size_t row_y = frame.y + 158 + row * 32;
            fx::add(frame.x + 40, row_y - 4, list_row_width(frame, total), 26);
            if (index == selected) {
                surface::fill_pixel_rect(frame.x + 40, row_y - 4, list_row_width(frame, total), 26,
                                         {217, 238, 234});
            }
            char offset[10];
            timezones::format_offset(timezones::ZONES[index].minutes, offset);
            surface::draw_text(frame.x + 54, row_y, offset, index == selected ? INK : MUTED, 1);
            surface::draw_text(frame.x + 54 + 11 * 6, row_y, timezones::ZONES[index].name,
                               index == selected ? INK : MUTED, 1);
        }
        present_frame(frame);

        const std::uint8_t code = read_press();
        if (code == 0) continue;
        if (code == 0x01 || is_close_click(frame, code)) return false;
        if (code == input::SC_WHEEL_UP || code == input::SC_WHEEL_DOWN) {
            wheel_scroll(code, total, LIST_ROWS, first);
            continue;
        }
        if (code == input::SC_MOUSE_CLICK) {
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            if (scrollbar_click(frame.x + frame.width - 60, frame.y + 154, SB_HEIGHT, cx, cy,
                                total, LIST_ROWS, first)) continue;
            for (std::size_t row = 0; row < LIST_ROWS && first + row < total; ++row) {
                if (in_rect(cx, cy, frame.x + 40, frame.y + 158 + row * 32 - 4,
                            list_row_width(frame, total), 26)) {
                    clock_offset_minutes = timezones::ZONES[first + row].minutes;
                    return true;
                }
            }
            continue;
        }
        if (auto arrow = input::decode_arrow_key(code)) {
            if (*arrow == input::ArrowKey::Up && selected > 0) --selected;
            else if (*arrow == input::ArrowKey::Down && selected + 1 < total) ++selected;
            if (selected < first) first = selected;
            if (selected >= first + LIST_ROWS) first = selected + 1 - LIST_ROWS;
            continue;
        }
        auto key = input::scancode_to_ascii(code);
        if (key && *key == '\n') {
            clock_offset_minutes = timezones::ZONES[selected].minutes;
            return true;
        }
    }
}

void draw_list_scrollbar(const AppFrame& frame, std::size_t total, std::size_t first) {
    draw_scrollbar(frame.x + frame.width - 60, frame.y + 154, SB_HEIGHT, total, LIST_ROWS, first);
}

// Keeps the selection inside the rows that are showing.
void keep_selection_visible(std::size_t first, std::size_t& selected) {
    if (selected < first) selected = first;
    if (selected >= first + LIST_ROWS) selected = first + LIST_ROWS - 1;
}

bool list_scrollbar_click(const AppFrame& frame, int cx, int cy, std::size_t total,
                          std::size_t& first, std::size_t& selected) {
    if (!scrollbar_click(frame.x + frame.width - 60, frame.y + 154, SB_HEIGHT, cx, cy,
                         total, LIST_ROWS, first)) return false;
    keep_selection_visible(first, selected);
    return true;
}

// One notch of the mouse wheel over a list: three rows.
void list_wheel(std::uint8_t code, std::size_t total, std::size_t& first, std::size_t& selected) {
    wheel_scroll(code, total, LIST_ROWS, first);
    keep_selection_visible(first, selected);
}

// Edits one note. Returns the status text to show on the list ("" for none).
constexpr std::size_t NOTE_EDIT_COLS = 63;   // characters per row in the note editor

// The row and column where position `upto` (between characters) is drawn.
void edit_position(const char* text, std::size_t length, std::size_t upto,
                   std::size_t& row, std::size_t& col) {
    row = 0;
    col = 0;
    for (std::size_t i = 0; i < upto && i < length; ++i) {
        if (text[i] == '\n') { ++row; col = 0; continue; }
        if (col == NOTE_EDIT_COLS) { ++row; col = 0; }
        ++col;
    }
    if (upto < length && text[upto] != '\n' && col == NOTE_EDIT_COLS) { ++row; col = 0; }
}

// Where a row of the note editor starts and how many characters it holds.
struct EditRow { std::size_t first; std::size_t len; };

EditRow edit_row(const char* text, std::size_t length, std::size_t target_row) {
    std::size_t r = 0, first = 0, col = 0;
    for (std::size_t i = 0; i < length; ++i) {
        if (text[i] == '\n') {
            if (r == target_row) return {first, col};
            ++r; col = 0; first = i + 1;
            continue;
        }
        if (col == NOTE_EDIT_COLS) {
            if (r == target_row) return {first, col};
            ++r; col = 0; first = i;
        }
        ++col;
    }
    return {first, col};
}

// How many characters a row is pushed right by its line's alignment.
std::size_t edit_shift(const char* text, std::size_t length, const EditRow& row) {
    const auto align = note_format::line_align(text, length, note_format::line_start(text, row.first));
    if (row.len >= NOTE_EDIT_COLS) return 0;
    if (align == note_format::Align::Center) return (NOTE_EDIT_COLS - row.len) / 2;
    if (align == note_format::Align::Right) return NOTE_EDIT_COLS - row.len;
    return 0;
}

// The position nearest to a row and a column (in characters from the editor's
// left edge) of the note editor.
std::size_t edit_index_at(const char* text, std::size_t length, std::size_t target_row, std::size_t target_col) {
    const EditRow row = edit_row(text, length, target_row);
    const std::size_t shift = edit_shift(text, length, row);
    std::size_t col = target_col > shift ? target_col - shift : 0;
    std::size_t limit = row.len;
    // A row that wraps ends before the next one starts: stay on this row.
    if (row.first + row.len < length && text[row.first + row.len] != '\n' && limit > 0) --limit;
    if (col > limit) col = limit;
    return row.first + col;
}

// Draws `count` characters with their formatting. Bold is drawn twice a pixel
// apart, italic is the same text sheared to the right, underline is a line.
// Dim text is a formatting mark itself.
void draw_note_run(std::size_t x, std::size_t y, const char* text, std::size_t count, unsigned short style) {
    using namespace note_format;
    char run[NOTE_EDIT_COLS + 1];
    if (count > NOTE_EDIT_COLS) count = NOTE_EDIT_COLS;
    for (std::size_t i = 0; i < count; ++i) run[i] = text[i];
    run[count] = '\0';
    surface::Color color = INK;
    if (style & DIM) color = MUTED;
    else if (style & (HEAD1 | LINK | MARKER)) color = TEAL;
    constexpr std::size_t GLYPH_ROWS = 7;
    std::uint32_t background[GLYPH_ROWS] = {};
    if (style & ITALIC) {
        for (std::size_t r = 0; r < GLYPH_ROWS; ++r) background[r] = surface::read_pixel_raw(x, y + r);
    }
    surface::draw_text(x, y, run, color, 1);
    if (style & BOLD) surface::draw_text(x + 1, y, run, color, 1);
    if (style & ITALIC) {
        const std::size_t width = count * 6 + 1;
        for (std::size_t r = 0; r < GLYPH_ROWS; ++r) {
            const std::size_t lean = (GLYPH_ROWS - 1 - r) / 3;      // top rows lean right, up to 2 pixels
            if (lean == 0) continue;
            for (std::size_t i = width; i-- > 0;)
                surface::draw_pixel_raw(x + i + lean, y + r, surface::read_pixel_raw(x + i, y + r));
            for (std::size_t i = 0; i < lean; ++i) surface::draw_pixel_raw(x + i, y + r, background[r]);
        }
    }
    if (style & UNDERLINE) surface::fill_pixel_rect(x, y + 9, count * 6, 1, color);
}

// Draws one row of the note editor, grouping characters that share a style.
void draw_note_row(std::size_t x, std::size_t y, const char* text, const unsigned short* style,
                   std::size_t count) {
    std::size_t start = 0;
    while (start < count) {
        std::size_t end = start + 1;
        while (end < count && style[end] == style[start]) ++end;
        draw_note_run(x + start * 6, y, text + start, end - start, style[start]);
        start = end;
    }
}

// The formatting buttons above the text: bold, italic, underline, heading,
// subheading, bullet list, numbered list, centre, right.
constexpr std::size_t FORMAT_BUTTONS = 9;
constexpr const char* FORMAT_LABELS[FORMAT_BUTTONS] = {"B", "I", "U", "H1", "H2", "-", "1.", "C", "R"};

std::size_t format_button_x(const AppFrame& frame, std::size_t index) {
    return frame.x + frame.width - 28 - FORMAT_BUTTONS * 34 + 4 + index * 34;
}

const char* notes_edit(const char* file_name, bool is_new) {
    char path[48];
    notes_path(path, sizeof(path), file_name);
    char note[NOTE_SIZE];
    clear_text(note, sizeof(note));
    std::size_t length = 0;
    if (!is_new) {
        const char* saved_note = FS::read_file(path);
        while (saved_note && saved_note[length] != '\0' && length < sizeof(note) - 1) {
            note[length] = saved_note[length];
            ++length;
        }
    }
    char subtitle[64];
    {
        const char* lead = "TYPE A NOTE - SAVE OR ESC WRITES ";
        std::size_t n = 0;
        for (; lead[n]; ++n) subtitle[n] = lead[n];
        for (std::size_t i = 0; file_name[i] && n + 1 < sizeof(subtitle); ++i) subtitle[n++] = file_name[i];
        subtitle[n] = '\0';
    }
    bool saved = false;
    const char* result = "";
    constexpr std::size_t EDIT_COLS = NOTE_EDIT_COLS;   // characters per row
    constexpr std::size_t EDIT_ROWS = 13;   // rows showing at once
    std::size_t view_first = 0;             // first row showing
    std::size_t cursor = length;            // where typing goes (between characters)
    selection::Range sel;                   // the selected text, if any
    bool follow_cursor = true;              // scroll so the cursor is showing
    bool link_copied = false;               // a link was just copied with Ctrl+click
    bool dragging = false;                  // the left button is held after pressing in the text
    unsigned drag_tick = 0;                 // paces scrolling while dragging above or below the text
    while (true) {
        // How many rows the note takes (newlines and wrapping).
        std::size_t total_rows = 1;
        {
            std::size_t col = 0;
            for (std::size_t index = 0; index < length; ++index) {
                if (note[index] == '\n') { ++total_rows; col = 0; continue; }
                if (col == EDIT_COLS) { ++total_rows; col = 0; }
                ++col;
            }
        }
        const std::size_t last_first = scrollbar::max_first(total_rows, EDIT_ROWS);
        if (cursor > length) cursor = length;
        sel.clamp(length);
        std::size_t caret_row = 0, caret_col = 0;
        edit_position(note, length, cursor, caret_row, caret_col);
        if (follow_cursor) {
            if (caret_row < view_first) view_first = caret_row;
            else if (caret_row >= view_first + EDIT_ROWS) view_first = caret_row + 1 - EDIT_ROWS;
        }
        follow_cursor = false;
        if (view_first > last_first) view_first = last_first;

        AppFrame frame = draw_frame("NOTES", subtitle);
        if (!saved && frame.width > 56 && frame.height > 164)
            fx::add_text(frame.x + 28, frame.y + 112, frame.width - 56, frame.height - 164);
        surface::fill_pixel_rect(frame.x + 28, frame.y + 112, frame.width - 56,
                                 frame.height - 164, {250, 249, 239});

        static unsigned short note_style[NOTE_SIZE];
        note_format::analyze(note, length, note_style);
        std::size_t row = 0;
        std::size_t column = 0;
        std::size_t row_first = 0;              // index of the first character in this row
        auto flush_row = [&](bool ends_with_newline) {
            if (row < view_first || row >= view_first + EDIT_ROWS) return;
            const std::size_t row_y = frame.y + 130 + (row - view_first) * 20;
            const std::size_t shift = edit_shift(note, length, EditRow{row_first, column});
            const std::size_t left = frame.x + 46 + shift * 6;
            // Selected characters get a highlight behind them.
            for (std::size_t k = 0; k <= column; ++k) {
                const bool in_sel = k < column ? sel.contains(row_first + k)
                                               : (ends_with_newline && sel.contains(row_first + k));
                if (!in_sel) continue;
                std::size_t end = k;
                while (end + 1 <= column && (end + 1 < column ? sel.contains(row_first + end + 1)
                                                              : (ends_with_newline && sel.contains(row_first + end + 1)))) ++end;
                surface::fill_pixel_rect(left + k * 6, row_y - 3, (end - k + 1) * 6, 17, {170, 214, 210});
                k = end;
            }
            draw_note_row(left, row_y, note + row_first, note_style + row_first, column);
        };
        for (std::size_t index = 0; index < length; ++index) {
            if (note[index] == '\n') { flush_row(true); ++row; column = 0; row_first = index + 1; continue; }
            if (column == EDIT_COLS) { flush_row(false); ++row; column = 0; row_first = index; }
            ++column;
        }
        flush_row(false);
        if (!saved && caret_row >= view_first && caret_row < view_first + EDIT_ROWS && sel.empty()) {
            const std::size_t caret_shift = edit_shift(note, length, edit_row(note, length, caret_row));
            surface::fill_pixel_rect(frame.x + 46 + (caret_shift + caret_col) * 6,
                                     frame.y + 130 + (caret_row - view_first) * 20, 2, 10, TEAL);
        }
        draw_scrollbar(frame.x + frame.width - 56, frame.y + 120, 260, total_rows, EDIT_ROWS, view_first);
        if (saved) surface::draw_text(frame.x + 46, frame.y + frame.height - 55,
                                     result[0] == 'S' ? "SAVED - PRESS A KEY" : result,
                                     result[0] == 'S' ? TEAL : CORAL, 1);
        else {
            draw_button(frame.x + frame.width - 110, frame.y + frame.height - 46, 80, "SAVE");
            for (std::size_t b = 0; b < FORMAT_BUTTONS; ++b)
                draw_button(format_button_x(frame, b), frame.y + 80, 30, FORMAT_LABELS[b]);
            surface::draw_text(frame.x + 46, frame.y + frame.height - 40,
                               link_copied ? "LINK COPIED - CTRL+V TO PASTE IT"
                               : sel.empty() ? "CTRL+B BOLD I ITALIC U UNDERLINE T HEADING L LIST E CENTRE R RIGHT"
                                             : "CTRL+C COPY   CTRL+X CUT   TYPE TO REPLACE", MUTED, 1);
        }
        present_frame(frame);

        // The text under a pointer position, as a character index.
        auto index_at_pointer = [&]() -> std::size_t {
            const int rel_y = pointer::cursor_y - static_cast<int>(frame.y + 130);
            std::size_t target_row = view_first;
            if (rel_y >= 0) target_row = view_first + static_cast<std::size_t>(rel_y) / 20;
            if (target_row > view_first + EDIT_ROWS - 1) target_row = view_first + EDIT_ROWS - 1;
            const int rel_x = pointer::cursor_x - static_cast<int>(frame.x + 46);
            std::size_t target_col = rel_x <= 0 ? 0 : static_cast<std::size_t>(rel_x + 3) / 6;
            if (target_col > EDIT_COLS) target_col = EDIT_COLS;
            return edit_index_at(note, length, target_row, target_col);
        };

        std::uint8_t code = 0;
        while (true) {
            if (dragging && !saved) {
                // The button is held after pressing in the text: dragging selects.
                (void)input::try_read_scancode();
                if (!pointer::left_down) {
                    dragging = false;
                    if (sel.empty()) sel.clear();
                    break;
                }
                const int top = static_cast<int>(frame.y + 130);
                const int bottom = top + static_cast<int>(EDIT_ROWS * 20);
                if (pointer::cursor_y < top && view_first > 0 && ++drag_tick % 30000 == 0) { --view_first; break; }
                if (pointer::cursor_y > bottom && view_first < last_first && ++drag_tick % 30000 == 0) { ++view_first; break; }
                const std::size_t at = index_at_pointer();
                if (at != sel.caret) { sel.extend(at); cursor = at; break; }
                continue;
            }
            code = read_press();
            break;
        }
        if (saved) return result[0] == 'S' ? "NOTE SAVED" : result;
        if (code == 0) continue;
        // Scrolling: mouse wheel, scrollbar clicks and Up/Down arrow keys move
        // the view; typing brings the cursor back into view.
        if (code == input::SC_WHEEL_UP || code == input::SC_WHEEL_DOWN) {
            wheel_scroll(code, total_rows, EDIT_ROWS, view_first);
            continue;
        }
        if (code == input::SC_MOUSE_CLICK &&
            scrollbar_click(frame.x + frame.width - 56, frame.y + 120, 260,
                            input::last_click_x(), input::last_click_y(),
                            total_rows, EDIT_ROWS, view_first)) continue;
        link_copied = false;
        int format_button = -1;
        if (code == input::SC_MOUSE_CLICK) {
            for (std::size_t b = 0; b < FORMAT_BUTTONS; ++b)
                if (in_rect(input::last_click_x(), input::last_click_y(), format_button_x(frame, b),
                            frame.y + 80, 30, 26)) format_button = static_cast<int>(b);
        }
        if (code == input::SC_MOUSE_CLICK &&
            in_rect(input::last_click_x(), input::last_click_y(), frame.x + 40, frame.y + 120,
                    frame.width - 100, EDIT_ROWS * 20 + 6)) {
            // A press in the text puts the cursor there and starts a selection.
            cursor = index_at_pointer();
            std::size_t link_first = 0, link_last = 0;
            if (input::ctrl_held() &&
                note_format::link_at(note, length, cursor, link_first, link_last)) {
                // Ctrl+click on a link copies it; there is no browser to open it in.
                clipboard::set_text(note + link_first, link_last - link_first);
                link_copied = true;
                sel.clear();
                continue;
            }
            sel.start(cursor);
            dragging = true;
            drag_tick = 0;
            continue;
        }
        if (auto arrow = input::decode_arrow_key(code)) {
            if (*arrow == input::ArrowKey::Up && view_first > 0) --view_first;
            else if (*arrow == input::ArrowKey::Down && view_first < last_first) ++view_first;
            else if (*arrow == input::ArrowKey::Left) {
                cursor = !sel.empty() ? sel.lo() : (cursor > 0 ? cursor - 1 : 0);
                sel.clear();
                follow_cursor = true;
            } else if (*arrow == input::ArrowKey::Right) {
                cursor = !sel.empty() ? sel.hi() : (cursor < length ? cursor + 1 : length);
                sel.clear();
                follow_cursor = true;
            }
            continue;
        }
        auto delete_selection = [&]() {
            if (sel.empty()) return;
            length = selection::erase(note, length, sel);
            cursor = sel.caret;
            sel.clear();
        };
        auto insert_char = [&](char c) {
            if (length + 1 >= sizeof(note)) return;
            for (std::size_t i = length; i > cursor; --i) note[i] = note[i - 1];
            note[cursor++] = c;
            note[++length] = '\0';
        };
        auto copy_text = [&]() {
            note[length] = '\0';
            if (!sel.empty()) clipboard::set_text(note + sel.lo(), sel.length());
            else clipboard::set_text(note, length);
        };
        auto paste_text = [&]() {
            delete_selection();
            const char* source = clipboard_as_text(true);
            for (std::size_t i = 0; source[i] != '\0'; ++i)
                if (source[i] == '\n' || source[i] >= 32) insert_char(source[i]);
            follow_cursor = true;
        };
        auto cut_text = [&]() {
            copy_text();
            if (sel.empty()) { length = 0; note[0] = '\0'; cursor = 0; }   // nothing selected: cut everything
            else delete_selection();
            follow_cursor = true;
        };
        // Formatting: the buttons and Ctrl shortcuts do the same thing.
        auto apply_format = [&](int which) {
            using namespace note_format;
            switch (which) {
            case 0: toggle_inline(note, length, sizeof(note), cursor, sel, "**"); break;
            case 1: toggle_inline(note, length, sizeof(note), cursor, sel, "*"); break;
            case 2: toggle_inline(note, length, sizeof(note), cursor, sel, "__"); break;
            case 3: toggle_line(note, length, sizeof(note), cursor, sel, LineKind::Heading1); break;
            case 4: toggle_line(note, length, sizeof(note), cursor, sel, LineKind::Heading2); break;
            case 5: toggle_line(note, length, sizeof(note), cursor, sel, LineKind::Bullet); break;
            case 6: toggle_line(note, length, sizeof(note), cursor, sel, LineKind::Numbered); break;
            case 7: toggle_line(note, length, sizeof(note), cursor, sel, LineKind::Center); break;
            default: toggle_line(note, length, sizeof(note), cursor, sel, LineKind::Right); break;
            }
            follow_cursor = true;
        };
        if (format_button >= 0) { apply_format(format_button); continue; }
        bool menu_save = false;
        if (code == input::SC_MOUSE_RIGHT) {
            // Right-click in the editor: copy, cut, paste, select all, clear or save.
            enum { E_COPY, E_CUT, E_PASTE, E_ALL, E_CLEAR, E_SAVE };
            const char* labels[7];
            int actions[7];
            std::size_t n = 0;
            if (!sel.empty()) {
                labels[n] = "COPY"; actions[n++] = E_COPY;
                labels[n] = "CUT"; actions[n++] = E_CUT;
            } else if (length > 0) {
                labels[n] = "COPY ALL"; actions[n++] = E_COPY;
            }
            labels[n] = clipboard::has_contents() ? "PASTE" : "~PASTE"; actions[n++] = E_PASTE;
            if (length > 0) {
                labels[n] = "SELECT ALL"; actions[n++] = E_ALL;
                labels[n] = "CLEAR"; actions[n++] = E_CLEAR;
            }
            labels[n] = "SAVE"; actions[n++] = E_SAVE;
            const int choice = context_menu(input::last_click_x(), input::last_click_y(), labels, n);
            if (choice < 0) continue;
            switch (actions[choice]) {
            case E_COPY: copy_text(); break;
            case E_CUT: cut_text(); break;
            case E_PASTE: paste_text(); break;
            case E_ALL: sel.select_all(length); cursor = length; break;
            case E_CLEAR: length = 0; note[0] = '\0'; cursor = 0; sel.clear(); break;
            default: menu_save = true; break;
            }
            if (!menu_save) continue;
        }
        const bool save_clicked = code == input::SC_MOUSE_CLICK &&
            in_rect(input::last_click_x(), input::last_click_y(),
                    frame.x + frame.width - 110, frame.y + frame.height - 46, 80, 26);
        if (code == 0x01 || is_close_click(frame, code) || save_clicked || menu_save) {
            note[length] = '\0';
            if (length == 0 && is_new) {
                return "EMPTY NOTE NOT CREATED";       // nothing typed: do not leave an empty file
            }
            bool created = false;
            { const pointer::Busy busy; created = FS::create_file(path, note); }
            if (created) result = "SAVED";
            else result = "COULD NOT SAVE THE NOTE";
            saved = true;
            continue;
        }
        auto character = input::scancode_to_ascii(code);
        if (!character) continue;
        if (*character == input::KEY_COPY) { copy_text(); continue; }
        if (*character == input::KEY_CUT) { cut_text(); continue; }
        if (*character == input::KEY_PASTE) { paste_text(); continue; }
        if (*character == input::KEY_SELECT_ALL) { sel.select_all(length); cursor = length; continue; }
        if (*character == input::KEY_BOLD) { apply_format(0); continue; }
        if (*character == input::KEY_ITALIC) { apply_format(1); continue; }
        if (*character == input::KEY_UNDERLINE) { apply_format(2); continue; }
        if (*character == input::KEY_HEADING) { apply_format(3); continue; }
        if (*character == input::KEY_LIST) { apply_format(5); continue; }
        if (*character == input::KEY_CENTER) { apply_format(7); continue; }
        if (*character == input::KEY_RIGHT_ALIGN) { apply_format(8); continue; }
        follow_cursor = true;
        if (*character == '\b') {
            if (!sel.empty()) delete_selection();
            else if (cursor > 0) {
                for (std::size_t i = cursor; i <= length; ++i) note[i - 1] = note[i];
                --cursor;
                --length;
            }
        } else if (*character == '\n') {
            delete_selection();
            // Enter in a list starts the next item.
            if (!note_format::continue_list(note, length, sizeof(note), cursor, sel)) insert_char('\n');
        } else if (*character >= 32) {
            delete_selection();
            insert_char(*character);
        }
    }
}

// Copies the selected notes (all marked ones, or just the highlighted row).
const char* copy_notes(const NoteList& list, const selection::Marks& marks, std::size_t selected) {
    const std::size_t total = marks.total(list.count);
    if (total > clipboard::MAX_ENTRIES) return "!AT MOST 16 NOTES CAN BE COPIED AT ONCE";
    std::size_t copied = 0;
    for (std::size_t i = 0; i < list.count; ++i) {
        const bool wanted = total > 0 ? marks.get(i) : i == selected;
        if (!wanted) continue;
        char path[48];
        notes_path(path, sizeof(path), list.names[i]);
        if (copied == 0) clipboard::begin_entries();
        if (clipboard::add_entry(path, false)) ++copied;
    }
    if (copied == 0) return "!COULD NOT COPY THAT";
    return copied == 1 ? "COPIED - CTRL+V OR RIGHT-CLICK TO PASTE"
                       : count_message(copied, " NOTES COPIED - CTRL+V TO PASTE");
}

// -- search in a list -----------------------------------------------------------
// Case-insensitive "does `name` contain `query`" (an empty query matches nothing).
bool name_matches(const char* name, const char* query) {
    if (query[0] == '\0') return false;
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    for (std::size_t start = 0; name[start] != '\0'; ++start) {
        std::size_t k = 0;
        while (query[k] != '\0' && name[start + k] != '\0' && lower(name[start + k]) == lower(query[k])) ++k;
        if (query[k] == '\0') return true;
        if (name[start + k] == '\0') return false;
    }
    return false;
}

// Where the search box goes: right of the window's subtitle (a path, or "PICK A NOTE"),
// ending before the toolbar buttons that start at `buttons_x`.
void search_box_rect(std::size_t frame_x, std::size_t buttons_x, std::size_t subtitle_length,
                     std::size_t& box_x, std::size_t& box_w) {
    box_x = frame_x + 48 + subtitle_length * 6 + 14;
    box_w = buttons_x > box_x + 12 ? buttons_x - 12 - box_x : 0;
    if (box_w > 280) box_w = 280;
    if (box_w < 110) { box_w = 110; box_x = buttons_x - 12 - box_w; }
}

// The search box: placeholder or the typed text, a cursor while it has focus,
// and "n matches" on the right.
void draw_search_box(std::size_t x, std::size_t y, std::size_t w, const char* query,
                     bool active, const char* hint, const char* result, bool result_ok) {
    surface::fill_pixel_rect(x, y, w, 26, active ? Color{250, 252, 252} : Color{228, 238, 240});
    surface::fill_pixel_rect(x, y + 24, w, 2, active ? TEAL : Color{170, 190, 196});
    if (query[0] == '\0' && !active) {
        surface::draw_text(x + 10, y + 9, hint, MUTED, 1);
    } else {
        surface::draw_text(x + 10, y + 9, query, INK, 1);
        if (active) surface::fill_pixel_rect(x + 10 + text_length(query) * 6, y + 6, 2, 14, TEAL);
    }
    if (result[0] != '\0') {
        surface::draw_text(x + w - 10 - text_length(result) * 6, y + 9, result,
                           result_ok ? TEAL : CORAL, 1);
    }
}

void draw_notes() {
    notes_migrate_legacy();
    static NoteList list;
    std::size_t selected = 0;
    std::size_t first_visible = 0;
    const char* status = nullptr;
    bool confirming_delete = false;
    selection::Marks marks;            // notes selected by dragging or Ctrl+click
    bool dragging = false;
    bool drag_moved = false;
    bool pending_open = false;
    std::size_t drag_anchor = 0;
    std::optional<char> drag_character;
    bool searching = false;            // the search box has the keyboard
    char query[24] = {};
    int search_step = 0;               // Up/Down while searching: -1 / +1
    while (true) {
        notes_load_list(list);
        if (list.count == 0) selected = 0;
        else if (selected >= list.count) selected = list.count - 1;
        if (selected < first_visible) first_visible = selected;
        if (selected >= first_visible + 8) first_visible = selected - 7;
        const std::size_t marked_total = marks.total(list.count);

        AppFrame frame = draw_frame("NOTES", "PICK A NOTE");
        surface::fill_pixel_rect(frame.x + 28, frame.y + 112, frame.width - 56,
                                 frame.height - 156, {250, 249, 239});
        const std::size_t bar_x = frame.x + frame.width - 28 - 252;
        const std::size_t bar_y = frame.y + 74;
        if (confirming_delete) {
            draw_button(bar_x + 108, bar_y, 64, "YES");
            draw_button(bar_x + 180, bar_y, 56, "NO");
        } else {
            draw_button(bar_x, bar_y, 56, "OPEN");
            draw_button(bar_x + 64, bar_y, 48, "NEW");
            draw_button(bar_x + 120, bar_y, 76, "RENAME");
            draw_button(bar_x + 204, bar_y, 48, "DEL");
            std::size_t box_x = 0, box_w = 0;
            search_box_rect(frame.x, bar_x, text_length("PICK A NOTE"), box_x, box_w);
            char result[20] = {};
            bool result_ok = true;
            if (query[0] != '\0') {
                std::size_t found = 0;
                for (std::size_t i = 0; i < list.count; ++i) if (name_matches(list.names[i], query)) ++found;
                result_ok = found > 0;
                if (found == 0) { const char* none = "NO MATCH"; for (std::size_t i = 0; none[i]; ++i) result[i] = none[i]; }
                else count_message(found, found == 1 ? " MATCH" : " MATCHES", "", result, sizeof(result));
            }
            fx::add(box_x, bar_y, box_w, 26);
            draw_search_box(box_x, bar_y, box_w, query, searching, "SEARCH NOTES  CTRL+F", result, result_ok);
        }
        surface::draw_text(frame.x + 48, frame.y + 132,
                           "ENTER OPEN  N NEW  R RENAME  D DELETE  ESC BACK", MUTED, 1);
        if (marked_total > 1) {
            char label_text[24];
            const char* label = count_message(marked_total, " SELECTED", "", label_text, sizeof(label_text));
            surface::draw_text(frame.x + frame.width - 60 - text_length(label) * 6, frame.y + 132, label, TEAL, 1);
        }
        if (list.count == 0) {
            surface::draw_text(frame.x + 48, frame.y + 160,
                               "NO NOTES YET - PRESS N TO MAKE ONE", MUTED, 1);
        }
        const std::size_t visible = list.count - first_visible < 8 ? list.count - first_visible : 8;
        draw_list_scrollbar(frame, list.count, first_visible);
        for (std::size_t row = 0; row < visible; ++row) {
            const std::size_t index = first_visible + row;
            const std::size_t row_y = frame.y + 158 + row * 32;
            fx::add(frame.x + 40, row_y - 4, list_row_width(frame, list.count), 26);
            const bool highlighted = index == selected || marks.get(index);
            const bool matched = name_matches(list.names[index], query);
            if (highlighted) {
                surface::fill_pixel_rect(frame.x + 40, row_y - 4, list_row_width(frame, list.count), 26, {217, 238, 234});
            } else if (matched) {
                surface::fill_pixel_rect(frame.x + 40, row_y - 4, list_row_width(frame, list.count), 26, {255, 244, 200});
            }
            surface::draw_text(frame.x + 54, row_y, list.names[index],
                               highlighted || matched ? INK : MUTED, 1);
        }
        if (confirming_delete && list.count > 0) {
            char question[96];
            const char* lead = "DELETE ";
            std::size_t n = 0;
            for (; lead[n]; ++n) question[n] = lead[n];
            if (marked_total > 1) {
                char counted[24];
                const char* text = count_message(marked_total, " NOTES", "", counted, sizeof(counted));
                for (std::size_t i = 0; text[i]; ++i) question[n++] = text[i];
            } else
            for (std::size_t i = 0; list.names[selected][i] && n + 1 < sizeof(question) - 22; ++i)
                question[n++] = list.names[selected][i];
            const char* tail = "?  Y YES   N NO";
            for (std::size_t i = 0; tail[i]; ++i) question[n++] = tail[i];
            question[n] = '\0';
            surface::draw_text(frame.x + 48, frame.y + frame.height - 52, question, CORAL, 1);
        } else if (status) {
            const bool is_error = status[0] == '!';
            surface::draw_text(frame.x + 48, frame.y + frame.height - 52,
                               is_error ? status + 1 : status, is_error ? CORAL : TEAL, 1);
        }
        present_frame(frame);

        std::uint8_t code = 0;
        while (true) {
            if (dragging) {
                // The button is held after pressing on a note: dragging over rows selects them.
                (void)input::try_read_scancode();
                if (!pointer::left_down) {
                    dragging = false;
                    if (pending_open && !drag_moved) drag_character = '\n';
                    pending_open = false;
                    break;
                }
                const std::size_t over = first_visible +
                    selection::row_at(pointer::cursor_y, static_cast<int>(frame.y + 154), 32, visible);
                if (over != selected) {
                    drag_moved = true;
                    pending_open = false;
                    selected = over;
                    marks.set_range(drag_anchor, over);
                    break;
                }
                continue;
            }
            code = read_press();
            break;
        }
        if (is_close_click(frame, code)) return;
        if (code == 0x01) {
            if (confirming_delete) { confirming_delete = false; status = nullptr; continue; }
            if (searching || query[0] != '\0') { searching = false; query[0] = '\0'; continue; }
            return;
        }
        std::optional<char> character = drag_character;
        drag_character = std::nullopt;
        if (code == input::SC_MOUSE_CLICK) {
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            if (confirming_delete) {
                if (in_rect(cx, cy, bar_x + 108, bar_y, 64, 26)) character = 'y';
                else if (in_rect(cx, cy, bar_x + 180, bar_y, 56, 26)) character = 'n';
            } else if ([&] { std::size_t bx = 0, bw = 0;
                             search_box_rect(frame.x, bar_x, text_length("PICK A NOTE"), bx, bw);
                             return in_rect(cx, cy, bx, bar_y, bw, 26); }()) {
                searching = true;
            } else if (in_rect(cx, cy, bar_x, bar_y, 56, 26)) {
                character = '\n';
            } else if (in_rect(cx, cy, bar_x + 64, bar_y, 48, 26)) {
                character = 'n';
            } else if (in_rect(cx, cy, bar_x + 120, bar_y, 76, 26)) {
                character = 'r';
            } else if (in_rect(cx, cy, bar_x + 204, bar_y, 48, 26)) {
                character = 'd';
            } else if (!list_scrollbar_click(frame, cx, cy, list.count, first_visible, selected)) {
                searching = false;               // a click elsewhere leaves the search box
                // A click on a row selects it; clicking the selected row opens it.
                for (std::size_t row = 0; row < visible; ++row) {
                    if (in_rect(cx, cy, frame.x + 40, frame.y + 158 + row * 32 - 4, list_row_width(frame, list.count), 26)) {
                        const std::size_t clicked = first_visible + row;
                        if (input::ctrl_held()) {
                            if (marks.total(list.count) == 0) marks.set(selected, true);
                            marks.toggle(clicked);
                            selected = clicked;
                        } else {
                            pending_open = clicked == selected && marks.total(list.count) <= 1;
                            marks.set_range(clicked, clicked);
                            selected = clicked;
                            drag_anchor = clicked;
                            drag_moved = false;
                            dragging = true;
                        }
                        break;
                    }
                }
            }
        } else if (code == input::SC_MOUSE_RIGHT) {
            // Right-click on a note: Open / Copy / Rename / Delete. On the empty
            // part of the list: New note / Refresh. Paste shows when a note or
            // some text has been copied.
            if (!confirming_delete) {
                const int cx = input::last_click_x();
                const int cy = input::last_click_y();
                int hit = -1;
                for (std::size_t row = 0; row < visible; ++row) {
                    if (in_rect(cx, cy, frame.x + 40, frame.y + 158 + row * 32 - 4,
                                list_row_width(frame, list.count), 26)) { hit = static_cast<int>(row); break; }
                }
                const bool in_panel = in_rect(cx, cy, frame.x + 28, frame.y + 112,
                                              frame.width - 56, frame.height - 156);
                if (hit >= 0 || in_panel) {
                    enum { M_OPEN, M_COPY, M_RENAME, M_DELETE, M_NEW, M_REFRESH, M_PASTE };
                    const char* labels[6];
                    int actions[6];
                    std::size_t n = 0;
                    if (hit >= 0 && (selected = first_visible + static_cast<std::size_t>(hit), !marks.get(selected))) {
                        marks.set_range(selected, selected);
                    }
                    if (hit >= 0 && marks.total(list.count) > 1) {
                        labels[n] = "COPY";   actions[n++] = M_COPY;
                        labels[n] = "DELETE"; actions[n++] = M_DELETE;
                    } else if (hit >= 0) {
                        labels[n] = "OPEN";   actions[n++] = M_OPEN;
                        labels[n] = "COPY";   actions[n++] = M_COPY;
                        labels[n] = "RENAME"; actions[n++] = M_RENAME;
                        labels[n] = "DELETE"; actions[n++] = M_DELETE;
                    } else {
                        labels[n] = "NEW NOTE"; actions[n++] = M_NEW;
                        labels[n] = "REFRESH";  actions[n++] = M_REFRESH;
                    }
                    labels[n] = notes_can_paste() ? "PASTE" : "~PASTE"; actions[n++] = M_PASTE;
                    const int choice = context_menu(cx, cy, labels, n);
                    if (choice >= 0) {
                        switch (actions[choice]) {
                        case M_OPEN: character = '\n'; break;
                        case M_RENAME: character = 'r'; break;
                        case M_DELETE: character = 'd'; break;
                        case M_NEW: character = 'n'; break;
                        case M_REFRESH: status = "REFRESHED"; break;
                        case M_COPY:
                            status = copy_notes(list, marks, selected);
                            break;
                        default:
                            if (list.count >= NOTES_MAX) status = "!TOO MANY NOTES (32 AT MOST)";
                            else status = paste_into(NOTES_DIR);
                            break;
                        }
                    }
                }
            }
        } else if (code == input::SC_WHEEL_UP || code == input::SC_WHEEL_DOWN) {
            if (!confirming_delete) list_wheel(code, list.count, first_visible, selected);
        } else if (auto arrow = input::decode_arrow_key(code)) {
            // Up/Down move the selection like W/S, Right opens like Enter.
            if (searching && !confirming_delete) {   // while searching they step through the matches
                search_step = *arrow == input::ArrowKey::Up ? -1 : *arrow == input::ArrowKey::Down ? 1 : 0;
            } else if (*arrow == input::ArrowKey::Up) character = 'w';
            else if (*arrow == input::ArrowKey::Down) character = 's';
            else if (*arrow == input::ArrowKey::Right) character = '\n';
        } else {
            character = input::scancode_to_ascii(code);
        }
        if (search_step != 0) {
            const int step = search_step;
            search_step = 0;
            for (std::size_t n = 1; n <= list.count && query[0] != '\0'; ++n) {
                const std::size_t i = step > 0 ? (selected + n) % list.count
                                               : (selected + list.count * 2 - n) % list.count;
                if (name_matches(list.names[i], query)) { selected = i; marks.clear(); break; }
            }
            continue;
        }
        if (!character) continue;
        const char key = *character;
        if (!confirming_delete && key == input::KEY_FIND) { searching = true; continue; }
        if (!confirming_delete && !searching && key == '/') { searching = true; continue; }
        if (!confirming_delete && searching) {
            const std::size_t length = text_length(query);
            if (key == '\n') {
                searching = false;                // Enter opens the match that is selected
                query[0] = '\0';
            } else {
                if (key == '\b') {
                    if (length > 0) query[length - 1] = '\0';
                    else searching = false;
                } else if (key >= 32 && key < 127 && length + 1 < sizeof(query)) {
                    query[length] = key;
                    query[length + 1] = '\0';
                }
                for (std::size_t i = 0; i < list.count && query[0] != '\0'; ++i)
                    if (name_matches(list.names[i], query)) { selected = i; marks.clear(); break; }
                continue;
            }
        }
        if (key == input::KEY_SELECT_ALL) {
            if (!confirming_delete) marks.select_all(list.count);
            continue;
        }
        if (key == input::KEY_COPY || key == input::KEY_PASTE) {
            // Ctrl+C copies the selected note; Ctrl+V pastes a note or some text.
            if (confirming_delete) continue;
            if (key == input::KEY_COPY) {
                if (list.count == 0) { status = "!NO NOTE SELECTED"; continue; }
                status = copy_notes(list, marks, selected);
            } else if (list.count >= NOTES_MAX) {
                status = "!TOO MANY NOTES (32 AT MOST)";
            } else if (!clipboard::has_contents()) {
                status = "!NOTHING TO PASTE";
            } else if (!notes_can_paste()) {
                status = "!ONLY NOTES (.TXT) AND TEXT CAN GO HERE";
            } else {
                status = paste_into(NOTES_DIR);
            }
            continue;
        }
        if (confirming_delete) {
            if ((key == 'y' || key == 'Y') && list.count > 0 && marked_total > 1) {
                const pointer::Busy busy;
                std::size_t deleted = 0;
                for (std::size_t i = list.count; i-- > 0;) {
                    if (!marks.get(i)) continue;
                    char path[48];
                    notes_path(path, sizeof(path), list.names[i]);
                    if (FS::remove_file(path)) ++deleted;
                }
                marks.clear();
                selected = 0;
                status = deleted > 0 ? count_message(deleted, " NOTES DELETED") : "!COULD NOT DELETE THE NOTES";
            } else if ((key == 'y' || key == 'Y') && list.count > 0) {
                const pointer::Busy busy;
                char path[48];
                notes_path(path, sizeof(path), list.names[selected]);
                status = FS::remove_file(path) ? "NOTE DELETED" : "COULD NOT DELETE THE NOTE";
                if (selected > 0) --selected;
                marks.clear();
            } else {
                status = nullptr;
            }
            confirming_delete = false;
            continue;
        }
        status = nullptr;
        if (key == 'j' || key == 's' || key == 'k' || key == 'w') marks.clear();
        if ((key == 'j' || key == 's') && selected + 1 < list.count) {
            ++selected;
        } else if ((key == 'k' || key == 'w') && selected > 0) {
            --selected;
        } else if (key == '\n' && list.count > 0) {
            status = notes_edit(list.names[selected], false);
            if (status[0] == '\0') status = nullptr;
        } else if (key == 'n' || key == 'N') {
            if (list.count >= NOTES_MAX) { status = "TOO MANY NOTES (32 AT MOST)"; continue; }
            char name[notes_files::NAME_CAPACITY];
            clear_text(name, sizeof(name));
            if (notes_prompt_name("NEW NOTE", name, sizeof(name), list, nullptr)) {
                char file_name[notes_files::NAME_CAPACITY];
                notes_files::make_file_name(name, file_name, sizeof(file_name));
                status = notes_edit(file_name, true);
                notes_load_list(list);
                const int at = notes_files::find_name(list.names, list.count, file_name);
                if (at >= 0) selected = static_cast<std::size_t>(at);
            }
        } else if ((key == 'r' || key == 'R') && list.count > 0) {
            char old_name[notes_files::NAME_CAPACITY];
            for (std::size_t k = 0; k < sizeof(old_name); ++k) old_name[k] = list.names[selected][k];
            char name[notes_files::NAME_CAPACITY];
            notes_files::base_name(old_name, name, sizeof(name));
            if (!notes_files::valid_base_name(name)) clear_text(name, sizeof(name));
            if (notes_prompt_name("RENAME NOTE", name, sizeof(name), list, old_name)) {
                char new_name[notes_files::NAME_CAPACITY];
                notes_files::make_file_name(name, new_name, sizeof(new_name));
                if (notes_files::equal_ignore_case(new_name, old_name)) {
                    status = "NAME UNCHANGED";                       // same name (or only the case differs)
                } else {
                    char old_path[48];
                    char new_path[48];
                    notes_path(old_path, sizeof(old_path), old_name);
                    notes_path(new_path, sizeof(new_path), new_name);
                    // Write the copy first and delete the original only once the copy exists,
                    // so a failure can never lose the note.
                    const pointer::Busy busy;
                    char content[NOTE_SIZE];
                    clear_text(content, sizeof(content));
                    const char* source = FS::read_file(old_path);
                    if (source) {                    // copy first: the file system may reuse its buffer
                        for (std::size_t k = 0; source[k] && k + 1 < sizeof(content); ++k) content[k] = source[k];
                    }
                    if (source != nullptr && FS::create_file(new_path, content)) {
                        FS::remove_file(old_path);
                        status = "NOTE RENAMED";
                        notes_load_list(list);
                        const int at = notes_files::find_name(list.names, list.count, new_name);
                        if (at >= 0) selected = static_cast<std::size_t>(at);
                    } else {
                        status = "COULD NOT RENAME THE NOTE";
                    }
                }
            }
        } else if ((key == 'd' || key == 'D') && list.count > 0) {
            confirming_delete = true;
        }
    }
}

struct Point { int x; int y; };

void draw_snake() {
    constexpr int columns = 24;
    constexpr int rows = 14;
    constexpr int max_length = columns * rows;
    Point snake[max_length];
    int length = 3;
    Point food{16, 7};
    int direction_x = 1;
    int direction_y = 0;
    unsigned score = 0;
    unsigned step = 0;
    bool game_over = false;
    snake[0] = {columns / 2, rows / 2};
    snake[1] = {columns / 2 - 1, rows / 2};
    snake[2] = {columns / 2 - 2, rows / 2};

    AppFrame frame = draw_frame("SNAKE", "W A S D OR THE BUTTONS - R RESTART");
    constexpr std::size_t cell = 18;
    constexpr std::size_t board_width = columns * cell;
    constexpr std::size_t board_height = rows * cell;
    // Where things go in the window; worked out again if the window moves.
    std::size_t board_x = 0, board_y = 0, score_x = 0, score_y = 0, pad_y = 0, pad_x = 0;
    auto layout = [&]() {
        board_x = frame.x + (frame.width - board_width) / 2;
        board_y = frame.y + 112;
        score_x = frame.x + 34;
        score_y = frame.y + 390;
        // On-screen controls: LEFT UP DOWN RIGHT and RESTART along the bottom edge.
        pad_y = frame.y + frame.height - 56;
        pad_x = frame.x + frame.width - 28 - (4 * 64 + 4 * 6 + 84);
    };
    layout();
    struct PadButton { const char* label; char key; std::size_t width; };
    const PadButton pad[5] = {{"LEFT", 'a', 64}, {"UP", 'w', 64}, {"DOWN", 's', 64},
                              {"RIGHT", 'd', 64}, {"RESTART", 'r', 84}};
    auto draw_pad = [&]() {
        std::size_t bx = pad_x;
        for (const PadButton& b : pad) {
            draw_button(bx, pad_y, b.width, b.label);
            bx += b.width + 6;
        }
    };
    // Key press or click -> the W/A/S/D/R character the game logic understands.
    auto snake_char = [&](std::uint8_t c) -> std::optional<char> {
        if (c != input::SC_MOUSE_CLICK) return input::scancode_to_ascii(c);
        std::size_t bx = pad_x;
        for (const PadButton& b : pad) {
            if (in_rect(input::last_click_x(), input::last_click_y(), bx, pad_y, b.width, 26))
                return b.key;
            bx += b.width + 6;
        }
        return std::nullopt;
    };

    auto draw_board = [&]() {
        surface::fill_pixel_rect(board_x - 5, board_y - 5, board_width + 10,
                                 board_height + 10, {29, 51, 62});
        surface::fill_pixel_rect(board_x, board_y, board_width, board_height, {17, 34, 43});
        for (int index = 0; index < length; ++index) {
            surface::fill_pixel_rect(board_x + snake[index].x * cell + 2,
                                     board_y + snake[index].y * cell + 2,
                                     cell - 3, cell - 3,
                                     index == 0 ? TEAL : Color{82, 167, 156});
        }
        surface::fill_pixel_rect(board_x + food.x * cell + 4, board_y + food.y * cell + 4,
                                 cell - 7, cell - 7, CORAL);
    };

    auto draw_score = [&]() {
        surface::fill_pixel_rect(score_x, score_y - 4, 160, 22, PANEL);
        char score_label[24] = "SCORE ";
        draw_integer(static_cast<int>(score), score_label + 6, sizeof(score_label) - 6);
        surface::draw_text(score_x, score_y, score_label, INK, 1);
    };

    draw_board();
    draw_score();
    draw_pad();
    pointer::present();
    while (true) {

        auto code = wait_for_input(700000);
        if (code && (*code == 0x01 || is_close_click(frame, *code))) return;
        if (code && *code == input::SC_REDRAW) {         // the window moved or changed size
            frame = draw_frame("SNAKE", "W A S D OR THE BUTTONS - R RESTART");
            layout();
            draw_board();
            draw_score();
            draw_pad();
            pointer::present();
            continue;
        }

        if (game_over) {
            if (code) {
                auto character = snake_char(*code);
                if (character && (*character == 'r' || *character == 'R')) {
                    length = 3;
                    snake[0] = {columns / 2, rows / 2};
                    snake[1] = {columns / 2 - 1, rows / 2};
                    snake[2] = {columns / 2 - 2, rows / 2};
                    food = {16, 7};
                    direction_x = 1;
                    direction_y = 0;
                    score = 0;
                    game_over = false;
                    draw_board();
                    draw_score();
                    pointer::present();
                }
            }
            continue;
        }

        if (code) {
            auto character = snake_char(*code);
            if (character) {
                if (*character == 'r' || *character == 'R') {
                    // restart a running game too (button or key)
                    length = 3;
                    snake[0] = {columns / 2, rows / 2};
                    snake[1] = {columns / 2 - 1, rows / 2};
                    snake[2] = {columns / 2 - 2, rows / 2};
                    food = {16, 7};
                    direction_x = 1;
                    direction_y = 0;
                    score = 0;
                    draw_board();
                    draw_score();
                    pointer::present();
                    continue;
                }
                if ((*character == 'w' || *character == 'W') && direction_y != 1) {
                    direction_x = 0; direction_y = -1;
                } else if ((*character == 's' || *character == 'S') && direction_y != -1) {
                    direction_x = 0; direction_y = 1;
                } else if ((*character == 'a' || *character == 'A') && direction_x != 1) {
                    direction_x = -1; direction_y = 0;
                } else if ((*character == 'd' || *character == 'D') && direction_x != -1) {
                    direction_x = 1; direction_y = 0;
                }
            }
        }

        Point head{(snake[0].x + direction_x + columns) % columns,
                   (snake[0].y + direction_y + rows) % rows};
        for (int index = 0; index < length; ++index) {
            if (snake[index].x == head.x && snake[index].y == head.y) {
                game_over = true;
                break;
            }
        }
        if (game_over) {
            surface::fill_pixel_rect(board_x + 74, board_y + 96, board_width - 148, 64, DARK);
            surface::draw_text(board_x + 111, board_y + 122, "GAME OVER - R TO RESTART",
                               {238, 245, 248}, 1);
            pointer::present();
            continue;
        }

        const bool ate = head.x == food.x && head.y == food.y;
        const Point old_tail = snake[length - 1];
        if (!ate) {
            surface::fill_pixel_rect(board_x + old_tail.x * cell + 2,
                                     board_y + old_tail.y * cell + 2,
                                     cell - 3, cell - 3, {17, 34, 43});
        }
        if (ate && length < max_length) {
            ++length;
            ++score;
        }
        surface::fill_pixel_rect(board_x + snake[0].x * cell + 2,
                                 board_y + snake[0].y * cell + 2,
                                 cell - 3, cell - 3, {82, 167, 156});
        for (int index = length - 1; index > 0; --index) snake[index] = snake[index - 1];
        snake[0] = head;
        surface::fill_pixel_rect(board_x + head.x * cell + 2,
                                 board_y + head.y * cell + 2,
                                 cell - 3, cell - 3, TEAL);
        // The board is fully repainted before this point (draw_board() or the
        // incremental erase/shift above), so one flip publishes the move.
        pointer::present();
        if (ate) {
            surface::fill_pixel_rect(board_x + food.x * cell + 4,
                                     board_y + food.y * cell + 4,
                                     cell - 7, cell - 7, {17, 34, 43});
        }
        if (ate) {
            ++step;
            food = {(head.x + 7 + static_cast<int>(step)) % columns,
                    (head.y + 5 + static_cast<int>(step * 3)) % rows};
            surface::fill_pixel_rect(board_x + food.x * cell + 4,
                                     board_y + food.y * cell + 4,
                                     cell - 7, cell - 7, CORAL);
        }
        if (ate) {
            draw_score();
            pointer::present();
        }
    }
}

// -- file operations for the Files app: new, copy, paste, rename -------------
constexpr std::size_t COPY_BUFFER = 4096;      // largest file that can be copied
std::uint8_t copy_buffer[COPY_BUFFER];

// True if `dir` holds an entry called `name` (a file or a folder).
bool entry_exists(const char* dir, const char* name) {
    const std::size_t count = FS::directory_entry_count(dir);
    for (std::size_t i = 0; i < count; ++i) {
        FS::DirectoryEntry entry{};
        if (!FS::directory_entry(dir, i, entry)) continue;
        std::size_t k = 0;
        while (entry.name[k] != '\0' && entry.name[k] == name[k]) ++k;
        if (entry.name[k] == '\0' && name[k] == '\0') return true;
    }
    return false;
}

// Copies one file's contents. With a disk the bytes are copied exactly; without
// one the files are text kept in memory.
bool copy_file_contents(const char* source, const char* target) {
    if (FS::is_mounted()) {
        std::size_t size = 0;
        if (!FS::read_file(source, copy_buffer, COPY_BUFFER, size)) return false;
        return FS::write_file(target, copy_buffer, size);
    }
    // The in-memory read returns nothing for an empty file; that is not an error.
    const char* content = FS::read_file(source);
    return FS::create_file(target, content != nullptr ? content : "");
}

// True if the file or folder at `path` exists.
bool path_exists(const char* path) {
    char parent[48];
    std::size_t n = 0;
    for (; path[n] != '\0' && n + 1 < sizeof(parent); ++n) parent[n] = path[n];
    parent[n] = '\0';
    move_to_parent(parent);
    return entry_exists(parent, clipboard::base_name(path));
}

// Copies a file or a whole folder (with everything inside it).
bool copy_tree(const char* source, const char* target, int depth) {
    const pointer::Busy busy;
    if (!FS::is_directory(source)) return copy_file_contents(source, target);
    if (depth > 5 || !FS::create_directory(target)) return false;
    bool all_ok = true;
    const std::size_t count = FS::directory_entry_count(source);
    for (std::size_t i = 0; i < count; ++i) {
        FS::DirectoryEntry entry{};
        char from[48];
        char to[48];
        if (!FS::directory_entry(source, i, entry) ||
            !append_path(from, sizeof(from), source, entry.name) ||
            !append_path(to, sizeof(to), target, entry.name) ||
            !copy_tree(from, to, depth + 1)) all_ok = false;
    }
    return all_ok;
}

// Deletes a file, or a folder with everything inside it.
bool remove_tree(const char* path, int depth) {
    const pointer::Busy busy;
    if (!FS::is_directory(path)) return FS::remove_file(path);
    if (depth > 5) return false;
    for (std::size_t guard = 0; guard < 256; ++guard) {
        if (FS::directory_entry_count(path) == 0) break;
        FS::DirectoryEntry entry{};
        char child[48];
        if (!FS::directory_entry(path, 0, entry) ||
            !append_path(child, sizeof(child), path, entry.name) ||
            !remove_tree(child, depth + 1)) return false;
    }
    return FS::remove_directory(path);
}

// "3" + " ITEMS PASTED" -> "3 ITEMS PASTED"; the text lives until the next call.
const char* count_message(std::size_t n, const char* what, const char* tail,
                          char* buffer, std::size_t capacity) {
    static char shared[64];                 // used unless the caller brings its own buffer
    if (buffer == nullptr) { buffer = shared; capacity = sizeof(shared); }
    char digits[8];
    std::size_t d = 0;
    do { digits[d++] = static_cast<char>('0' + n % 10); n /= 10; } while (n > 0 && d < sizeof(digits));
    std::size_t o = 0;
    while (d > 0) buffer[o++] = digits[--d];
    for (std::size_t i = 0; what[i] != '\0' && o + 1 < capacity; ++i) buffer[o++] = what[i];
    for (std::size_t i = 0; tail[i] != '\0' && o + 1 < capacity; ++i) buffer[o++] = tail[i];
    buffer[o] = '\0';
    return buffer;
}

// Pastes one copied file or folder (`src`) into `dir`.
const char* paste_entry(const char* dir, const char* src, bool src_is_dir) {
    using namespace clipboard;
    char target[48];
    char name[48];
    const char* source_name = base_name(src);
    if (src_is_dir && is_inside(dir, src)) return "!CANNOT PASTE A FOLDER INTO ITSELF";
    unsigned n = 0;
    do {
        ++n;
        if (n == 1) {
            std::size_t i = 0;
            for (; source_name[i] != '\0' && i + 1 < sizeof(name); ++i) name[i] = source_name[i];
            name[i] = '\0';
        } else if (!copy_name(source_name, n - 1, name, sizeof(name))) {
            return "!NAME TOO LONG";
        }
    } while (entry_exists(dir, name) && n < 99);
    if (entry_exists(dir, name)) return "!TOO MANY COPIES";
    if (!append_path(target, sizeof(target), dir, name)) return "!PATH TOO LONG";
    if (!path_exists(src)) return "!THE COPIED ITEM IS GONE";
    if (!FS::is_directory(src) && FS::is_mounted()) {
        std::size_t size = 0;
        if (FS::file_size(src, size) && size > COPY_BUFFER)
            return "!FILE TOO BIG TO COPY (4096 BYTES AT MOST)";
    }
    if (!copy_tree(src, target, 0)) {
        remove_tree(target, 0);                       // do not leave half a copy
        return "!COULD NOT COPY (TOO BIG OR NO SPACE)";
    }
    return n == 1 ? "PASTED" : "PASTED AS A COPY";
}

// Pastes what is on the clipboard into `dir`; returns a status message (a
// leading '!' marks an error).
const char* paste_into(const char* dir) {
    using namespace clipboard;
    if (!has_contents()) return "!NOTHING TO PASTE";
    if (is_system_path(dir)) return "!SYSTEM FOLDER PROTECTED";
    char target[48];
    char name[48];
    if (current.kind == Kind::Text) {
        // Text becomes a new document.
        const char base[] = "PASTED.TXT";
        for (unsigned n = 1; n < 100; ++n) {
            if (n == 1) {
                for (std::size_t i = 0; i <= sizeof(base) - 1; ++i) name[i] = base[i];
            } else if (!copy_name(base, n - 1, name, sizeof(name))) {
                return "!NAME TOO LONG";
            }
            if (!entry_exists(dir, name)) break;
        }
        if (!append_path(target, sizeof(target), dir, name)) return "!PATH TOO LONG";
        const pointer::Busy busy;
        return FS::create_file(target, current.text) ? "PASTED AS A NEW DOCUMENT" : "!COULD NOT PASTE";
    }
    if (current.entry_count <= 1) return paste_entry(dir, current.path, current.is_directory);
    // Several items: paste each, and report how many went in.
    std::size_t done = 0;
    const char* first_error = nullptr;
    for (std::size_t i = 0; i < current.entry_count; ++i) {
        const char* message = paste_entry(dir, current.paths[i], current.directories[i]);
        if (message[0] == '!') { if (first_error == nullptr) first_error = message; }
        else ++done;
    }
    if (done == 0) return first_error != nullptr ? first_error : "!COULD NOT PASTE";
    return count_message(done, done == 1 ? " ITEM PASTED" : " ITEMS PASTED",
                         first_error != nullptr ? " (SOME FAILED)" : "");
}

// True if the file system will let `path` and everything inside it be removed.
// A move copies first and removes after, so this is asked before anything is
// copied: a protected item would otherwise be left duplicated.
bool tree_removable(const char* path, int depth) {
    if (FS::Bastion::root_immutable() || FS::Bastion::path_sealed(path)) return false;
    if (!FS::is_directory(path)) return true;
    if (depth > 5) return false;
    const std::size_t count = FS::directory_entry_count(path);
    for (std::size_t i = 0; i < count; ++i) {
        FS::DirectoryEntry entry{};
        char child[48];
        if (!FS::directory_entry(path, i, entry) || !append_path(child, sizeof(child), path, entry.name) ||
            !tree_removable(child, depth + 1)) return false;
    }
    return true;
}

// Moves one file or folder (`src`) into the folder `dir`: copies it there, then
// removes the original. Nothing is replaced: an item with the same name stops it.
const char* move_entry(const char* dir, const char* src, bool src_is_dir) {
    using namespace clipboard;
    const drag_drop::Verdict verdict = drag_drop::check_move(src, src_is_dir, dir);
    if (verdict != drag_drop::Verdict::Ok) return drag_drop::refusal(verdict);
    if (!path_exists(src)) return "!THE ITEM IS GONE";
    if (entry_exists(dir, base_name(src))) return "!SOMETHING WITH THAT NAME IS ALREADY THERE";
    if (!tree_removable(src, 0)) return "!PROTECTED: THE FILE SYSTEM WILL NOT LET IT BE MOVED";
    char target[48];
    if (!append_path(target, sizeof(target), dir, base_name(src))) return "!PATH TOO LONG";
    if (!FS::is_directory(src) && FS::is_mounted()) {
        std::size_t size = 0;
        if (FS::file_size(src, size) && size > COPY_BUFFER)
            return "!FILE TOO BIG TO MOVE (4096 BYTES AT MOST)";
    }
    if (!copy_tree(src, target, 0)) {
        remove_tree(target, 0);                       // do not leave half a copy
        return "!COULD NOT MOVE (TOO BIG OR NO SPACE)";
    }
    if (!remove_tree(src, 0)) return "!COPIED, BUT THE ORIGINAL COULD NOT BE REMOVED";
    return "MOVED";
}

// Moves the marked entries of folder `src_dir` into `dest`. The paths are noted
// first, because every move changes the numbering of the rows.
const char* move_marked(const char* src_dir, const selection::Marks& marks, std::size_t count,
                        const char* dest) {
    constexpr std::size_t LIMIT = clipboard::MAX_ENTRIES;
    char paths[LIMIT][48];
    bool is_dir[LIMIT];
    std::size_t total = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (!marks.get(i)) continue;
        if (total == LIMIT) return "!AT MOST 16 ITEMS CAN BE MOVED AT ONCE";
        FS::DirectoryEntry entry{};
        if (!FS::directory_entry(src_dir, i, entry) ||
            !append_path(paths[total], sizeof(paths[total]), src_dir, entry.name)) continue;
        is_dir[total++] = entry.is_directory;
    }
    if (total == 0) return "!NOTHING SELECTED";
    const pointer::Busy busy;
    if (total == 1) return move_entry(dest, paths[0], is_dir[0]);
    std::size_t moved = 0;
    const char* first_error = nullptr;
    for (std::size_t i = 0; i < total; ++i) {
        const char* message = move_entry(dest, paths[i], is_dir[i]);
        if (message[0] == '!') { if (first_error == nullptr) first_error = message; }
        else ++moved;
    }
    if (moved == 0) return first_error != nullptr ? first_error : "!COULD NOT MOVE";
    return count_message(moved, moved == 1 ? " ITEM MOVED" : " ITEMS MOVED",
                         first_error != nullptr ? " (SOME FAILED)" : "");
}

// Asks for a name for a new or renamed file or folder. `suffix` (e.g. ".TXT")
// is added after what is typed. `keep` is a name that may be reused (rename).
bool files_prompt_name(const char* title, const char* suffix, char* name,
                       std::size_t capacity, const char* dir, const char* keep) {
    const char* error = nullptr;
    const std::size_t suffix_length = text_length(suffix);
    while (true) {
        AppFrame frame = draw_frame("FILES", title);
        surface::fill_pixel_rect(frame.x + 28, frame.y + 112, frame.width - 56,
                                 frame.height - 164, {250, 249, 239});
        surface::draw_text(frame.x + 46, frame.y + 132, "NAME", MUTED, 1);
        const std::size_t length = text_length(name);
        surface::fill_pixel_rect(frame.x + 46, frame.y + 152, 330, 30, {218, 231, 233});
        surface::draw_text(frame.x + 56, frame.y + 160, name, INK, 2);
        surface::fill_pixel_rect(frame.x + 56 + length * 12, frame.y + 160, 2, 16, TEAL);
        if (suffix_length) surface::draw_text(frame.x + 56 + length * 12 + 10, frame.y + 160, suffix, MUTED, 2);
        surface::draw_text(frame.x + 46, frame.y + 206,
                           "LETTERS, NUMBERS, - _ AND . ARE ALLOWED", MUTED, 1);
        surface::draw_text(frame.x + 46, frame.y + 226, "ENTER OK   ESC CANCEL", MUTED, 1);
        draw_button(frame.x + 46, frame.y + 256, 64, "OK");
        draw_button(frame.x + 122, frame.y + 256, 88, "CANCEL");
        if (error) surface::draw_text(frame.x + 46, frame.y + frame.height - 55, error, CORAL, 1);
        present_frame(frame);

        const std::uint8_t code = read_press();
        if (code == 0x01 || is_close_click(frame, code)) return false;
        std::optional<char> character;
        if (code == input::SC_MOUSE_CLICK) {
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            if (in_rect(cx, cy, frame.x + 46, frame.y + 256, 64, 26)) character = '\n';
            else if (in_rect(cx, cy, frame.x + 122, frame.y + 256, 88, 26)) return false;
        } else {
            character = input::scancode_to_ascii(code);
        }
        if (!character) continue;
        error = nullptr;
        if (*character == input::KEY_COPY || *character == input::KEY_CUT) {
            clipboard::set_text(name, length);
            if (*character == input::KEY_CUT) clear_text(name, capacity);
            continue;
        }
        if (*character == input::KEY_PASTE) {
            const char* source = clipboard::current.kind == clipboard::Kind::Entry
                ? clipboard::base_name(clipboard::current.path) : clipboard_as_text(false);
            std::size_t at = length;
            for (std::size_t i = 0; source[i] != '\0' && at + suffix_length + 1 < capacity && at + suffix_length < 24; ++i)
                if (clipboard::valid_name_char(source[i])) name[at++] = source[i];
            name[at] = '\0';
            continue;
        }
        if (*character == '\n') {
            char full[48];
            std::size_t n = 0;
            for (; name[n] != '\0'; ++n) full[n] = name[n];
            for (std::size_t i = 0; i <= suffix_length; ++i) full[n + i] = suffix[i];
            if (length == 0) { error = "TYPE A NAME FIRST"; continue; }
            if (!clipboard::valid_entry_name(full)) { error = "THAT NAME CANNOT BE USED"; continue; }
            const bool same = keep && text_length(keep) == text_length(full) && [&] {
                for (std::size_t i = 0; keep[i] != '\0'; ++i) if (keep[i] != full[i]) return false;
                return true; }();
            if (!same && entry_exists(dir, full)) { error = "SOMETHING WITH THAT NAME EXISTS"; continue; }
            return true;
        } else if (*character == '\b') {
            if (length > 0) name[length - 1] = '\0';
        } else if (clipboard::valid_name_char(*character) &&
                   length + suffix_length + 1 < capacity && length + suffix_length < 24) {
            name[length] = *character;
            name[length + 1] = '\0';
        }
    }
}

enum FileAction { FA_OPEN, FA_COPY, FA_RENAME, FA_DELETE, FA_PASTE,
                  FA_NEW_FILE, FA_NEW_FOLDER, FA_NEW_DOCUMENT, FA_REFRESH };

// Deletes a file or an empty folder; returns the status message.
const char* delete_entry(const FS::DirectoryEntry& entry, const char* entry_path) {
    const pointer::Busy busy;
    const bool removed = entry.is_directory ? FS::remove_directory(entry_path)
                                            : FS::remove_file(entry_path);
    if (removed) return "ENTRY DELETED";
    return is_system_path(entry_path) ? "SYSTEM FOLDER PROTECTED" : "FOLDER MUST BE EMPTY";
}

// Runs a context-menu action on the folder `dir` (and on `entry`, the item that
// was right-clicked, if any). Shared by Files and the desktop. Returns the status
// message; a leading '!' marks an error. FA_OPEN does nothing here.
const char* run_file_action(FileAction action, const char* dir,
                            const FS::DirectoryEntry* entry, const char* entry_path) {
    if (action == FA_OPEN) return nullptr;
    if (action == FA_REFRESH) return "REFRESHED";
    if (action == FA_PASTE) return paste_into(dir);
    if (action == FA_COPY) {
        return entry && clipboard::set_entry(entry_path, entry->is_directory)
            ? "COPIED - CTRL+V OR RIGHT-CLICK TO PASTE" : "!COULD NOT COPY THAT";
    }
    if (action == FA_DELETE) return entry ? delete_entry(*entry, entry_path) : "!NOTHING SELECTED";
    if (is_system_path(dir) || (action == FA_RENAME && entry && is_system_path(entry_path)))
        return "!SYSTEM FOLDER PROTECTED";
    if (action == FA_RENAME) {
        if (!entry) return "!NOTHING SELECTED";
        char name[48] = {};
        for (std::size_t i = 0; entry->name[i] != '\0' && i < 24; ++i) name[i] = entry->name[i];
        if (!files_prompt_name("RENAME", "", name, sizeof(name), dir, entry->name)) return nullptr;
        char new_path[48];
        if (!append_path(new_path, sizeof(new_path), dir, name)) return "!PATH TOO LONG";
        if (text_length(new_path) == text_length(entry_path) && clipboard::is_inside(new_path, entry_path))
            return "NAME NOT CHANGED";
        if (!copy_tree(entry_path, new_path, 0)) {
            remove_tree(new_path, 0);
            return "!COULD NOT RENAME (TOO BIG OR NO SPACE)";
        }
        return remove_tree(entry_path, 0) ? "RENAMED" : "!RENAMED, BUT THE OLD ONE COULD NOT BE REMOVED";
    }
    // New file / folder / document.
    char name[48] = {};
    const char* suffix = action == FA_NEW_DOCUMENT ? ".TXT" : "";
    const char* title = action == FA_NEW_FILE ? "NEW FILE"
                      : action == FA_NEW_FOLDER ? "NEW FOLDER" : "NEW DOCUMENT";
    if (!files_prompt_name(title, suffix, name, sizeof(name), dir, nullptr)) return nullptr;
    char full[48];
    std::size_t n = 0;
    for (; name[n] != '\0'; ++n) full[n] = name[n];
    for (std::size_t i = 0; i <= text_length(suffix); ++i) full[n + i] = suffix[i];
    char new_path[48];
    const pointer::Busy busy;
    const bool ok = append_path(new_path, sizeof(new_path), dir, full) &&
        (action == FA_NEW_FOLDER ? FS::create_directory(new_path) : FS::create_file(new_path, ""));
    if (!ok) return "!COULD NOT CREATE IT";
    return action == FA_NEW_FOLDER ? "FOLDER CREATED"
         : action == FA_NEW_DOCUMENT ? "DOCUMENT CREATED" : "FILE CREATED";
}

// Copies the marked entries of folder `dir` (entry i = row i) to the clipboard.
const char* copy_marked(const char* dir, const selection::Marks& marks, std::size_t count) {
    const std::size_t total = marks.total(count);
    if (total == 0) return "!NOTHING SELECTED";
    if (total > clipboard::MAX_ENTRIES) return "!AT MOST 16 ITEMS CAN BE COPIED AT ONCE";
    bool started = false;
    std::size_t copied = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (!marks.get(i)) continue;
        FS::DirectoryEntry entry{};
        char path[48];
        if (!FS::directory_entry(dir, i, entry) || !append_path(path, sizeof(path), dir, entry.name)) continue;
        if (!started) { clipboard::begin_entries(); started = true; }
        if (clipboard::add_entry(path, entry.is_directory)) ++copied;
    }
    if (copied == 0) return "!COULD NOT COPY THAT";
    return copied == 1 ? "COPIED - CTRL+V OR RIGHT-CLICK TO PASTE"
                       : count_message(copied, " ITEMS COPIED - CTRL+V TO PASTE");
}

// Deletes the marked entries of folder `dir`. Folders must be empty.
const char* delete_marked(const char* dir, const selection::Marks& marks, std::size_t count) {
    std::size_t deleted = 0, kept = 0;
    for (std::size_t i = count; i-- > 0;) {        // last first, so the rows above keep their numbers
        if (!marks.get(i)) continue;
        FS::DirectoryEntry entry{};
        char path[48];
        if (!FS::directory_entry(dir, i, entry) || !append_path(path, sizeof(path), dir, entry.name)) continue;
        if (delete_entry(entry, path)[0] == 'E') ++deleted;   // "ENTRY DELETED"
        else ++kept;
    }
    if (deleted == 0) return "!NOTHING DELETED (SYSTEM ITEMS OR FOLDERS THAT ARE NOT EMPTY)";
    return count_message(deleted, deleted == 1 ? " ITEM DELETED" : " ITEMS DELETED",
                         kept ? " - SOME KEPT (NOT EMPTY OR SYSTEM)" : "");
}

// How many entries of `dir` match, and the first match at or after `from`
// (going forward or back, wrapping round). `none` when nothing matches.
constexpr std::size_t NO_MATCH = static_cast<std::size_t>(-1);
std::size_t count_matches(const char* dir, std::size_t count, const char* query) {
    std::size_t found = 0;
    for (std::size_t i = 0; i < count; ++i) {
        FS::DirectoryEntry entry{};
        if (FS::directory_entry(dir, i, entry) && name_matches(entry.name, query)) ++found;
    }
    return found;
}
std::size_t find_match(const char* dir, std::size_t count, const char* query,
                       std::size_t from, bool forward) {
    for (std::size_t step = 0; step < count; ++step) {
        const std::size_t i = forward ? (from + step) % count : (from + count - step) % count;
        FS::DirectoryEntry entry{};
        if (FS::directory_entry(dir, i, entry) && name_matches(entry.name, query)) return i;
    }
    return NO_MATCH;
}

char g_files_start[48] = "/";   // folder Files opens in (the desktop sets it)

void draw_file_manager() {
    std::size_t selected = 0;
    std::size_t first_visible = 0;
    bool previewing = false;
    bool preview_readable = false;
    const char* status_message = nullptr;
    selection::Marks marks;            // rows selected by dragging or Ctrl+click
    char marks_dir[48] = {};           // the folder the marks belong to
    bool dragging = false;             // the left button is held after pressing on a row
    bool drag_moved = false;
    bool pending_open = false;         // pressed the selected row: opens on release unless dragged
    bool moving = false;               // pressed something selected: becomes a drag-and-drop move if dragged
    bool move_started = false;         // the pointer travelled far enough: it is a move now
    int move_x = 0, move_y = 0;        // where the press happened
    bool move_has_target = false;
    char move_dest[48] = {};           // the folder the drop would move into
    std::size_t move_row = NO_MATCH;   // the row that is the target, if it is one
    char move_status[80] = {};         // what the status line says while dragging
    std::size_t drag_anchor = 0;
    bool searching = false;            // the search box has the keyboard
    char query[24] = {};               // what was typed in it
    int search_step = 0;               // Up/Down while searching: -1 / +1
    char current_directory[48] = "/";
    for (std::size_t i = 0; i < sizeof(current_directory); ++i) current_directory[i] = g_files_start[i];
    for (std::size_t i = 0; i < sizeof(g_files_start); ++i) g_files_start[i] = i == 0 ? '/' : '\0';
    char preview_name[48];
    char preview_path[48];
    char preview_content[256];
    std::size_t preview_size = 0;
    clear_text(preview_name, sizeof(preview_name));
    clear_text(preview_path, sizeof(preview_path));
    clear_text(preview_content, sizeof(preview_content));

    while (true) {
        const std::size_t count = FS::directory_entry_count(current_directory);
        if (count == 0) selected = 0;
        else if (selected >= count) selected = count - 1;
        if (selected < first_visible) first_visible = selected;
        if (selected >= first_visible + 8) first_visible = selected - 7;
        {   // a different folder: forget the selection
            bool same = true;
            for (std::size_t i = 0; i < sizeof(marks_dir); ++i) {
                if (marks_dir[i] != current_directory[i]) same = false;
                if (current_directory[i] == '\0') break;
            }
            if (!same) {
                marks.clear();
                searching = false;               // a search belongs to the folder it was typed in
                query[0] = '\0';
                for (std::size_t i = 0; i < sizeof(marks_dir); ++i) marks_dir[i] = current_directory[i];
            }
        }
        const std::size_t marked_total = marks.total(count);

        AppFrame frame = draw_frame("FILES", previewing
            ? "BACK OR ESC RETURNS TO THE LIST" : current_directory);
        surface::fill_pixel_rect(frame.x + 28, frame.y + 112,
                                 frame.width - 56, frame.height - 156,
                                 {250, 249, 239});
        // Toolbar: UP / OPEN / DEL (or BACK while previewing), right-aligned.
        const std::size_t bar_x = frame.x + frame.width - 28 - 200;
        const std::size_t bar_y = frame.y + 74;
        // Where would a drop at (px, py) go? Sets move_has_target, move_dest, move_row.
        auto find_drop_target = [&](int px, int py) {
            move_has_target = false;
            move_row = NO_MATCH;
            if (in_rect(px, py, frame.x, frame.y, frame.width, frame.height)) {
                if (in_rect(px, py, bar_x, bar_y, 56, 26)) {             // UP: the parent folder
                    move_has_target = drag_drop::parent_of(current_directory, move_dest, sizeof(move_dest));
                    return;
                }
                const std::size_t shown = count - first_visible < 8 ? count - first_visible : 8;
                for (std::size_t row = 0; row < shown; ++row) {
                    const std::size_t row_y = frame.y + 158 + row * 32;
                    if (!in_rect(px, py, frame.x + 40, row_y - 4, frame.width - (count > 8 ? 108 : 80), 28)) continue;
                    const std::size_t index = first_visible + row;
                    FS::DirectoryEntry entry{};
                    if (marks.get(index) || !FS::directory_entry(current_directory, index, entry) ||
                        !entry.is_directory) return;                      // only another folder takes a drop
                    if (append_path(move_dest, sizeof(move_dest), current_directory, entry.name)) {
                        move_has_target = true;
                        move_row = index;
                    }
                    return;
                }
                return;
            }
            move_has_target = desktop_drop_target(px, py, move_dest, sizeof(move_dest));   // the desktop
        };
        if (previewing) {
            draw_button(bar_x + 144, bar_y, 56, "BACK");
        } else {
            draw_button(bar_x, bar_y, 56, "UP");
            draw_button(bar_x + 68, bar_y, 64, "OPEN");
            draw_button(bar_x + 144, bar_y, 56, "DEL");
            std::size_t box_x = 0, box_w = 0;
            search_box_rect(frame.x, bar_x, text_length(current_directory), box_x, box_w);
            char result[20] = {};
            bool result_ok = true;
            if (query[0] != '\0') {
                const std::size_t found = count_matches(current_directory, count, query);
                result_ok = found > 0;
                if (found == 0) { const char* none = "NO MATCH"; for (std::size_t i = 0; none[i]; ++i) result[i] = none[i]; }
                else count_message(found, found == 1 ? " MATCH" : " MATCHES", "", result, sizeof(result));
            }
            fx::add(box_x, bar_y, box_w, 26);
            draw_search_box(box_x, bar_y, box_w, query, searching, "SEARCH FILES  CTRL+F", result, result_ok);
        }
        if (!previewing) {
            surface::draw_text(frame.x + 48, frame.y + 132,
                               "DRAG OR CTRL+CLICK TO SELECT MANY   CTRL+A ALL", MUTED, 1);
            if (marked_total > 1) {
                char label_text[24];
                const char* label = count_message(marked_total, " SELECTED", "", label_text, sizeof(label_text));
                surface::draw_text(frame.x + frame.width - 48 - text_length(label) * 6, frame.y + 132,
                                   label, TEAL, 1);
            }
            if (status_message != nullptr) {
                // A leading '!' marks an error: shown in red, without the '!'.
                const bool error = status_message[0] == '!' || status_message[0] == 'S';
                surface::draw_text(frame.x + 48, frame.y + frame.height - 52,
                                   status_message[0] == '!' ? status_message + 1 : status_message,
                                   error ? CORAL : TEAL, 1);
            }
        }

        if (previewing) {
            surface::draw_text(frame.x + 48, frame.y + 128, preview_name, TEAL, 1);
            if (!preview_readable) {
                surface::draw_text(frame.x + 48, frame.y + 166,
                                   "FILE COULD NOT BE READ OR EXCEEDS 255 BYTES", CORAL, 1);
            } else {
                char line[64];
                std::size_t row = 0;
                std::size_t column = 0;
                clear_text(line, sizeof(line));
                for (std::size_t index = 0; index <= preview_size && row < 12; ++index) {
                    const char character = index == preview_size ? '\0' : preview_content[index];
                    if (character == '\n' || character == '\0' || column == sizeof(line) - 1) {
                        line[column] = '\0';
                        surface::draw_text(frame.x + 48, frame.y + 164 + row * 22,
                                           line, INK, 1);
                        ++row;
                        column = 0;
                        line[0] = '\0';
                    } else {
                        line[column++] = character;
                    }
                }
            }
        } else if (count == 0) {
            surface::draw_text(frame.x + 48, frame.y + 144,
                               "EMPTY FOLDER", MUTED, 1);
        } else {
            draw_list_scrollbar(frame, count, first_visible);
            const std::size_t visible_count = count - first_visible < 8
                ? count - first_visible : 8;
            for (std::size_t row = 0; row < visible_count; ++row) {
                const std::size_t entry_index = first_visible + row;
                FS::DirectoryEntry entry{};
                if (!FS::directory_entry(current_directory, entry_index, entry)) continue;
                const std::size_t row_y = frame.y + 158 + row * 32;
                fx::add(frame.x + 40, row_y - 4, frame.width - (count > 8 ? 108 : 80), 26);
                const bool highlighted = entry_index == selected || marks.get(entry_index);
                const bool matched = name_matches(entry.name, query);
                if (moving && move_started && entry_index == move_row) {
                    surface::fill_pixel_rect(frame.x + 40, row_y - 4,
                                             frame.width - (count > 8 ? 108 : 80), 26, {190, 226, 255});
                } else if (highlighted) {
                    surface::fill_pixel_rect(frame.x + 40, row_y - 4,
                                             frame.width - (count > 8 ? 108 : 80), 26, {217, 238, 234});
                } else if (matched) {
                    surface::fill_pixel_rect(frame.x + 40, row_y - 4,
                                             frame.width - (count > 8 ? 108 : 80), 26, {255, 244, 200});
                }
                surface::draw_text(frame.x + 54, row_y, entry.name,
                                   highlighted || matched ? INK : MUTED, 1);
                surface::draw_text(frame.x + frame.width - (count > 8 ? 164 : 136), row_y,
                                   entry.is_directory ? "FOLDER" : "FILE",
                                   entry.is_directory ? TEAL : MUTED, 1);
            }
        }

        present_frame(frame);
        // Wait for something that changes the screen. Key releases, the 0xE0
        // prefix of the arrow keys and keys the app does not use change nothing,
        // so they must not redraw: redrawing the whole window for each of them
        // is what made the list flicker.
        std::uint8_t scancode = 0;
        std::optional<char> character;
        while (true) {
            if (moving) {
                // The button is held after pressing something that was already selected.
                (void)input::try_read_scancode();          // keeps the pointer moving
                const int px = pointer::cursor_x, py = pointer::cursor_y;
                if (!pointer::left_down) {
                    moving = false;
                    scancode = 0;
                    if (!move_started) {
                        // Only a click. On the selected row that opens it; on one of
                        // several selected rows it selects just that one.
                        if (pending_open) character = '\n';
                        else marks.set_range(selected, selected);
                        pending_open = false;
                        break;
                    }
                    move_started = false;
                    find_drop_target(px, py);
                    if (move_has_target) {
                        status_message = move_marked(current_directory, marks, count, move_dest);
                        if (status_message[0] != '!') marks.set_range(selected, selected);
                    } else {
                        status_message = "!DROP ON A FOLDER, THE UP BUTTON OR THE DESKTOP";
                    }
                    move_row = NO_MATCH;
                    break;
                }
                bool changed = false;
                if (!move_started) {
                    if (!drag_drop::moved_far_enough(move_x, move_y, px, py)) continue;
                    move_started = true;
                    pending_open = false;
                    changed = true;
                }
                const bool had_target = move_has_target;
                const std::size_t had_row = move_row;
                char had_dest[48];
                for (std::size_t i = 0; i < sizeof(had_dest); ++i) had_dest[i] = move_dest[i];
                find_drop_target(px, py);
                if (had_target != move_has_target || had_row != move_row) changed = true;
                for (std::size_t i = 0; move_has_target && i < sizeof(had_dest); ++i) {
                    if (had_dest[i] != move_dest[i]) { changed = true; break; }
                    if (move_dest[i] == '\0') break;
                }
                if (!changed) continue;
                {   // "MOVE 2 ITEMS TO /home/Desktop", or what to do when there is no target
                    const char* head = "MOVE ";
                    std::size_t o = 0;
                    for (std::size_t i = 0; head[i] != '\0'; ++i) move_status[o++] = head[i];
                    if (move_has_target) {
                        char number[24];
                        const std::size_t picked = marks.total(count);
                        count_message(picked, picked == 1 ? " ITEM TO " : " ITEMS TO ", "", number, sizeof(number));
                        for (std::size_t i = 0; number[i] != '\0'; ++i) move_status[o++] = number[i];
                        for (std::size_t i = 0; move_dest[i] != '\0' && o + 1 < sizeof(move_status); ++i)
                            move_status[o++] = move_dest[i];
                        move_status[o] = '\0';
                    } else {
                        const char* hint = "DROP ON A FOLDER, THE UP BUTTON OR THE DESKTOP";
                        o = 0;
                        for (std::size_t i = 0; hint[i] != '\0'; ++i) move_status[o++] = hint[i];
                        move_status[o] = '\0';
                    }
                    status_message = move_status;
                }
                scancode = 0;
                break;
            }
            if (dragging) {
                // The button is held after pressing on a row: dragging over rows selects them.
                (void)input::try_read_scancode();          // keeps the pointer moving
                if (!pointer::left_down) {
                    dragging = false;
                    if (pending_open && !drag_moved) character = '\n';
                    pending_open = false;
                    scancode = 0;
                    break;
                }
                const std::size_t rows_shown = count - first_visible < 8 ? count - first_visible : 8;
                const std::size_t over = first_visible +
                    selection::row_at(pointer::cursor_y, static_cast<int>(frame.y + 154), 32, rows_shown);
                if (over != selected) {
                    drag_moved = true;
                    pending_open = false;
                    selected = over;
                    marks.set_range(drag_anchor, over);
                    scancode = 0;
                    break;
                }
                continue;
            }
            scancode = input::read_scancode();
            if (scancode == input::SC_MOUSE_CLICK || scancode == input::SC_MOUSE_RIGHT ||
                scancode == 0x01 || scancode == input::SC_REDRAW ||
                scancode == input::SC_WHEEL_UP || scancode == input::SC_WHEEL_DOWN) break;
            if (auto arrow = input::decode_arrow_key(scancode)) {
                if (searching && !previewing) {          // arrows step through the matches
                    search_step = *arrow == input::ArrowKey::Up ? -1
                                : *arrow == input::ArrowKey::Down ? 1 : 0;
                    scancode = 0;
                    break;
                }
                // Up/Down move the selection like W/S. Left goes up a folder
                // (Backspace) and Right opens (Enter). Right is not mapped to
                // 'D', which deletes.
                switch (*arrow) {
                case input::ArrowKey::Up: character = 'w'; break;
                case input::ArrowKey::Down: character = 's'; break;
                case input::ArrowKey::Left: character = '\b'; break;
                case input::ArrowKey::Right: character = '\n'; break;
                }
                break;
            }
            character = input::scancode_to_ascii(scancode);
            if (character) break;
        }
        if (scancode == input::SC_WHEEL_UP || scancode == input::SC_WHEEL_DOWN) {
            // Mouse wheel: three rows per notch; the selection follows the window.
            if (!previewing) list_wheel(scancode, count, first_visible, selected);
            continue;
        }
        if (scancode == input::SC_MOUSE_RIGHT && !previewing) {
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            const char* labels[7];
            FileAction actions[7];
            std::size_t menu_count = 0;
            const std::size_t shown = count - first_visible < 8 ? count - first_visible : 8;
            bool on_row = false;
            for (std::size_t row = 0; row < shown; ++row) {
                const std::size_t row_y = frame.y + 158 + row * 32;
                if (!in_rect(cx, cy, frame.x + 40, row_y - 4, frame.width - (count > 8 ? 108 : 80), 28)) continue;
                selected = first_visible + row;
                if (!marks.get(selected)) marks.set_range(selected, selected);   // keep a selection that includes it
                on_row = true;
                break;
            }
            auto add_item = [&](const char* label, FileAction action) {
                labels[menu_count] = label;
                actions[menu_count++] = action;
            };
            if (on_row && marks.total(count) > 1) {
                add_item("COPY", FA_COPY);
                add_item("DELETE", FA_DELETE);
                add_item(clipboard::has_contents() ? "PASTE" : "~PASTE", FA_PASTE);
            } else if (on_row) {
                add_item("OPEN", FA_OPEN);
                add_item("COPY", FA_COPY);
                add_item("RENAME", FA_RENAME);
                add_item("DELETE", FA_DELETE);
                add_item(clipboard::has_contents() ? "PASTE" : "~PASTE", FA_PASTE);
            } else if (in_rect(cx, cy, frame.x + 28, frame.y + 112, frame.width - 56, frame.height - 164)) {
                add_item("NEW FILE", FA_NEW_FILE);
                add_item("NEW FOLDER", FA_NEW_FOLDER);
                add_item("NEW DOCUMENT", FA_NEW_DOCUMENT);
                add_item("REFRESH", FA_REFRESH);
                add_item(clipboard::has_contents() ? "PASTE" : "~PASTE", FA_PASTE);
            }
            if (menu_count == 0) continue;
            const int choice = context_menu(cx, cy, labels, menu_count);
            if (choice < 0) continue;
            const FileAction action = actions[choice];
            FS::DirectoryEntry entry{};
            char entry_path[48] = {};
            const bool have_entry = on_row && count > 0 &&
                FS::directory_entry(current_directory, selected, entry) &&
                append_path(entry_path, sizeof(entry_path), current_directory, entry.name);
            if (action == FA_OPEN) character = '\n';
            else if (action == FA_DELETE) character = 'd';
            else if (action == FA_COPY && marks.total(count) > 1)
                status_message = copy_marked(current_directory, marks, count);
            else status_message = run_file_action(action, current_directory,
                                                  have_entry ? &entry : nullptr, entry_path);
            if (!character) continue;
        } else if (scancode == input::SC_MOUSE_RIGHT) {
            continue;
        }
        if (is_close_click(frame, scancode)) return;
        if (search_step != 0) {
            const int step = search_step;
            search_step = 0;
            if (query[0] != '\0' && count > 0) {
                const std::size_t start = step > 0 ? selected + 1 : selected + count - 1;
                const std::size_t hit = find_match(current_directory, count, query, start % count, step > 0);
                if (hit != NO_MATCH) { selected = hit; marks.clear(); }
            }
            continue;
        }
        if (scancode == 0x01 && !previewing && (searching || query[0] != '\0')) {
            searching = false;                   // Esc first clears the search, then closes the folder
            query[0] = '\0';
            continue;
        }
        if (scancode == 0x01) {
            if (previewing) previewing = false;
            else if (current_directory[0] == '/' && current_directory[1] == '\0') return;
            else move_to_parent(current_directory);
            selected = 0;
            first_visible = 0;
            continue;
        }
        if (scancode == input::SC_MOUSE_CLICK) {
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            std::size_t box_x = 0, box_w = 0;
            search_box_rect(frame.x, bar_x, text_length(current_directory), box_x, box_w);
            if (previewing) {
                if (in_rect(cx, cy, bar_x + 144, bar_y, 56, 26)) character = '\n';
            } else if (in_rect(cx, cy, box_x, bar_y, box_w, 26)) {
                searching = true;
            } else if (in_rect(cx, cy, bar_x, bar_y, 56, 26)) {
                character = '\b';
            } else if (in_rect(cx, cy, bar_x + 68, bar_y, 64, 26)) {
                character = '\n';
            } else if (in_rect(cx, cy, bar_x + 144, bar_y, 56, 26)) {
                character = 'd';
            } else if (list_scrollbar_click(frame, cx, cy, count, first_visible, selected)) {
                // scrolled
            } else {
                searching = false;               // a click elsewhere leaves the search box
                // A click on a row selects it; clicking the selected row opens it.
                const std::size_t shown = count - first_visible < 8 ? count - first_visible : 8;
                for (std::size_t row = 0; row < shown; ++row) {
                    const std::size_t row_y = frame.y + 158 + row * 32;
                    if (in_rect(cx, cy, frame.x + 40, row_y - 4, frame.width - (count > 8 ? 108 : 80), 28)) {
                        const std::size_t clicked = first_visible + row;
                        if (input::ctrl_held()) {
                            // Ctrl+click adds or removes one row.
                            if (marks.total(count) == 0) marks.set(selected, true);
                            marks.toggle(clicked);
                            selected = clicked;
                        } else if ((marks.get(clicked) && marks.total(count) > 1) ||
                                   (clicked == selected && marks.total(count) <= 1)) {
                            // A press on something already selected: dragging it moves it
                            // (onto a folder, the UP button or the desktop). Without a
                            // drag, the selected row opens, or one of several is picked alone.
                            pending_open = clicked == selected && marks.total(count) <= 1;
                            if (marks.total(count) <= 1) marks.set_range(clicked, clicked);
                            selected = clicked;
                            move_x = cx;
                            move_y = cy;
                            move_started = false;
                            move_has_target = false;
                            move_row = NO_MATCH;
                            moving = true;
                        } else {
                            // A press selects the row and starts a drag. Pressing the
                            // selected row opens it when the button comes up.
                            pending_open = clicked == selected && marks.total(count) <= 1;
                            marks.set_range(clicked, clicked);
                            selected = clicked;
                            drag_anchor = clicked;
                            drag_moved = false;
                            dragging = true;
                        }
                        break;
                    }
                }
            }
        }
        if (!character) continue;
        if (!previewing && *character == input::KEY_FIND) { searching = true; continue; }
        if (!previewing && !searching && *character == '/') { searching = true; continue; }
        if (!previewing && searching) {
            const char c = *character;
            const std::size_t length = text_length(query);
            if (c == '\n') {
                searching = false;               // Enter opens the match that is selected
                query[0] = '\0';
            } else if (c == '\b') {
                if (length > 0) query[length - 1] = '\0';
                else searching = false;
                if (query[0] != '\0' && count > 0) {
                    const std::size_t hit = find_match(current_directory, count, query, 0, true);
                    if (hit != NO_MATCH) { selected = hit; marks.clear(); }
                }
                continue;
            } else {
                if (c >= 32 && c < 127 && length + 1 < sizeof(query)) {
                    query[length] = c;
                    query[length + 1] = '\0';
                    if (count > 0) {
                        const std::size_t hit = find_match(current_directory, count, query, 0, true);
                        if (hit != NO_MATCH) { selected = hit; marks.clear(); }
                    }
                }
                continue;
            }
        }
        if (*character == input::KEY_SELECT_ALL) {
            if (!previewing) marks.select_all(count);
            continue;
        }
        if (*character == input::KEY_COPY && !previewing && marks.total(count) > 1) {
            status_message = copy_marked(current_directory, marks, count);
            continue;
        }
        if (*character == input::KEY_COPY || *character == input::KEY_PASTE) {
            // Ctrl+C copies the selected file or folder; Ctrl+V pastes into this folder.
            FS::DirectoryEntry entry{};
            char entry_path[48] = {};
            const bool have_entry = !previewing && count > 0 &&
                FS::directory_entry(current_directory, selected, entry) &&
                append_path(entry_path, sizeof(entry_path), current_directory, entry.name);
            status_message = run_file_action(*character == input::KEY_COPY ? FA_COPY : FA_PASTE,
                                             current_directory, have_entry ? &entry : nullptr, entry_path);
            continue;
        }
        if (previewing) {
            if (*character == '\n' || *character == '\b') previewing = false;
            continue;
        }
        if (*character == '\b') {
            if (!(current_directory[0] == '/' && current_directory[1] == '\0')) {
                move_to_parent(current_directory);
                selected = 0;
                first_visible = 0;
            }
            continue;
        }
        if (*character == 'd' && count > 0 && marks.total(count) > 1) {
            status_message = delete_marked(current_directory, marks, count);
            marks.clear();
            continue;
        }
        if (*character == 'd' && count > 0) {
            FS::DirectoryEntry entry{};
            if (!FS::directory_entry(current_directory, selected, entry)) continue;
            char entry_path[48];
            if (!append_path(entry_path, sizeof(entry_path), current_directory, entry.name)) continue;
            const pointer::Busy busy;
            const bool removed = entry.is_directory
                ? FS::remove_directory(entry_path) : FS::remove_file(entry_path);
            if (removed) {
                status_message = "ENTRY DELETED";
                if (selected > 0) --selected;
            } else if (is_system_path(entry_path)) {
                status_message = "SYSTEM FOLDER PROTECTED";
            } else {
                status_message = "FOLDER MUST BE EMPTY";
            }
            continue;
        }
        if (*character == 'j' || *character == 's') {
            marks.clear();
            if (count > 0 && selected + 1 < count) ++selected;
        } else if (*character == 'k' || *character == 'w') {
            marks.clear();
            if (selected > 0) --selected;
        } else if (*character == '\n' && count > 0) {
            FS::DirectoryEntry entry{};
            if (!FS::directory_entry(current_directory, selected, entry)) continue;
            char entry_path[48];
            if (!append_path(entry_path, sizeof(entry_path), current_directory, entry.name)) continue;
            if (entry.is_directory) {
                const std::size_t path_length = text_length(entry_path);
                for (std::size_t index = 0; index < path_length; ++index) {
                    current_directory[index] = entry_path[index];
                }
                current_directory[path_length] = '\0';
                selected = 0;
                first_visible = 0;
                status_message = nullptr;
                continue;
            }
            for (std::size_t index = 0; entry.name[index] != '\0'; ++index) {
                preview_name[index] = entry.name[index];
            }
            preview_name[text_length(entry.name)] = '\0';
            for (std::size_t index = 0; entry_path[index] != '\0'; ++index) {
                preview_path[index] = entry_path[index];
            }
            preview_path[text_length(entry_path)] = '\0';
            preview_readable = FS::read_file(preview_path,
                reinterpret_cast<std::uint8_t*>(preview_content),
                sizeof(preview_content) - 1, preview_size);
            if (preview_readable) preview_content[preview_size] = '\0';
            previewing = true;
        }
    }
}



// -- WI-FI ----------------------------------------------------------------
// Reached from Settings (key 3) and SYSTEM > WI-FI. The manager lives in
// wifi.hpp; this is the screen plus saving the credential list to
// /system/WIFI.CFG. There is no Wi-Fi driver yet, so at boot the manager has
// no adapter; the screen then shows the real wired (Ethernet) connection.
constexpr const char* WIFI_CONFIG_PATH = "/system/WIFI.CFG";

void wifi_save() {
    char buffer[1024];
    wifi::manager().serialize(buffer, sizeof(buffer));
    FS::create_file(WIFI_CONFIG_PATH, buffer);
}

void wifi_load() {
    static char buffer[1024];
    std::size_t bytes = 0;
    if (FS::read_file(WIFI_CONFIG_PATH, reinterpret_cast<std::uint8_t*>(buffer),
                      sizeof(buffer), bytes)) {
        wifi::manager().load(buffer, bytes);
    }
}

std::size_t wifi_put_number(char* out, std::size_t pos, int value);
std::size_t wifi_put_mac(char* out, std::size_t pos, const std::uint8_t* mac);

// "a.b.c.d" for an IPv4 address held as a host-order uint32 (10.0.2.15 = 0x0A00020F).
std::size_t wifi_put_ip(char* out, std::size_t pos, std::uint32_t ip) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        pos = wifi_put_number(out, pos, static_cast<int>((ip >> shift) & 0xFF));
        if (shift) out[pos++] = '.';
    }
    return pos;
}

// The wired connection: this is the only real network Zanop has today.
void wifi_draw_ethernet(const AppFrame& frame, std::size_t y) {
    surface::fill_pixel_rect(frame.x + 28, y, frame.width - 56, 84, {222, 232, 233});
    surface::draw_text(frame.x + 44, y + 12, "ETHERNET (E1000)", INK, 1);
    char line[64];
    std::size_t p = 0;
    if (Drivers::E1000::is_present()) {
        const char lead[] = "CONNECTED   IP ";
        for (std::size_t i = 0; lead[i]; ++i) line[p++] = lead[i];
        p = wifi_put_ip(line, p, Net::local_ip());
        line[p] = '\0';
        surface::draw_text(frame.x + 44, y + 34, line, TEAL, 1);
        p = 0;
        const char mac[] = "MAC ";
        for (std::size_t i = 0; mac[i]; ++i) line[p++] = mac[i];
        p = wifi_put_mac(line, p, Drivers::E1000::stats().mac);
        line[p] = '\0';
        surface::draw_text(frame.x + 44, y + 56, line, MUTED, 1);
    } else {
        surface::draw_text(frame.x + 44, y + 34, "NO ETHERNET ADAPTER FOUND", CORAL, 1);
    }
}

void wifi_draw_bars(std::size_t x, std::size_t y, int signal) {
    const int thresholds[4] = {15, 35, 55, 75};
    for (int bar = 0; bar < 4; ++bar) {
        const std::size_t h = 4 + static_cast<std::size_t>(bar) * 4;
        surface::fill_pixel_rect(x + static_cast<std::size_t>(bar) * 7, y + 16 - h, 5, h,
                                 signal >= thresholds[bar] ? TEAL : Color{190, 204, 210});
    }
}

// "aa:bb:cc:dd:ee:ff" for a MAC address.
std::size_t wifi_put_mac(char* out, std::size_t pos, const std::uint8_t* mac) {
    const char* hex = "0123456789ABCDEF";
    for (int i = 0; i < 6; ++i) {
        out[pos++] = hex[mac[i] >> 4];
        out[pos++] = hex[mac[i] & 15];
        if (i < 5) out[pos++] = ':';
    }
    return pos;
}

std::size_t wifi_put_number(char* out, std::size_t pos, int value) {
    if (value < 0) value = 0;
    char digits[8];
    std::size_t n = 0;
    do { digits[n++] = static_cast<char>('0' + value % 10); value /= 10; } while (value);
    while (n) out[pos++] = digits[--n];
    return pos;
}

enum class WifiMode { List, Password, Forget };

void draw_wifi() {
    wifi::Manager& manager = wifi::manager();
    manager.refresh();
    if (manager.take_dirty()) wifi_save();

    WifiMode mode = WifiMode::List;
    char message[72];
    clear_text(message, sizeof(message));
    bool message_is_error = false;
    char target[wifi::MAX_SSID + 1];
    clear_text(target, sizeof(target));
    char password[wifi::MAX_PASSPHRASE + 1];
    std::size_t password_len = 0;
    password[0] = '\0';
    constexpr std::size_t VISIBLE = 8;
    std::size_t net_first = 0;   // first network showing; the list scrolls past 8

    auto set_message = [&](const char* text, bool error) {
        std::size_t i = 0;
        for (; text[i] && i + 1 < sizeof(message); ++i) message[i] = text[i];
        message[i] = '\0';
        message_is_error = error;
    };
    auto finish_connect = [&](wifi::Error e, const char* ssid) {
        if (e == wifi::Error::None) {
            char text[72];
            std::size_t pos = 0;
            const char prefix[] = "CONNECTED TO ";
            for (std::size_t i = 0; prefix[i]; ++i) text[pos++] = prefix[i];
            for (std::size_t i = 0; ssid[i] && pos + 1 < sizeof(text); ++i) text[pos++] = ssid[i];
            text[pos] = '\0';
            set_message(text, false);
        } else {
            set_message(wifi::error_text(e), true);
        }
        if (manager.take_dirty()) wifi_save();
    };

    while (true) {
        const char* subtitle = mode == WifiMode::Password ? "ENTER THE NETWORK PASSWORD"
                             : mode == WifiMode::Forget ? "FORGET A SAVED NETWORK"
                             : "WI-FI NETWORKS";
        AppFrame frame = draw_frame("WI-FI", subtitle);

        // Status banner.
        const bool up = manager.connected();
        surface::fill_pixel_rect(frame.x + 28, frame.y + 96, frame.width - 56, 40,
                                 up ? Color{18, 86, 91} : Color{86, 98, 106});
        char status[64];
        std::size_t pos = 0;
        const char* lead = up ? "CONNECTED  " : "NOT CONNECTED";
        for (std::size_t i = 0; lead[i]; ++i) status[pos++] = lead[i];
        if (up) {
            for (std::size_t i = 0; manager.connected_ssid()[i] && pos < 44; ++i)
                status[pos++] = manager.connected_ssid()[i];
            const char sig[] = "  SIGNAL ";
            for (std::size_t i = 0; sig[i]; ++i) status[pos++] = sig[i];
            pos = wifi_put_number(status, pos, manager.connected_signal());
        }
        status[pos] = '\0';
        surface::draw_text(frame.x + 44, frame.y + 111, status, {238, 245, 248}, 1);
        if (up) wifi_draw_bars(frame.x + frame.width - 90, frame.y + 104, manager.connected_signal());

        if (mode == WifiMode::Password) {
            surface::draw_text(frame.x + 32, frame.y + 160, "NETWORK", MUTED, 1);
            surface::draw_text(frame.x + 32, frame.y + 178, target, INK, 2);
            surface::draw_text(frame.x + 32, frame.y + 222, "PASSWORD", MUTED, 1);
            surface::fill_pixel_rect(frame.x + 32, frame.y + 240, frame.width - 64, 30,
                                     {250, 249, 239});
            char masked[wifi::MAX_PASSPHRASE + 1];
            for (std::size_t i = 0; i < password_len; ++i) masked[i] = '*';
            masked[password_len] = '\0';
            surface::draw_text(frame.x + 42, frame.y + 248, masked, INK, 1);
            surface::fill_pixel_rect(frame.x + 42 + password_len * 6, frame.y + 246, 2, 14, TEAL);
            surface::draw_text(frame.x + 32, frame.y + 284,
                               "8 TO 63 CHARACTERS", MUTED, 1);
            if (message[0]) surface::draw_text(frame.x + 32, frame.y + 312, message,
                                               message_is_error ? CORAL : TEAL, 1);
            draw_button(frame.x + 32, frame.y + 336, 120, "CONNECT");
            draw_button(frame.x + 164, frame.y + 336, 120, "CANCEL");
            surface::draw_text(frame.x + 32, frame.y + 372,
                               "ENTER CONNECT   BACKSPACE DELETE   ESC CANCEL", MUTED, 1);
        } else if (mode == WifiMode::Forget) {
            if (manager.saved_count() == 0)
                surface::draw_text(frame.x + 32, frame.y + 168, "NO SAVED NETWORKS", MUTED, 1);
            for (std::size_t i = 0; i < manager.saved_count() && i < VISIBLE; ++i) {
                char row[48];
                std::size_t p = 0;
                row[p++] = static_cast<char>('1' + i);
                row[p++] = ' ';
                row[p++] = ' ';
                for (std::size_t k = 0; manager.saved(i).ssid[k] && p < 46; ++k)
                    row[p++] = manager.saved(i).ssid[k];
                row[p] = '\0';
                surface::draw_text(frame.x + 32, frame.y + 160 + i * 24, row, INK, 1);
            }
            draw_button(frame.x + 32, frame.y + 336, 120, "BACK");
            surface::draw_text(frame.x + 32, frame.y + 372,
                               "CLICK OR PRESS A NUMBER TO FORGET   ESC BACK", MUTED, 1);
        } else {
            if (!manager.adapter_present()) {
                surface::draw_text(frame.x + 32, frame.y + 160, wifi::error_text(wifi::Error::NoAdapter),
                                   CORAL, 1);
                surface::draw_text(frame.x + 32, frame.y + 180,
                                   "WI-FI NEEDS A DRIVER, WHICH ZANOP DOES NOT HAVE YET.", MUTED, 1);
                wifi_draw_ethernet(frame, frame.y + 212);
            } else if (manager.network_count() == 0) {
                surface::draw_text(frame.x + 32, frame.y + 160, "NO NETWORKS FOUND - PRESS R", MUTED, 1);
            }
            if (net_first > scrollbar::max_first(manager.network_count(), VISIBLE))
                net_first = scrollbar::max_first(manager.network_count(), VISIBLE);
            const std::size_t net_width = manager.network_count() > VISIBLE ? frame.width - 80
                                                                              : frame.width - 48;
            for (std::size_t i = 0; i < VISIBLE && net_first + i < manager.network_count(); ++i) {
                const wifi::Network& net = manager.network(net_first + i);
                const std::size_t y = frame.y + 150 + i * 24;
                const bool active = up && wifi::detail::same(net.ssid, manager.connected_ssid());
                if (active) surface::fill_pixel_rect(frame.x + 24, y - 4, net_width, 22,
                                                     {208, 232, 232});
                char num[3] = {static_cast<char>('1' + i), '\0', '\0'};
                surface::draw_text(frame.x + 32, y, num, MUTED, 1);
                surface::draw_text(frame.x + 54, y, net.ssid, INK, 1);
                surface::draw_text(frame.x + 270, y,
                                   net.security == wifi::Security::Wpa2 ? "WPA2" : "OPEN",
                                   MUTED, 1);
                wifi_draw_bars(frame.x + 336, y - 3, net.signal);
                char pct[6];
                const std::size_t p = wifi_put_number(pct, 0, net.signal);
                pct[p] = '\0';
                surface::draw_text(frame.x + 372, y, pct, INK, 1);
                if (active) surface::draw_text(frame.x + 430, y, "CONNECTED", TEAL, 1);
                else if (manager.is_saved(net.ssid)) surface::draw_text(frame.x + 430, y, "SAVED", MUTED, 1);
            }
            draw_scrollbar(frame.x + frame.width - 52, frame.y + 146, VISIBLE * 24,
                           manager.network_count(), VISIBLE, net_first);
            if (message[0]) surface::draw_text(frame.x + 32, frame.y + 350, message,
                                               message_is_error ? CORAL : TEAL, 1);
            draw_button(frame.x + 32, frame.y + 372, 130, "R  REFRESH");
            draw_button(frame.x + 174, frame.y + 372, 150, "D  DISCONNECT");
            draw_button(frame.x + 336, frame.y + 372, 120, "F  FORGET");
            if (manager.adapter_present() && !FS::is_mounted())
                surface::draw_text(frame.x + 100, frame.y + frame.height - 25,
                                   "NO DISK - NOT SAVED", CORAL, 1);
        }
        present_frame(frame);

        const UiEvent event = wait_ui_event();
        bool escape = false;
        char c = 0;
        if (event.is_click) {
            // Translate a click into the key it stands for.
            if (close_clicked(frame, event)) {
                escape = true;
            } else if (mode == WifiMode::Password) {
                if (in_rect(event.x, event.y, frame.x + 32, frame.y + 336, 120, 26)) c = '\n';
                else if (in_rect(event.x, event.y, frame.x + 164, frame.y + 336, 120, 26)) escape = true;
            } else if (mode == WifiMode::Forget) {
                if (in_rect(event.x, event.y, frame.x + 32, frame.y + 336, 120, 26)) escape = true;
                for (std::size_t i = 0; i < manager.saved_count() && i < VISIBLE; ++i)
                    if (in_rect(event.x, event.y, frame.x + 24, frame.y + 156 + i * 24,
                                frame.width - 48, 22))
                        c = static_cast<char>('1' + i);
            } else {
                if (scrollbar_click(frame.x + frame.width - 52, frame.y + 146, VISIBLE * 24,
                                    event.x, event.y, manager.network_count(), VISIBLE, net_first))
                    continue;                      // scrolled the list
                for (std::size_t i = 0; i < VISIBLE && net_first + i < manager.network_count(); ++i)
                    if (in_rect(event.x, event.y, frame.x + 24, frame.y + 146 + i * 24,
                                manager.network_count() > VISIBLE ? frame.width - 80 : frame.width - 48, 22))
                        c = static_cast<char>('1' + i);
                if (in_rect(event.x, event.y, frame.x + 32, frame.y + 372, 130, 26)) c = 'r';
                else if (in_rect(event.x, event.y, frame.x + 174, frame.y + 372, 150, 26)) c = 'd';
                else if (in_rect(event.x, event.y, frame.x + 336, frame.y + 372, 120, 26)) c = 'f';
            }
            if (!escape && c == 0) continue; // click on nothing
        } else if (event.scancode == 0x01) {
            escape = true;
        } else if (event.scancode == input::SC_WHEEL_UP || event.scancode == input::SC_WHEEL_DOWN) {
            if (mode == WifiMode::List) wheel_scroll(event.scancode, manager.network_count(), VISIBLE, net_first);
            continue;
        } else if (auto arrow = input::decode_arrow_key(event.scancode)) {
            // Up/Down scroll the network list a row at a time.
            if (mode == WifiMode::List) {
                if (*arrow == input::ArrowKey::Up && net_first > 0) --net_first;
                else if (*arrow == input::ArrowKey::Down &&
                         net_first < scrollbar::max_first(manager.network_count(), VISIBLE)) ++net_first;
            }
            continue;
        } else {
            auto character = input::scancode_to_ascii(event.scancode);
            if (!character) continue;
            c = *character;
        }
        if (escape) {
            if (mode == WifiMode::List) return;
            mode = WifiMode::List;
            set_message("", false);
            password_len = 0;
            password[0] = '\0';
            continue;
        }

        if (mode == WifiMode::Password) {
            if (c == '\b') {
                if (password_len > 0) password[--password_len] = '\0';
            } else if (c == '\n') {
                const wifi::Error e = manager.connect(target, password);
                finish_connect(e, target);
                if (e == wifi::Error::PasswordLength) {
                    continue; // stay here so the user can fix the length
                }
                mode = WifiMode::List;
                password_len = 0;
                password[0] = '\0';
            } else if (c == input::KEY_PASTE) {
                const char* source = clipboard_as_text(false);
                for (std::size_t i = 0; source[i] != '\0' && password_len < wifi::MAX_PASSPHRASE; ++i)
                    if (source[i] >= 32 && source[i] <= 126) password[password_len++] = source[i];
                password[password_len] = '\0';
            } else if (c >= 32 && password_len < wifi::MAX_PASSPHRASE) {
                password[password_len++] = c;
                password[password_len] = '\0';
            }
            continue;
        }

        if (mode == WifiMode::Forget) {
            if (c >= '1' && c <= '8') {
                const std::size_t i = static_cast<std::size_t>(c - '1');
                if (i < manager.saved_count()) {
                    char name[wifi::MAX_SSID + 1];
                    std::size_t k = 0;
                    for (; manager.saved(i).ssid[k]; ++k) name[k] = manager.saved(i).ssid[k];
                    name[k] = '\0';
                    manager.forget(name);
                    wifi_save();
                    set_message("NETWORK FORGOTTEN", false);
                    mode = WifiMode::List;
                    manager.refresh();
                }
            }
            continue;
        }

        if (c >= '1' && c <= '8') {
            const std::size_t i = net_first + static_cast<std::size_t>(c - '1');
            if (i >= manager.network_count()) continue;
            const wifi::Network net = manager.network(i);
            if (net.security == wifi::Security::Open || manager.is_saved(net.ssid)) {
                finish_connect(manager.connect(net.ssid, nullptr), net.ssid);
                // A saved password that no longer works: ask for a new one.
                if (manager.last_error() == wifi::Error::BadPassword) {
                    mode = WifiMode::Password;
                    password_len = 0;
                    password[0] = '\0';
                    for (std::size_t k = 0; k <= wifi::MAX_SSID; ++k) target[k] = net.ssid[k];
                }
            } else {
                mode = WifiMode::Password;
                password_len = 0;
                password[0] = '\0';
                for (std::size_t k = 0; k <= wifi::MAX_SSID; ++k) target[k] = net.ssid[k];
                set_message("", false);
            }
        } else if (c == 'r' || c == 'R') {
            manager.refresh();
            if (manager.take_dirty()) wifi_save();
            set_message("LIST REFRESHED", false);
        } else if (c == 'd' || c == 'D') {
            const wifi::Error e = manager.disconnect();
            if (e == wifi::Error::None) set_message("DISCONNECTED", false);
            else set_message(wifi::error_text(e), true);
        } else if (c == 'f' || c == 'F') {
            mode = WifiMode::Forget;
        }
    }
}

void draw_settings() {
    while (true) {
        AppFrame frame = draw_frame("SETTINGS", "DESKTOP APPEARANCE AND NETWORK");
        const bool warm = warm_theme_enabled();
        surface::fill_pixel_rect(frame.x + 32, frame.y + 104, frame.width - 64, 56,
                                 warm ? Color{102, 65, 63} : Color{18, 86, 91});
        surface::draw_text(frame.x + 54, frame.y + 128,
                           warm ? "CURRENT THEME: EMBER" : "CURRENT THEME: OCEAN",
                           {238, 245, 248}, 1);
        const std::size_t row_x = frame.x + 32;
        const std::size_t row_w = frame.width - 64;
        const Color row_fill{222, 233, 236};
        for (std::size_t i = 0; i < 3; ++i) fx::add(row_x, frame.y + 184 + i * 40, row_w, 36);
        surface::fill_pixel_rect(row_x, frame.y + 184, row_w, 36, row_fill);
        surface::fill_pixel_rect(row_x, frame.y + 224, row_w, 36, row_fill);
        surface::fill_pixel_rect(row_x, frame.y + 264, row_w, 36, row_fill);
        surface::draw_text(frame.x + 54, frame.y + 190, "1  OCEAN", INK, 2);
        surface::draw_text(frame.x + 54, frame.y + 230, "2  EMBER", INK, 2);
        surface::draw_text(frame.x + 54, frame.y + 270, "3  WI-FI", INK, 2);
        char status[64];
        std::size_t pos = 0;
        const char* text = wifi::manager().connected() ? "CONNECTED TO " : "NOT CONNECTED";
        for (std::size_t i = 0; text[i]; ++i) status[pos++] = text[i];
        if (wifi::manager().connected()) {
            for (std::size_t i = 0; wifi::manager().connected_ssid()[i] && pos < 60; ++i)
                status[pos++] = wifi::manager().connected_ssid()[i];
        }
        status[pos] = '\0';
        surface::draw_text(frame.x + 54, frame.y + 312, status, MUTED, 1);
        surface::draw_text(frame.x + 54, frame.y + 356,
                           "THE THEME APPLIES WHEN YOU RETURN TO THE DESKTOP", MUTED, 1);
        present_frame(frame);

        const UiEvent event = wait_ui_event();
        char choice = 0;
        if (event.is_click) {
            if (close_clicked(frame, event)) return;
            if (in_rect(event.x, event.y, row_x, frame.y + 184, row_w, 36)) choice = '1';
            else if (in_rect(event.x, event.y, row_x, frame.y + 224, row_w, 36)) choice = '2';
            else if (in_rect(event.x, event.y, row_x, frame.y + 264, row_w, 36)) choice = '3';
        } else {
            if (event.scancode == 0x01) return;
            auto character = input::scancode_to_ascii(event.scancode);
            if (!character) continue;
            choice = *character;
        }
        if (choice == '1') set_warm_theme(false);
        else if (choice == '2') set_warm_theme(true);
        else if (choice == '3') draw_wifi();
    }
}

} // namespace

// -- TERMINAL -------------------------------------------------------------
// Graphical front end for the ECMXS shell (legacy_shell). Runs the same
// command engine as the text-mode terminal, but inside an app frame: each
// command is one line of input, its output is appended to a scrolling
// buffer, and the prompt is "<computer>@shell~$".
// History kept for scrolling back: far more lines than fit on the screen.
constexpr std::size_t TERM_LINES = 200;
constexpr std::size_t TERM_COLS = 74;
char term_lines[TERM_LINES][TERM_COLS];
std::size_t term_head = 0;   // index of the next line to write
std::size_t term_used = 0;   // lines currently held (up to TERM_LINES)
bool term_app_open = false;  // lets Ctrl+Alt+T in the desktop loop know
// Scroll-back: how many screen rows the view is moved up from the bottom.
// term_draw() clamps it and records the geometry the click handler needs.
std::size_t term_back = 0;
std::size_t term_max_back = 0;   // largest useful term_back right now
std::size_t term_rows_total = 0; // screen rows of history, after wrapping
std::size_t term_rows_shown = 0; // history rows that fit above the prompt
constexpr std::size_t TERM_BAR_W = 12;
std::size_t term_view_skip = 0;     // wrapped rows above the first one showing
std::size_t term_view_columns = 1;  // characters per row at the last draw
// Text selected by dragging: from (row, column) A to B, rows counted from the
// top of the history as wrapped on screen.
bool term_sel_on = false;
std::size_t term_sel_ar = 0, term_sel_ac = 0, term_sel_br = 0, term_sel_bc = 0;
// The selection with its start before its end; false when nothing is selected.
bool term_sel_span(std::size_t& r0, std::size_t& c0, std::size_t& r1, std::size_t& c1) {
    if (!term_sel_on) return false;
    const bool a_first = term_sel_ar < term_sel_br || (term_sel_ar == term_sel_br && term_sel_ac <= term_sel_bc);
    r0 = a_first ? term_sel_ar : term_sel_br;  c0 = a_first ? term_sel_ac : term_sel_bc;
    r1 = a_first ? term_sel_br : term_sel_ar;  c1 = a_first ? term_sel_bc : term_sel_ac;
    return r0 != r1 || c0 != c1;
}

void term_push_line(const char* text) {
    // A command's output can contain embedded newlines (e.g. cat of a file
    // body); split it so every visual row is one buffer line.
    const char* start = text;
    while (*start) {
        const char* end = start;
        while (*end && *end != '\n' && static_cast<std::size_t>(end - start) < TERM_COLS - 1) ++end;
        char row[TERM_COLS];
        std::size_t n = 0;
        for (const char* p = start; p != end && n + 1 < TERM_COLS; ++p) row[n++] = *p;
        row[n] = '\0';
        for (std::size_t i = 0; i <= n; ++i) term_lines[term_head][i] = row[i];
        term_head = (term_head + 1) % TERM_LINES;
        if (term_used < TERM_LINES) ++term_used;
        if (*end == '\n') ++end;
        start = end;
    }
}
void term_clear() {
    for (std::size_t r = 0; r < TERM_LINES; ++r)
        for (std::size_t c = 0; c < TERM_COLS; ++c) term_lines[r][c] = '\0';
    term_head = 0;
    term_used = 0;
    term_sel_on = false;
}
// The output line shown on wrapped screen row `visual_row` (counted from the
// top of the history), or nullptr past the end.
const char* term_line_at(std::size_t visual_row) {
    std::size_t seen = 0;
    for (std::size_t r = 0; r < term_used; ++r) {
        const auto row = (term_head + TERM_LINES - term_used + r) % TERM_LINES;
        const auto len = text_length(term_lines[row]);
        const std::size_t rows_here = len ? (len + term_view_columns - 1) / term_view_columns : 1;
        if (visual_row < seen + rows_here) return term_lines[row];
        seen += rows_here;
    }
    return nullptr;
}

// Copies the dragged-over text (rows joined with new lines).
bool term_copy_selection() {
    std::size_t r0, c0, r1, c1;
    if (!term_sel_span(r0, c0, r1, c1)) return false;
    char buffer[clipboard::TEXT_CAPACITY];
    std::size_t n = 0, vr = 0;
    for (std::size_t r = 0; r < term_used; ++r) {
        const auto row = (term_head + TERM_LINES - term_used + r) % TERM_LINES;
        const auto len = text_length(term_lines[row]);
        for (std::size_t offset = 0; offset < len || offset == 0; offset += term_view_columns, ++vr) {
            if (vr < r0 || vr > r1) continue;
            const std::size_t seg = len - offset < term_view_columns ? len - offset : term_view_columns;
            std::size_t from = vr == r0 ? c0 : 0;
            std::size_t to = vr == r1 ? c1 : seg;
            if (to > seg) to = seg;
            if (vr > r0 && n + 1 < sizeof(buffer)) buffer[n++] = '\n';
            for (std::size_t i = from; i < to && n + 1 < sizeof(buffer); ++i) buffer[n++] = term_lines[row][offset + i];
        }
    }
    buffer[n] = '\0';
    return n > 0 && clipboard::set_text(buffer, n);
}

// Copies the most recent output (as many whole lines as fit the clipboard).
bool term_copy_output() {
    char buffer[clipboard::TEXT_CAPACITY];
    std::size_t count = 0, total = 0;
    for (std::size_t k = 0; k < term_used; ++k) {
        const auto row = (term_head + TERM_LINES - 1 - k) % TERM_LINES;
        const std::size_t need = text_length(term_lines[row]) + (count ? 1 : 0);
        if (total + need > clipboard::TEXT_CAPACITY - 1) break;
        total += need;
        ++count;
    }
    std::size_t n = 0;
    for (std::size_t j = count; j > 0; --j) {
        const auto row = (term_head + TERM_LINES - j) % TERM_LINES;
        if (n) buffer[n++] = '\n';
        for (std::size_t i = 0; term_lines[row][i] != '\0'; ++i) buffer[n++] = term_lines[row][i];
    }
    buffer[n] = '\0';
    return clipboard::set_text(buffer, n);
}

// Types the clipboard into the command line: text as it is (new lines become
// spaces), or the path of a copied file or folder.
void term_paste_into(char* input_text, std::size_t& input_len, std::size_t capacity) {
    const char* source = clipboard_as_text(false);
    for (std::size_t i = 0; source[i] != '\0' && input_len + 1 < capacity; ++i) {
        const char c = source[i] == '\n' ? ' ' : source[i];
        if (c >= 32 && c <= 126) input_text[input_len++] = c;
    }
    input_text[input_len] = '\0';
}

// Terminal text: 8x16 glyphs, so every character is TERM_ADV pixels wide.
constexpr std::size_t TERM_ADV = terminal_font::WIDTH;

void term_text(std::size_t x, std::size_t y, const char* text, Color color) {
    for (std::size_t i = 0; text[i] != '\0'; ++i) {
        const std::uint8_t* glyph = terminal_font::glyph(text[i]);
        for (std::size_t row = 0; row < terminal_font::HEIGHT; ++row) {
            const std::uint8_t bits = glyph[row];
            std::size_t col = 0;
            while (col < terminal_font::WIDTH) {          // one rectangle per run of lit pixels
                if (!(bits & (0x80u >> col))) { ++col; continue; }
                std::size_t run = 1;
                while (col + run < terminal_font::WIDTH && (bits & (0x80u >> (col + run)))) ++run;
                surface::fill_pixel_rect(x + i * TERM_ADV + col, y + row, run, 1, color);
                col += run;
            }
        }
    }
}

// The prompt in GNOME Terminal colours: user@host green, :path blue, $ plain.
void term_prompt_text(std::size_t x, std::size_t y, const char* prompt,
                      Color user_color, Color path_color, Color plain) {
    char part[TERM_COLS + 2];
    std::size_t start = 0, colon = 0, n = text_length(prompt);
    while (colon < n && prompt[colon] != ':') ++colon;
    auto piece = [&](std::size_t from, std::size_t to, Color color) {
        std::size_t k = 0;
        for (std::size_t i = from; i < to && k < sizeof(part) - 1; ++i) part[k++] = prompt[i];
        part[k] = '\0';
        term_text(x + from * TERM_ADV, y, part, color);
    };
    if (colon == n) { piece(0, n, user_color); return; }
    piece(start, colon, user_color);
    std::size_t dollar = colon;
    while (dollar < n && prompt[dollar] != '$') ++dollar;
    piece(colon, colon + 1, plain);
    piece(colon + 1, dollar, path_color);
    piece(dollar, n, plain);
}

void term_draw(const AppFrame& frame, const char* input_text,
               const char* prompt) {
    if (frame.width <= 48 || frame.height <= 100) return;
    const Color background{30, 30, 30};
    const Color foreground{238, 238, 236};
    const Color green{138, 226, 52};
    const Color blue{114, 159, 207};
    const std::size_t columns = (frame.width - 48) / TERM_ADV;
    const std::size_t rows = (frame.height - 100) / 16;
    if (!rows || !columns) return;
    surface::fill_pixel_rect(frame.x + 8, frame.y + 60,
                             frame.width - 16, frame.height - 68, background);
    std::size_t total = 0;
    for (std::size_t r = 0; r < term_used; ++r) {
        const auto row = (term_head + TERM_LINES - term_used + r) % TERM_LINES;
        const auto len = text_length(term_lines[row]);
        total += len ? (len + columns - 1) / columns : 1;
    }
    const std::size_t max_skip = total >= rows ? total - rows + 1 : 0;
    if (term_back > max_skip) term_back = max_skip;
    const std::size_t skip = max_skip - term_back;
    term_max_back = max_skip;
    term_rows_total = total;
    term_rows_shown = rows - 1;
    term_view_skip = skip;
    term_view_columns = columns;
    std::size_t seen = 0, y = frame.y + 76;
    for (std::size_t r = 0; r < term_used; ++r) {
        const auto row = (term_head + TERM_LINES - term_used + r) % TERM_LINES;
        const auto len = text_length(term_lines[row]);
        for (std::size_t offset = 0; offset < len || offset == 0; offset += columns) {
            if (seen++ < skip) continue;
            if (y >= frame.y + 76 + (rows - 1) * 16) break; // scrolled back: the prompt stays at the bottom
            char line[TERM_COLS] = {};
            for (std::size_t i = 0; i < columns && offset + i < len; ++i)
                line[i] = term_lines[row][offset + i];
            {
                // Selected characters get a highlight behind them.
                std::size_t r0, c0, r1, c1;
                const std::size_t vr = seen - 1;
                if (term_sel_span(r0, c0, r1, c1) && vr >= r0 && vr <= r1) {
                    const std::size_t seg = len - offset < columns ? len - offset : columns;
                    std::size_t from = vr == r0 ? c0 : 0;
                    std::size_t to = vr == r1 ? c1 : seg;
                    if (to > seg) to = seg;
                    if (from < to)
                        surface::fill_pixel_rect(frame.x + 24 + from * TERM_ADV, y,
                                                 (to - from) * TERM_ADV, 16, {52, 84, 132});
                }
            }
            term_text(frame.x + 24, y, line, foreground);
            y += 16;
        }
    }
    if (max_skip > 0) {
        // Scrollbar on the right edge, only while there is history to scroll.
        const std::size_t track_h = term_rows_shown * 16;
        const std::size_t bar_x = frame.x + frame.width - 16 - TERM_BAR_W;
        surface::fill_pixel_rect(bar_x, frame.y + 76, TERM_BAR_W, track_h, {38, 38, 38});
        surface::fill_pixel_rect(bar_x + 2,
            frame.y + 76 + scrollbar::thumb_offset(track_h, total, term_rows_shown, skip),
            TERM_BAR_W - 4, scrollbar::thumb_height(track_h, total, term_rows_shown),
            term_back ? green : Color{110, 110, 110});
    }

    // The prompt moves as output grows; replace its old hit region.
    fx::clear();
    if (frame.width >= 46) fx::add(frame.x + frame.width - 46, frame.y + 8, 40, 40);
    if (max_skip > 0) {                                        // the scrollbar track is clickable
        const std::size_t bar_x = frame.x + frame.width - 16 - TERM_BAR_W;
        const std::size_t track_h = term_rows_shown * 16;
        fx::add_shape(bar_x, frame.y + 76, TERM_BAR_W, track_h, fx::Shape::hand);
        fx::add_shape(bar_x + 2,                                // and the thumb can be dragged
            frame.y + 76 + scrollbar::thumb_offset(track_h, total, term_rows_shown, skip),
            TERM_BAR_W - 4, scrollbar::thumb_height(track_h, total, term_rows_shown),
            fx::Shape::grab);
    }
    const auto prompt_len = text_length(prompt);
    const auto input_len = text_length(input_text);
    if (prompt_len < columns) {
        term_prompt_text(frame.x + 24, y, prompt, green, blue, foreground);
        const auto room = columns - prompt_len;
        const auto offset = input_len >= room ? input_len - room + 1 : 0;
        const auto x = frame.x + 24 + prompt_len * TERM_ADV;
        fx::add_text(x, y, room * TERM_ADV, 16);
        term_text(x, y, input_text + offset, foreground);
        surface::fill_pixel_rect(x + (input_len - offset) * TERM_ADV, y, TERM_ADV, 16,
                                 {238, 238, 236});                   // block cursor
    } else {
        term_text(frame.x + 24, y, prompt + prompt_len - columns, green);
    }
    present_frame(frame);
}
void draw_terminal() {
    term_app_open = true;
    AppFrame frame = draw_frame("TERMINAL", "ECMXS - TYPE HLP FOR COMMANDS", true);
    term_clear();
    term_back = 0;
    term_push_line("Welcome to the Zanop Terminal");
    term_push_line("Zanop ECMXS does not come with any liability of any kind.");
    term_push_line("All guides are in the wiki of our GitHub Organization at");
    term_push_line("https://github.com/Zanop-Technologies/discussions/wiki");
    term_push_line("ECMXS is still experimental and may receive changes over time.");
    legacy_shell::init();
    legacy_shell::set_emit(term_push_line);

    char input_text[TERM_COLS] = {};
    std::size_t input_len = 0;
    char prompt[40];
    auto make_prompt = [&]() {
        std::size_t p = 0;
        const char* name = legacy_shell::computer_name();
        while (*name && p < sizeof(prompt) - 1) prompt[p++] = *name++;
        const char* mid = "@zanop:~$ ";
        for (std::size_t i = 0; mid[i] && p < sizeof(prompt) - 1; ++i) prompt[p++] = mid[i];
        prompt[p] = '\0';
    };
    make_prompt();
    term_draw(frame, "", prompt);

    while (true) {
        const std::uint8_t scancode = input::read_scancode();
        if (scancode == 0x01 || is_close_click(frame, scancode)) break; // ESC or close square
        if (scancode == input::SC_REDRAW) {              // the window moved or changed size
            frame = draw_frame("TERMINAL", "ECMXS - TYPE HLP FOR COMMANDS", true);
            term_draw(frame, input_text, prompt);
            continue;
        }
        // Scroll back through the output: mouse wheel (3 rows), Up/Down arrows
        // (1 row), or a click on the scrollbar. Typing returns to the bottom.
        if (scancode == input::SC_WHEEL_UP || scancode == input::SC_WHEEL_DOWN) {
            if (scancode == input::SC_WHEEL_UP) term_back += 3;
            else term_back = term_back > 3 ? term_back - 3 : 0;
            term_draw(frame, input_text, prompt);
            continue;
        }
        if (scancode == input::SC_MOUSE_CLICK) {
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            const std::size_t bar_x = frame.x + frame.width - 16 - TERM_BAR_W;
            const std::size_t track_h = term_rows_shown * 16;
            if (term_max_back > 0 && !pointer::thumb_drag.active &&
                in_rect(cx, cy, bar_x, frame.y + 76, TERM_BAR_W, track_h) &&
                scrollbar::thumb_hit(cy, static_cast<int>(frame.y + 76), track_h,
                                     term_rows_total, term_rows_shown, term_view_skip)) {
                // A press on the thumb grabs it; it moves with the pointer, not under it.
                pointer::begin_thumb_drag(static_cast<int>(bar_x + TERM_BAR_W / 2),
                    static_cast<int>(frame.y + 76), track_h,
                    scrollbar::thumb_grab(cy, static_cast<int>(frame.y + 76), track_h,
                                          term_rows_total, term_rows_shown, term_view_skip));
            } else if (term_max_back > 0 && in_rect(cx, cy, bar_x, frame.y + 76, TERM_BAR_W, track_h)) {
                const std::size_t skip = scrollbar::first_for_click(
                    track_h, term_rows_total, term_rows_shown,
                    static_cast<std::size_t>(cy) - (frame.y + 76));
                term_back = term_max_back - (skip > term_max_back ? term_max_back : skip);
                term_draw(frame, input_text, prompt);
            } else if (cx >= static_cast<int>(frame.x + 8) && cx < static_cast<int>(bar_x) &&
                       cy >= static_cast<int>(frame.y + 76) &&
                       cy < static_cast<int>(frame.y + 76 + term_rows_shown * 16)) {
                // Press in the output: dragging selects text.
                const std::size_t adv = TERM_ADV;
                auto pointer_row = [&]() {
                    const int rel = pointer::cursor_y - static_cast<int>(frame.y + 76);
                    std::size_t r = rel <= 0 ? 0 : static_cast<std::size_t>(rel) / 16;
                    if (r + 1 > term_rows_shown) r = term_rows_shown ? term_rows_shown - 1 : 0;
                    return term_view_skip + r;
                };
                auto pointer_col = [&]() {
                    const int rel = pointer::cursor_x - static_cast<int>(frame.x + 24);
                    std::size_t c = rel <= 0 ? 0 : (static_cast<std::size_t>(rel) + adv / 2) / adv;
                    return c > term_view_columns ? term_view_columns : c;
                };
                term_sel_ar = term_sel_br = pointer_row();
                term_sel_ac = term_sel_bc = pointer_col();
                term_sel_on = true;
                unsigned tick = 0;
                while (pointer::left_down) {
                    (void)input::try_read_scancode();
                    const int top = static_cast<int>(frame.y + 76);
                    const int bottom = top + static_cast<int>(term_rows_shown * 16);
                    if (pointer::cursor_y < top && term_back < term_max_back && ++tick % 30000 == 0) {
                        ++term_back; term_draw(frame, input_text, prompt); continue;
                    }
                    if (pointer::cursor_y > bottom && term_back > 0 && ++tick % 30000 == 0) {
                        --term_back; term_draw(frame, input_text, prompt); continue;
                    }
                    const std::size_t r = pointer_row(), c = pointer_col();
                    if (r != term_sel_br || c != term_sel_bc) {
                        term_sel_br = r; term_sel_bc = c;
                        term_draw(frame, input_text, prompt);
                    }
                }
                std::size_t r0, c0, r1, c1;
                if (!term_sel_span(r0, c0, r1, c1)) term_sel_on = false;
                term_draw(frame, input_text, prompt);
            } else if (term_sel_on) {
                term_sel_on = false;
                term_draw(frame, input_text, prompt);
            }
            continue;
        }
        if (scancode == input::SC_MOUSE_RIGHT) {
            // Right-click: copy the line under the pointer, the latest output or
            // the command being typed; paste into the command line; clear.
            enum { T_SEL, T_LINE, T_OUTPUT, T_INPUT, T_PASTE, T_CLEAR };
            const int cx = input::last_click_x();
            const int cy = input::last_click_y();
            const char* line = nullptr;
            if (cy >= static_cast<int>(frame.y + 76) &&
                (static_cast<std::size_t>(cy) - (frame.y + 76)) / 16 < term_rows_shown) {
                line = term_line_at(term_view_skip + (static_cast<std::size_t>(cy) - (frame.y + 76)) / 16);
            }
            const char* labels[6];
            int actions[6];
            std::size_t n = 0;
            { std::size_t a, b, c, d; if (term_sel_span(a, b, c, d)) { labels[n] = "COPY SELECTION"; actions[n++] = T_SEL; } }
            if (line && line[0]) { labels[n] = "COPY LINE"; actions[n++] = T_LINE; }
            if (term_used > 0) { labels[n] = "COPY OUTPUT"; actions[n++] = T_OUTPUT; }
            if (input_len > 0) { labels[n] = "COPY COMMAND"; actions[n++] = T_INPUT; }
            labels[n] = clipboard::has_contents() ? "PASTE" : "~PASTE"; actions[n++] = T_PASTE;
            labels[n] = "CLEAR SCREEN"; actions[n++] = T_CLEAR;
            const int choice = context_menu(cx, cy, labels, n);
            if (choice >= 0) {
                if (actions[choice] == T_SEL) term_copy_selection();
                else if (actions[choice] == T_LINE) clipboard::set_text(line, text_length(line));
                else if (actions[choice] == T_OUTPUT) term_copy_output();
                else if (actions[choice] == T_INPUT) clipboard::set_text(input_text, input_len);
                else if (actions[choice] == T_CLEAR) { term_clear(); term_back = 0; }
                else {
                    // Text is typed in as it is (new lines become spaces); a copied
                    // file or folder pastes its path.
                    term_sel_on = false;
                    term_paste_into(input_text, input_len, sizeof(input_text));
                    term_back = 0;
                }
            }
            term_draw(frame, input_text, prompt);
            continue;
        }
        if (auto arrow = input::decode_arrow_key(scancode)) {
            if (*arrow == input::ArrowKey::Up) ++term_back;
            else if (*arrow == input::ArrowKey::Down && term_back > 0) --term_back;
            else continue;
            term_draw(frame, input_text, prompt);
            continue;
        }
        auto character = input::scancode_to_ascii(scancode);
        if (!character) continue;
        if (*character == input::KEY_COPY || *character == input::KEY_CUT || *character == input::KEY_PASTE) {
            // Ctrl+C copies the command being typed (or the latest output when
            // there is none); Ctrl+X cuts the command; Ctrl+V pastes into it.
            std::size_t sa, sb, sc, sd;
            if (*character != input::KEY_PASTE && term_sel_span(sa, sb, sc, sd)) {
                term_copy_selection();          // a selection is what gets copied
                term_draw(frame, input_text, prompt);
                continue;
            }
            term_sel_on = false;
            if (*character == input::KEY_PASTE) term_paste_into(input_text, input_len, sizeof(input_text));
            else {
                if (input_len > 0) clipboard::set_text(input_text, input_len);
                else if (*character == input::KEY_COPY) term_copy_output();
                if (*character == input::KEY_CUT) { for (std::size_t i = 0; i <= input_len; ++i) input_text[i] = '\0'; input_len = 0; }
            }
            term_back = 0;
            term_draw(frame, input_text, prompt);
            continue;
        }
        if (*character == input::KEY_SELECT_ALL) {
            term_sel_ar = 0; term_sel_ac = 0;
            term_sel_br = term_rows_total ? term_rows_total - 1 : 0; term_sel_bc = term_view_columns;
            term_sel_on = true;
            term_draw(frame, input_text, prompt);
            continue;
        }
        if (term_sel_on) term_sel_on = false;
        if (term_back != 0) {            // any typing jumps back to the bottom
            term_back = 0;
            term_draw(frame, input_text, prompt);
        }
        if (*character == '\b' || *character == 127) {
            if (input_len) {
                --input_len;
                input_text[input_len] = '\0';
                term_draw(frame, input_text, prompt);
            }
            continue;
        }
        if (*character == '\n' || *character == '\r') {
            if (input_len) {
                char echoed[TERM_COLS * 2];
                std::size_t e = 0;
                for (std::size_t i = 0; prompt[i] && e < sizeof(echoed) - 1; ++i) echoed[e++] = prompt[i];
                for (std::size_t i = 0; input_text[i] && e < sizeof(echoed) - 1; ++i) echoed[e++] = input_text[i];
                echoed[e] = '\0';
                term_push_line(echoed);
                legacy_shell::run_command(input_text);
                if (login_screen::relogin_requested()) break;
                for (std::size_t i = 0; i <= input_len; ++i) input_text[i] = '\0';
                input_len = 0;
            }
            make_prompt();
            term_draw(frame, input_text, prompt);
            continue;
        }
        if (*character >= 32 && *character <= 126 &&
            input_len + 1 < sizeof(input_text)) {
            input_text[input_len++] = *character;
            input_text[input_len] = '\0';
            term_draw(frame, input_text, prompt);
        }
    }
    legacy_shell::set_emit(nullptr);
    term_app_open = false;
}

// About box, opened from SYSTEM > ABOUT.
void draw_about() {
    while (true) {
        AppFrame frame = draw_frame("ABOUT", "ZANOP DESKTOP OS");
        surface::draw_text(frame.x + 40, frame.y + 130, "ZANOP DESKTOP OS", {12, 24, 36}, 2);
        surface::draw_text(frame.x + 40, frame.y + 170, "BUILD CHICAGO (C++)", MUTED, 1);
        surface::draw_text(frame.x + 40, frame.y + 196, "SETTINGS HOLDS THE THEME AND WI-FI.", MUTED, 1);
        present_frame(frame);
        std::uint8_t code = read_press();
        if (code == 0x01 || is_close_click(frame, code)) return;
    }
}

// -- SOLITAIRE (Klondike, draw-three simplified to draw-one) ----------------

struct Card {
    std::uint8_t suit;    // 0 spades, 1 hearts, 2 clubs, 3 diamonds
    std::uint8_t rank;    // 1..13 (A..K)
    bool face_up;
};

constexpr int SOL_TABLEAU = 7;
constexpr int SOL_FOUNDATIONS = 4;
constexpr int SOL_DECK = 52;
constexpr int SOL_MAX_PILE = 19;   // worst case tableau length (6 hidden + 13 run)

struct SolState {
    Card deck[SOL_DECK];
    Card stock[SOL_DECK];   int stock_top;    // index of the last card in stock, -1 empty
    Card waste[SOL_DECK];   int waste_top;
    Card foundation[SOL_FOUNDATIONS][13]; int foundation_count[SOL_FOUNDATIONS];
    Card tableau[SOL_TABLEAU][SOL_MAX_PILE]; int tableau_count[SOL_TABLEAU];
    int selected;           // what a click picked: -1 none
    char selected_from;     // 'w' waste, 't' tableau
    int selected_col;
    int selected_index;     // tableau: index of first card of the moving run
    unsigned moves;
    bool won;
};

// xorshift: no libc rand() in a freestanding build.
std::uint32_t sol_rng_state = 0x2A5F31C1u;
std::uint32_t sol_rand() {
    sol_rng_state ^= sol_rng_state << 13;
    sol_rng_state ^= sol_rng_state >> 17;
    sol_rng_state ^= sol_rng_state << 5;
    return sol_rng_state;
}

void sol_new_game(SolState& s) {
    int index = 0;
    for (int suit = 0; suit < 4; ++suit)
        for (int rank = 1; rank <= 13; ++rank)
            s.deck[index++] = Card{static_cast<std::uint8_t>(suit),
                                   static_cast<std::uint8_t>(rank), false};
    for (int i = SOL_DECK - 1; i > 0; --i) {          // Fisher-Yates
        const int j = static_cast<int>(sol_rand() % static_cast<unsigned>(i + 1));
        const Card tmp = s.deck[i]; s.deck[i] = s.deck[j]; s.deck[j] = tmp;
    }
    // Deal the tableau: column c gets c+1 cards, the last one face up.
    int cursor = 0;
    for (int col = 0; col < SOL_TABLEAU; ++col) {
        for (int row = 0; row <= col; ++row) {
            s.tableau[col][row] = s.deck[cursor];
            s.tableau[col][row].face_up = row == col;
            ++cursor;
        }
        s.tableau_count[col] = col + 1;
    }
    s.stock_top = -1;
    for (; cursor < SOL_DECK; ++cursor) s.stock[++s.stock_top] = s.deck[cursor];
    s.waste_top = -1;
    for (int f = 0; f < SOL_FOUNDATIONS; ++f) s.foundation_count[f] = 0;
    s.selected = -1;
    s.selected_from = 0;
    s.selected_col = -1;
    s.selected_index = -1;
    s.moves = 0;
    s.won = false;
}

// Card face colours: spades/clubs ink, hearts/diamonds coral-red.
Color sol_card_color(const Card& card) {
    return (card.suit == 1 || card.suit == 3) ? Color{196, 62, 58} : Color{29, 48, 58};
}
// (rank/suit text helpers retained for the status line and About text; the
// card faces themselves are blitted bitmaps now -- see sol_draw_card.)
const char* sol_rank_text(std::uint8_t rank) {
    static const char* names[] = {"A", "2", "3", "4", "5", "6", "7", "8",
                                  "9", "10", "J", "Q", "K"};
    return names[rank - 1];
}
char sol_suit_glyph(std::uint8_t suit) {
    // The compositor's fonts lack real suit glyphs, so each suit gets a letter
    // mark that is unambiguous together with the card colour.
    return suit == 0 ? 'S' : suit == 1 ? 'H' : suit == 2 ? 'C' : 'D';
}

void sol_draw_card(std::size_t x, std::size_t y, const Card& card, bool highlighted) {
    const std::size_t w = cards::CARD_W, h = cards::CARD_H;
    surface::fill_pixel_rect(x + 2, y + 3, w, h, {180, 190, 198});   // drop shadow
    if (!card.face_up) {                      // card back: teal lattice art
        surface::draw_rgb_bitmap(x, y, w, h, cards::CARD_BACK_RGB);
        return;
    }
    // Faces carry baked-in suit/rank artwork (CC0, assets/cards/*.svg), so a
    // face-up card is a straight blit of its deck-index bitmap.
    const std::size_t index = card.suit * 13u + static_cast<unsigned>(card.rank) - 1u;
    surface::draw_rgb_bitmap(x, y, w, h, cards::CARD_FACE_RGB[index]);
    if (highlighted) {
        // Selection glow: 2px gold border drawn over the blitted face.
        surface::fill_pixel_rect(x, y, w, 2, {236, 174, 92});
        surface::fill_pixel_rect(x, y + h - 2, w, 2, {236, 174, 92});
        surface::fill_pixel_rect(x, y, 2, h, {236, 174, 92});
        surface::fill_pixel_rect(x + w - 2, y, 2, h, {236, 174, 92});
    }
}

void sol_draw_empty(std::size_t x, std::size_t y) {
    surface::draw_rgb_bitmap(x, y, cards::CARD_W, cards::CARD_H, cards::CARD_EMPTY_RGB);
}

// Can `card` legally sit on top of foundation `f`? (same suit, next rank up;
// an empty foundation only takes an ace)
bool sol_foundation_ok(const SolState& s, int f, const Card& card) {
    const int count = s.foundation_count[f];
    if (count == 0) return card.rank == 1;
    const Card& top = s.foundation[f][count - 1];
    return top.suit == card.suit && card.rank == top.rank + 1;
}

// Can `card` legally drop on the current top of tableau column `col`?
bool sol_tableau_ok(const SolState& s, int col, const Card& card) {
    const int count = s.tableau_count[col];
    if (count == 0) return card.rank == 13;   // only kings start an empty column
    const Card& top = s.tableau[col][count - 1];
    if (!top.face_up) return false;
    const bool card_red = card.suit == 1 || card.suit == 3;
    const bool top_red = top.suit == 1 || top.suit == 3;
    return card_red != top_red && card.rank == top.rank - 1;
}

void sol_check_win(SolState& s) {
    for (int f = 0; f < SOL_FOUNDATIONS; ++f)
        if (s.foundation_count[f] != 13) return;
    s.won = true;
}

void draw_solitaire() {
    static SolState s;                          // the game lives while the app is open
    sol_new_game(s);

    AppFrame frame = draw_frame("SOLITAIRE", "CLICK A CARD THEN ITS TARGET - N NEW DEAL");
    constexpr std::size_t CARD_W = 56, CARD_H = 78;
    constexpr std::size_t GAP = 10;

    std::size_t stock_x = 0, waste_x = 0, found_x[4] = {}, tab_x[SOL_TABLEAU] = {};
    std::size_t top_y = 0, tab_y = 0;
    auto layout = [&]() {
        stock_x = frame.x + 24;
        waste_x = stock_x + CARD_W + GAP;
        top_y = frame.y + 100;
        for (int f = 0; f < SOL_FOUNDATIONS; ++f)
            found_x[f] = frame.x + frame.width - 24 - (SOL_FOUNDATIONS - f) * (CARD_W + GAP) + GAP;
        tab_y = top_y + CARD_H + 22;
        for (int col = 0; col < SOL_TABLEAU; ++col)
            tab_x[col] = frame.x + 24 + col * (CARD_W + 12);
    };
    layout();

    auto repaint = [&]() {
        // Stock (shows a card back while cards remain) and waste (top 3 fanned).
        if (s.stock_top >= 0) {
            Card back{}; back.face_up = false;
            sol_draw_card(stock_x, top_y, back, false);
        } else {
            sol_draw_empty(stock_x, top_y);
        }
        for (int k = 0; k < 3; ++k) {
            const int index = s.waste_top - 2 + k;
            if (index >= 0)
                sol_draw_card(waste_x + k * 14, top_y, s.waste[index],
                              s.selected_from == 'w' && index == s.waste_top);
            else
                sol_draw_empty(waste_x + k * 14, top_y);
        }
        for (int f = 0; f < SOL_FOUNDATIONS; ++f) {
            const int count = s.foundation_count[f];
            if (count == 0) sol_draw_empty(found_x[f], top_y);
            else sol_draw_card(found_x[f], top_y, s.foundation[f][count - 1], false);
        }
        for (int col = 0; col < SOL_TABLEAU; ++col) {
            std::size_t y = tab_y;
            for (int i = 0; i < s.tableau_count[col]; ++i) {
                const Card& card = s.tableau[col][i];
                sol_draw_card(tab_x[col], y, card,
                              s.selected_from == 't' && s.selected_col == col && i >= s.selected_index);
                y += card.face_up ? 22 : 8;
            }
            if (s.tableau_count[col] == 0) sol_draw_empty(tab_x[col], tab_y);
        }
        char moves_label[24] = "MOVES ";
        draw_integer(static_cast<int>(s.moves), moves_label + 6, sizeof(moves_label) - 6);
        surface::fill_pixel_rect(frame.x + 24, frame.y + frame.height - 48, 150, 20, PANEL);
        surface::draw_text(frame.x + 24, frame.y + frame.height - 48, moves_label, MUTED, 1);
        pointer::present();
    };

    // Hit-test helpers, shared by the click handler.
    auto hit_top = [&](int x, int y, std::size_t px) {
        return x >= static_cast<int>(px) && x < static_cast<int>(px + CARD_W) &&
               y >= static_cast<int>(top_y) && y < static_cast<int>(top_y + CARD_H);
    };
    auto tableau_row = [&](int col, int y) {
        // Which card of the column was clicked (the deepest face-up one wins).
        int found = -1;
        std::size_t cy = tab_y;
        for (int i = 0; i < s.tableau_count[col]; ++i) {
            const std::size_t step = s.tableau[col][i].face_up ? 22u : 8u;
            if (y >= static_cast<int>(cy) && y < static_cast<int>(cy + CARD_H)) found = i;
            cy += step;
        }
        return found;
    };

    auto draw_win = [&]() {
        surface::fill_pixel_rect(frame.x + 40, frame.y + 150, frame.width - 80, 90, DARK);
        surface::draw_text(frame.x + 88, frame.y + 176, "YOU WIN!", {238, 245, 248}, 3);
        surface::draw_text(frame.x + 96, frame.y + 212, "PRESS N FOR A NEW DEAL", TEAL, 1);
        pointer::present();
    };

    auto auto_move_to_foundation = [&]() {
        bool moved = true;
        while (moved && !s.won) {
            moved = false;
            // Waste top first, then tableau tops -- cheap greediness keeps the
            // aces/twos flowing without the player grinding every card across.
            if (s.waste_top >= 0) {
                const Card& card = s.waste[s.waste_top];
                for (int f = 0; f < SOL_FOUNDATIONS; ++f)
                    if (sol_foundation_ok(s, f, card)) {
                        s.foundation[f][s.foundation_count[f]++] = card;
                        --s.waste_top;
                        moved = true;
                        break;
                    }
            }
            for (int col = 0; col < SOL_TABLEAU && !moved; ++col) {
                const int count = s.tableau_count[col];
                if (count == 0) continue;
                const Card& card = s.tableau[col][count - 1];
                if (!card.face_up) continue;
                for (int f = 0; f < SOL_FOUNDATIONS; ++f)
                    if (sol_foundation_ok(s, f, card)) {
                        s.foundation[f][s.foundation_count[f]++] = card;
                        --s.tableau_count[col];
                        if (s.tableau_count[col] > 0)
                            s.tableau[col][s.tableau_count[col] - 1].face_up = true;
                        moved = true;
                        break;
                    }
            }
        }
        sol_check_win(s);
    };

    repaint();
    while (true) {
        auto code = wait_for_input(1000000);
        if (code && (*code == 0x01 || is_close_click(frame, *code))) return;
        if (code && *code == input::SC_REDRAW) {
            frame = draw_frame("SOLITAIRE", "CLICK A CARD THEN ITS TARGET - N NEW DEAL");
            layout();
            repaint();
            continue;
        }
        if (!code) continue;

        const char ascii = input::scancode_to_ascii(*code).value_or(0);
        if (ascii == 'n' || ascii == 'N') {
            sol_new_game(s);
            frame = draw_frame("SOLITAIRE", "CLICK A CARD THEN ITS TARGET - N NEW DEAL");
            layout();
            repaint();
            continue;
        }
        if (s.won) { draw_win(); continue; }
        if (*code != input::SC_MOUSE_CLICK) continue;
        const int cx = input::last_click_x();
        const int cy = input::last_click_y();

        // 1) Stock: flip one card to the waste (clicking the empty stock re-deals it).
        if (hit_top(cx, cy, stock_x)) {
            if (s.stock_top < 0) {
                for (int i = s.waste_top; i >= 0; --i) s.stock[++s.stock_top] = s.waste[i];
                s.waste_top = -1;
            } else {
                s.waste[++s.waste_top] = s.stock[s.stock_top--];
                s.waste[s.waste_top].face_up = true;
            }
            s.selected = -1; s.selected_from = 0;
            ++s.moves;
            repaint();
            continue;
        }

        // 2) Second click: try to move the current selection onto a pile.
        if (s.selected >= 0) {
            bool acted = false;
            for (int f = 0; f < SOL_FOUNDATIONS && !acted; ++f) {
                if (!hit_top(cx, cy, found_x[f])) continue;
                if (s.selected_from == 'w' && s.waste_top >= 0) {
                    const Card& card = s.waste[s.waste_top];
                    if (sol_foundation_ok(s, f, card)) {
                        s.foundation[f][s.foundation_count[f]++] = card;
                        --s.waste_top;
                        acted = true;
                    }
                } else if (s.selected_from == 't') {
                    const int count = s.tableau_count[s.selected_col];
                    // Only a single top card may jump to a foundation.
                    if (s.selected_index == count - 1) {
                        const Card& card = s.tableau[s.selected_col][count - 1];
                        if (sol_foundation_ok(s, f, card)) {
                            s.foundation[f][s.foundation_count[f]++] = card;
                            --s.tableau_count[s.selected_col];
                            if (s.tableau_count[s.selected_col] > 0)
                                s.tableau[s.selected_col][s.tableau_count[s.selected_col] - 1].face_up = true;
                            acted = true;
                        }
                    }
                }
                break;
            }
            for (int col = 0; col < SOL_TABLEAU && !acted; ++col) {
                if (tableau_row(col, cy) >= 0 ||
                    (s.tableau_count[col] == 0 &&
                     cx >= static_cast<int>(tab_x[col]) && cx < static_cast<int>(tab_x[col] + CARD_W) &&
                     cy >= static_cast<int>(tab_y) && cy < static_cast<int>(tab_y + CARD_H))) {
                    if (s.selected_from == 'w' && s.waste_top >= 0) {
                        const Card& card = s.waste[s.waste_top];
                        if (sol_tableau_ok(s, col, card)) {
                            s.tableau[col][s.tableau_count[col]++] = card;
                            --s.waste_top;
                            acted = true;
                        }
                    } else if (s.selected_from == 't' && col != s.selected_col) {
                        const int from = s.selected_col;
                        const int run = s.tableau_count[from] - s.selected_index;
                        // The run must already be a valid descending alternating
                        // sequence (the game keeps it valid, but check anyway).
                        const Card& first = s.tableau[from][s.selected_index];
                        if (run > 0 && sol_tableau_ok(s, col, first)) {
                            for (int i = 0; i < run; ++i)
                                s.tableau[col][s.tableau_count[col]++] = s.tableau[from][s.selected_index + i];
                            s.tableau_count[from] = s.selected_index;
                            if (s.tableau_count[from] > 0)
                                s.tableau[from][s.tableau_count[from] - 1].face_up = true;
                            acted = true;
                        }
                    }
                    break;
                }
            }
            if (acted) {
                ++s.moves;
                auto_move_to_foundation();
            }
            s.selected = -1; s.selected_from = 0;
            repaint();
            if (s.won) draw_win();
            continue;
        }

        // 3) First click: pick up the waste top or a face-up tableau run.
        if (s.waste_top >= 0 && hit_top(cx, cy, waste_x + 28)) {   // topmost fan card
            s.selected = s.waste_top; s.selected_from = 'w';
            repaint();
            continue;
        }
        bool picked = false;
        for (int col = 0; col < SOL_TABLEAU && !picked; ++col) {
            if (cx < static_cast<int>(tab_x[col]) || cx >= static_cast<int>(tab_x[col] + CARD_W)) continue;
            const int row = tableau_row(col, cy);
            if (row < 0) continue;
            if (s.tableau[col][row].face_up) {
                s.selected = row; s.selected_from = 't';
                s.selected_col = col; s.selected_index = row;
                picked = true;
                repaint();
            }
            break;
        }
        if (picked) continue;
    }
}
// -- end solitaire -----------------------------------------------------------

// -- windows: apps that stay open (see windows.hpp) -------------------------------
namespace {

const char* const APP_NAMES[] = {"wifi", "about", "clock", "calc", "notes",
                                 "files", "settings", "snake", "solitaire", "terminal"};

// The one name for an app however it was launched ("notes", "n"...), or nullptr.
const char* canonical_app(const char* n) {
    int index = -1;
    if (n[0] == 'w') index = 0;
    else if (n[0] == 'a') index = 1;
    else if (n[0] == 'c' && n[1] == 'l') index = 2;
    else if (n[0] == 'c') index = 3;
    else if (n[0] == 'n') index = 4;
    else if (n[0] == 'f') index = 5;
    else if (n[0] == 's' && n[1] == 'e') index = 6;
    else if (n[0] == 's' && n[1] == 'o') index = 8;
    else if (n[0] == 's') index = 7;
    else if (n[0] == 't') index = 9;
    return index < 0 ? nullptr : APP_NAMES[index];
}

// What a minimised window leaves behind: its pixels (the window and its shadow)
// and the clickable areas it had, so showing it again needs no redraw from the
// app -- which, waiting for a key, would not redraw until one arrived.
constexpr std::size_t SNAP_PIXELS = 650 * 452;
struct SavedWindow {
    int x, y, w, h;
    bool valid;
    std::size_t hot_count;
    fx::Rect hot[fx::MAX_HOT];
};
std::uint32_t g_snapshot[wm::MAX_WINDOWS][SNAP_PIXELS];
SavedWindow g_saved[wm::MAX_WINDOWS];
void (*g_paint_desktop)(bool present) = nullptr;
const char* g_launch_after_minimise = nullptr;   // app to start once the window is out of the way

void save_window(int slot) {
    SavedWindow& saved = g_saved[slot];
    const wm::Frame f = wm::slots[slot].frame;
    const int sw = static_cast<int>(surface::pixel_width());
    const int sh = static_cast<int>(surface::pixel_height());
    const int x0 = f.x < 0 ? 0 : f.x, y0 = f.y < 0 ? 0 : f.y;                 // only what is on the screen
    const int x1 = f.x + f.w + 10 > sw ? sw : f.x + f.w + 10;                 // the shadow reaches 10px out
    const int y1 = f.y + f.h + 11 > sh ? sh : f.y + f.h + 11;
    saved.x = x0;
    saved.y = y0;
    saved.w = x1 - x0;
    saved.h = y1 - y0;
    saved.valid = f.w > 0 && saved.w > 0 && saved.h > 0 &&
                  static_cast<std::size_t>(saved.w) * static_cast<std::size_t>(saved.h) <= SNAP_PIXELS;
    if (saved.valid)
        surface::read_pixels(static_cast<std::size_t>(saved.x), static_cast<std::size_t>(saved.y),
                             static_cast<std::size_t>(saved.w), static_cast<std::size_t>(saved.h),
                             g_snapshot[slot], static_cast<std::size_t>(saved.w));
    saved.hot_count = fx::hot_count;
    for (std::size_t i = 0; i < fx::hot_count; ++i) saved.hot[i] = fx::hot[i];
}

// Draws the saved picture of a window with its top-left corner at (px, py),
// clipped to the screen.
void blit_snapshot(int slot, int px, int py) {
    const SavedWindow& saved = g_saved[slot];
    const int sw = static_cast<int>(surface::pixel_width());
    const int sh = static_cast<int>(surface::pixel_height());
    const int x0 = px < 0 ? 0 : px, y0 = py < 0 ? 0 : py;
    const int x1 = px + saved.w > sw ? sw : px + saved.w;
    const int y1 = py + saved.h > sh ? sh : py + saved.h;
    if (x1 <= x0 || y1 <= y0) return;
    surface::write_pixels(static_cast<std::size_t>(x0), static_cast<std::size_t>(y0),
                          static_cast<std::size_t>(x1 - x0), static_cast<std::size_t>(y1 - y0),
                          g_snapshot[slot] + static_cast<std::size_t>(y0 - py) * static_cast<std::size_t>(saved.w) +
                              static_cast<std::size_t>(x0 - px),
                          static_cast<std::size_t>(saved.w));
}

// Puts a minimised window back on screen exactly as it was left.
void restore_window(int slot) {
    const SavedWindow& saved = g_saved[slot];
    if (g_paint_desktop) g_paint_desktop(false);                // wipes whatever window was showing
    if (saved.valid) blit_snapshot(slot, saved.x, saved.y);
    fx::hot_count = saved.hot_count;
    for (std::size_t i = 0; i < saved.hot_count; ++i) fx::hot[i] = saved.hot[i];
    pointer::present();
    if (!saved.valid) input::request_redraw();                  // too big to keep: the app redraws itself
}

// Runs on the app's own stack: hides the window, then waits to be shown again.
void minimise_current(int target) {
    save_window(wm::cur);
    wm::minimise(target);
}

// Dragging the title bar: the window follows the pointer (a picture of it is
// moved over the repainted desktop), then the app redraws itself in the new place.
// Clicking the title bar twice quickly maximises or restores instead.
unsigned long long g_last_title_click = 0;

// The desktop without the window, kept while one is dragged so each step only
// repairs and redraws the two window-sized patches that changed, instead of
// repainting the whole desktop and copying the whole screen.
constexpr std::size_t DRAG_BG_PIXELS = 1600 * 900;
std::uint32_t g_drag_bg[DRAG_BG_PIXELS];

// Puts the saved desktop back over a patch of the screen.
void restore_background(int x, int y, int w, int h) {
    const int sw = static_cast<int>(surface::pixel_width());
    const int sh = static_cast<int>(surface::pixel_height());
    const int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    const int x1 = x + w > sw ? sw : x + w, y1 = y + h > sh ? sh : y + h;
    if (x1 <= x0 || y1 <= y0) return;
    surface::write_pixels(static_cast<std::size_t>(x0), static_cast<std::size_t>(y0),
                          static_cast<std::size_t>(x1 - x0), static_cast<std::size_t>(y1 - y0),
                          g_drag_bg + static_cast<std::size_t>(y0) * static_cast<std::size_t>(sw) + x0,
                          static_cast<std::size_t>(sw));
}

// Only the part of the window's old place that the window no longer covers
// needs the desktop back; the rest is painted over by the window itself.
void restore_exposed(int ox, int oy, int nx, int ny, int w, int h) {
    const int ax = ox > nx ? ox : nx, ay = oy > ny ? oy : ny;
    const int bx = (ox < nx ? ox : nx) + w, by = (oy < ny ? oy : ny) + h;
    if (ax >= bx || ay >= by) { restore_background(ox, oy, w, h); return; }   // no overlap
    if (ny > oy) restore_background(ox, oy, w, ny - oy);
    else if (ny < oy) restore_background(ox, ny + h, w, oy - ny);
    const int rows = h - (oy > ny ? oy - ny : ny - oy);
    if (nx > ox) restore_background(ox, ay, nx - ox, rows);
    else if (nx < ox) restore_background(nx + w, ay, ox - nx, rows);
}

// While a window is dragged or resized the clickable areas of the app under
// the pointer are stale, and hovering over them fades highlights in and out
// (each fade waits a few milliseconds), which made every move slow. They are
// switched off until the app redraws itself.
void freeze_highlights() {
    fx::hot_count = 0;
    fx::cur = -1;
}

void thaw_highlights(const SavedWindow& saved) {
    fx::hot_count = saved.hot_count;
    for (std::size_t i = 0; i < saved.hot_count; ++i) fx::hot[i] = saved.hot[i];
}

// The window's outline, 3 pixels wide, on the cached screen.
void draw_outline(const wm::Frame& r) {
    const surface::Color teal{83, 220, 206};
    // each edge is a rectangle; the parts past the screen edge are cut off
    const wm::Frame edges[4] = {{r.x, r.y, r.w, 3}, {r.x, r.y + r.h - 3, r.w, 3},
                                {r.x, r.y, 3, r.h}, {r.x + r.w - 3, r.y, 3, r.h}};
    const int sw = static_cast<int>(surface::pixel_width());
    const int sh = static_cast<int>(surface::pixel_height());
    for (const wm::Frame& e : edges) {
        const int x0 = e.x < 0 ? 0 : e.x, y0 = e.y < 0 ? 0 : e.y;
        const int x1 = e.x + e.w > sw ? sw : e.x + e.w, y1 = e.y + e.h > sh ? sh : e.y + e.h;
        if (x1 > x0 && y1 > y0)
            surface::fill_pixel_rect(static_cast<std::size_t>(x0), static_cast<std::size_t>(y0),
                                     static_cast<std::size_t>(x1 - x0), static_cast<std::size_t>(y1 - y0), teal);
    }
}

void erase_outline(const wm::Frame& r) {
    restore_background(r.x, r.y, r.w, 3);
    restore_background(r.x, r.y + r.h - 3, r.w, 3);
    restore_background(r.x, r.y, 3, r.h);
    restore_background(r.x + r.w - 3, r.y, 3, r.h);
}

// Moves (edges == 0) or resizes (the edges that were grabbed) a window by
// dragging an outline of it over the screen; the app redraws itself at its
// new place and size once the button is let go. Used for resizing, and for
// moving windows too big to keep a picture of.
void outline_drag(int edges) {
    const int slot = wm::cur;
    const wm::Frame start = wm::slots[slot].frame;
    const int press_x = pointer::cursor_x, press_y = pointer::cursor_y;
    const int screen_w = static_cast<int>(surface::pixel_width());
    const int screen_h = static_cast<int>(surface::pixel_height());
    const bool cached = static_cast<std::size_t>(screen_w) * static_cast<std::size_t>(screen_h) <= DRAG_BG_PIXELS;
    if (cached)
        surface::read_pixels(0, 0, static_cast<std::size_t>(screen_w), static_cast<std::size_t>(screen_h),
                             g_drag_bg, static_cast<std::size_t>(screen_w));
    SavedWindow kept{};
    kept.hot_count = fx::hot_count;
    for (std::size_t i = 0; i < fx::hot_count; ++i) kept.hot[i] = fx::hot[i];
    freeze_highlights();
    wm::Frame last = start;
    bool moved = false;
    while (pointer::left_down) {
        (void)input::try_read_scancode();                       // keeps the pointer moving
        const int dx = pointer::cursor_x - press_x, dy = pointer::cursor_y - press_y;
        wm::Frame f = start;
        if (edges == 0) { f.x += dx; f.y += dy; f = wm::clamp_frame(f); }
        else f = wm::resized(start, edges, dx, dy);
        if (f.x == last.x && f.y == last.y && f.w == last.w && f.h == last.h) continue;
        if (cached) {
            erase_outline(last);
            draw_outline(f);
            const int x0 = (last.x < f.x ? last.x : f.x) < 0 ? 0 : (last.x < f.x ? last.x : f.x);
            const int y0 = (last.y < f.y ? last.y : f.y) < 0 ? 0 : (last.y < f.y ? last.y : f.y);
            const int x1 = (last.x + last.w > f.x + f.w ? last.x + last.w : f.x + f.w);
            const int y1 = (last.y + last.h > f.y + f.h ? last.y + last.h : f.y + f.h);
            surface::present_rect(x0, y0, (x1 > screen_w ? screen_w : x1) - x0,
                                  (y1 > screen_h ? screen_h : y1) - y0);
        }
        last = f;
        moved = true;
    }
    if (!moved) { thaw_highlights(kept); if (cached) { erase_outline(last); } return; }
    wm::set_normal(slot, last);
    wm::slots[slot].frame = wm::frame_of(slot);
    if (g_paint_desktop) g_paint_desktop(false);
    input::request_redraw();
}

void drag_current() {
    const int slot = wm::cur;
    if (fx::ticks_per_ms == 0) fx::calibrate();
    const unsigned long long now = fx::rdtsc();
    if (g_last_title_click != 0 && now - g_last_title_click < 400ull * fx::ticks_per_ms) {
        g_last_title_click = 0;
        while (pointer::left_down) (void)input::try_read_scancode();
        wm::toggle_maximise(slot);
        if (g_paint_desktop) g_paint_desktop(false);
        input::request_redraw();
        return;
    }
    g_last_title_click = now;
    save_window(slot);
    const SavedWindow& saved = g_saved[slot];
    const int screen_w = static_cast<int>(surface::pixel_width());
    const int screen_h = static_cast<int>(surface::pixel_height());
    // A picture of the window is only complete (and the bottom bar uncovered) when the
    // whole window lies on the screen above the bottom bar; otherwise it moves as an outline.
    const wm::Frame at = wm::slots[slot].frame;
    const bool whole = at.x >= 0 && at.x + at.w <= screen_w && at.y + at.h <= screen_h - wm::BOTTOM_BAR_H;
    const bool fast = whole && saved.valid && g_paint_desktop != nullptr &&
                      static_cast<std::size_t>(screen_w) * static_cast<std::size_t>(screen_h) <= DRAG_BG_PIXELS;
    if (!fast) { outline_drag(0); return; }                      // too big to keep a picture of
    const wm::Frame start = wm::slots[slot].frame;
    const int press_x = pointer::cursor_x, press_y = pointer::cursor_y;
    int last_x = start.x, last_y = start.y;
    bool moved = false;
    bool have_background = false;
    freeze_highlights();
    while (pointer::left_down) {
        (void)input::try_read_scancode();                       // keeps the pointer moving
        const int dx = pointer::cursor_x - press_x, dy = pointer::cursor_y - press_y;
        if (!moved && dx > -4 && dx < 4 && dy > -4 && dy < 4) continue;
        wm::move_to(slot, start.x + dx, start.y + dy);
        const wm::Frame f = wm::frame_of(slot);
        if (moved && f.x == last_x && f.y == last_y) continue;
        moved = true;
        if (!have_background) {                                  // once, when the drag really starts
            g_paint_desktop(false);
            surface::read_pixels(0, 0, static_cast<std::size_t>(screen_w), static_cast<std::size_t>(screen_h),
                                 g_drag_bg, static_cast<std::size_t>(screen_w));
            have_background = true;
        } else {
            restore_exposed(last_x, last_y, f.x, f.y, saved.w, saved.h);
        }
        blit_snapshot(slot, f.x, f.y);
        const int x0 = (last_x < f.x ? last_x : f.x) < 0 ? 0 : (last_x < f.x ? last_x : f.x);
        const int y0 = (last_y < f.y ? last_y : f.y) < 0 ? 0 : (last_y < f.y ? last_y : f.y);
        const int x1 = (last_x > f.x ? last_x : f.x) + saved.w;
        const int y1 = (last_y > f.y ? last_y : f.y) + saved.h;
        surface::present_rect(x0, y0, (x1 > screen_w ? screen_w : x1) - x0,
                              (y1 > screen_h ? screen_h : y1) - y0);
        last_x = f.x;
        last_y = f.y;
    }
    if (moved) {
        g_last_title_click = 0;
        wm::slots[slot].frame = wm::frame_of(slot);
        input::request_redraw();
    } else {
        thaw_highlights(saved);
    }
}

// A click on the title bar buttons, the title bar, an edge or the bottom bar.
void window_action(int action) {
    if (action == wm::MAXIMISE) {
        wm::toggle_maximise(wm::cur);
        if (g_paint_desktop) g_paint_desktop(false);
        input::request_redraw();
    } else if (action == wm::DRAG) {
        drag_current();
    } else if (action == wm::DESKTOP_CLICK) {
        // The desktop was clicked: switch to it. A click on an app icon opens
        // that app (or brings its window back); anything else shows the bare desktop.
        const char* clicked = nullptr;
        std::size_t count = 0;
        const DesktopTile* tiles = desktop_tiles(count);
        for (std::size_t i = 0; i < count; ++i) {
            const int left = static_cast<int>(tiles[i].x), top = static_cast<int>(tiles[i].y);
            if (wm::click_px >= left - 8 && wm::click_px < left + 56 &&
                wm::click_py >= top - 4 && wm::click_py < top + 64) clicked = tiles[i].app;
        }
        const bool is_setup = clicked && clicked[0] == 's' && clicked[1] == 'e' && clicked[2] == 't' &&
                              clicked[3] == 'u';        // the installer is not a window: just show the desktop
        const char* app = clicked && !is_setup ? canonical_app(clicked) : nullptr;
        const int target = app ? wm::find(app) : -1;
        if (app && target != wm::cur) {
            if (target < 0) g_launch_after_minimise = app;
            minimise_current(target);
        } else {
            minimise_current(-1);
        }
    } else if (action == wm::SWALLOW) {
        // a click on content that a small window cuts off: nothing to do
    } else if (action <= wm::RESIZE - 1) {
        outline_drag(wm::RESIZE - action);
    } else {
        minimise_current(action == wm::MINIMISE ? -1 : action);
    }
}

// The app itself, on its own stack. Returns when the app is closed.
void run_app_body(const char* name) {
    if (name[0] == 'w') draw_wifi();
    else if (name[0] == 'a') draw_about();
    else if (name[0] == 'c' && name[1] == 'l') draw_clock();
    else if (name[0] == 'c') draw_calculator();
    else if (name[0] == 'n') draw_notes();
    else if (name[0] == 'f') draw_file_manager();
    else if (name[0] == 's' && name[1] == 'e') draw_settings();
    else if (name[0] == 's' && name[1] == 'o') draw_solitaire();
    else if (name[0] == 's') draw_snake();
    else if (name[0] == 't') draw_terminal();
}

} // namespace

void set_desktop_painter(void (*paint)(bool present)) {
    g_paint_desktop = paint;
    pointer::before_flip = ring_apply;
}

bool app_window_exists(const char* name) {
    const char* app = canonical_app(name);
    return app != nullptr && wm::find(app) >= 0;
}

const char* open_app_window(const char* name) {
    const char* app = canonical_app(name);
    if (app == nullptr || wm::open(app) < 0) return nullptr;
    return app;
}

// Shows the app (starting it, or bringing it back if it was minimised) and
// keeps running windows until none is showing: a minimised window returns to
// the desktop, switching to another window shows that one, closing ends it.
void run_graphical_app(const char* name) {
    const char* app = open_app_window(name);
    if (app == nullptr) return;
    wm::runner = run_app_body;
    wm::action_hook = window_action;
    wm::set_screen(static_cast<int>(surface::pixel_width()), static_cast<int>(surface::pixel_height()));
    int slot = wm::find(app);
    while (slot >= 0) {
        if (wm::state_of(slot) == wm::State::Minimised) {
            wm::slots[slot].state = wm::State::Active;          // so the bottom bar paints it active
            restore_window(slot);
        }
        if (wm::resume(slot) == wm::Outcome::Finished) {
            if (login_screen::relogin_requested()) wm::reset(); // signing out closes every window
            slot = -1;
        } else {
            slot = wm::take_request();
            if (slot < 0 && g_launch_after_minimise) {          // an icon was clicked on the desktop
                const char* next = open_app_window(g_launch_after_minimise);
                g_launch_after_minimise = nullptr;
                if (next) slot = wm::find(next);
            }
        }
    }
}

} // namespace desktop_shell

namespace desktop_shell {
namespace {

// Things the user creates on the desktop live in this folder.
constexpr const char* DESKTOP_DIR = "/home/Desktop";
constexpr std::size_t DESKTOP_COLUMNS = 3;
constexpr std::size_t DESKTOP_ROWS = 4;
constexpr std::size_t DESKTOP_MAX = DESKTOP_COLUMNS * DESKTOP_ROWS;
constexpr int DESKTOP_X = 232, DESKTOP_Y = 100, DESKTOP_DX = 100, DESKTOP_DY = 92;
const char* g_desktop_notice = nullptr;
selection::Marks g_desktop_marks;     // desktop items that are selected
bool g_band_active = false;           // a selection rectangle is being dragged
int g_band_x0 = 0, g_band_y0 = 0, g_band_x1 = 0, g_band_y1 = 0;
bool g_drag_active = false;           // desktop items are being dragged to move them
int g_drag_target = -1;               // the folder item under them, or -1
int g_drag_x = 0, g_drag_y = 0;       // where the pointer is, for the label that follows it
int g_pending = -1;        // desktop menu choice waiting to run
int g_pending_hit = -1;    // desktop item it applies to

std::size_t desktop_count() {
    if (!FS::is_directory(DESKTOP_DIR)) return 0;
    const std::size_t n = FS::directory_entry_count(DESKTOP_DIR);
    return n < DESKTOP_MAX ? n : DESKTOP_MAX;
}

void desktop_slot(std::size_t index, int& x, int& y) {
    x = DESKTOP_X + static_cast<int>(index / DESKTOP_ROWS) * DESKTOP_DX;
    y = DESKTOP_Y + static_cast<int>(index % DESKTOP_ROWS) * DESKTOP_DY;
}

int desktop_item_at(int px, int py) {
    const std::size_t count = desktop_count();
    for (std::size_t i = 0; i < count; ++i) {
        int x, y;
        desktop_slot(i, x, y);
        if (px >= x - 8 && px < x + 76 && py >= y - 4 && py < y + 68) return static_cast<int>(i);
    }
    return -1;
}

// Where a file dropped at (px, py) outside the Files window lands.
bool desktop_drop_target(int px, int py, char* out, std::size_t capacity) {
    const int bottom = static_cast<int>(surface::pixel_height()) - 56;   // the bottom bar
    if (py < static_cast<int>(menubar::BAR_HEIGHT) || py >= bottom || px < 0) return false;
    if (!FS::is_directory(DESKTOP_DIR)) FS::create_directory(DESKTOP_DIR);
    const int hit = desktop_item_at(px, py);
    FS::DirectoryEntry entry{};
    if (hit >= 0 && FS::directory_entry(DESKTOP_DIR, static_cast<std::size_t>(hit), entry) &&
        entry.is_directory && append_path(out, capacity, DESKTOP_DIR, entry.name)) return true;
    std::size_t n = 0;
    for (; DESKTOP_DIR[n] != '\0' && n + 1 < capacity; ++n) out[n] = DESKTOP_DIR[n];
    out[n] = '\0';
    return true;
}

} // namespace

// Paints the folders and files that live on the desktop.
void draw_desktop_items() {
    if (!surface::graphics_available()) return;
    const std::size_t count = desktop_count();
    for (std::size_t i = 0; i < count; ++i) {
        FS::DirectoryEntry entry{};
        if (!FS::directory_entry(DESKTOP_DIR, i, entry)) continue;
        int x, y;
        desktop_slot(i, x, y);
        fx::add(x - 8, y - 4, 84, 72);
        const std::size_t ux = static_cast<std::size_t>(x), uy = static_cast<std::size_t>(y);
        if (g_drag_active && static_cast<int>(i) == g_drag_target) {   // the folder the drop would go into
            surface::fill_pixel_rect(ux - 8, uy - 4, 84, 72, {60, 130, 170});
            surface::fill_pixel_rect(ux - 8, uy - 4, 84, 2, {255, 255, 255});
            surface::fill_pixel_rect(ux - 8, uy + 66, 84, 2, {255, 255, 255});
            surface::fill_pixel_rect(ux - 8, uy - 4, 2, 72, {255, 255, 255});
            surface::fill_pixel_rect(ux + 74, uy - 4, 2, 72, {255, 255, 255});
        } else if (g_desktop_marks.get(i)) {
            surface::fill_pixel_rect(ux - 8, uy - 4, 84, 72, {36, 92, 112});
            surface::fill_pixel_rect(ux - 8, uy - 4, 84, 2, TEAL);
            surface::fill_pixel_rect(ux - 8, uy + 66, 84, 2, TEAL);
            surface::fill_pixel_rect(ux - 8, uy - 4, 2, 72, TEAL);
            surface::fill_pixel_rect(ux + 74, uy - 4, 2, 72, TEAL);
        }
        if (entry.is_directory) {
            surface::fill_pixel_rect(ux, uy + 4, 22, 8, {226, 176, 76});
            surface::fill_pixel_rect(ux, uy + 10, 56, 38, {240, 196, 92});
        } else {
            surface::fill_pixel_rect(ux + 8, uy, 40, 48, {250, 249, 239});
            surface::fill_pixel_rect(ux + 14, uy + 12, 28, 3, {150, 170, 175});
            surface::fill_pixel_rect(ux + 14, uy + 22, 28, 3, {150, 170, 175});
            surface::fill_pixel_rect(ux + 14, uy + 32, 20, 3, {150, 170, 175});
        }
        char label[16];
        std::size_t n = 0;
        for (; entry.name[n] != '\0' && n < 14; ++n) label[n] = entry.name[n];
        label[n] = '\0';
        surface::draw_text(ux, uy + 56, label, {255, 255, 255}, 1);
    }
    if (g_drag_active) {                       // a label that follows the pointer
        const std::size_t picked = g_desktop_marks.total(desktop_count());
        char label[24];
        count_message(picked, picked == 1 ? " ITEM" : " ITEMS", "", label, sizeof(label));
        const std::size_t lx = g_drag_x + 16 > 0 ? static_cast<std::size_t>(g_drag_x + 16) : 0;
        const std::size_t ly = g_drag_y + 16 > 0 ? static_cast<std::size_t>(g_drag_y + 16) : 0;
        const std::size_t lw = text_length(label) * 6 + 12;
        surface::fill_pixel_rect(lx, ly, lw, 20, {250, 249, 239});
        surface::fill_pixel_rect(lx, ly, lw, 1, TEAL);
        surface::fill_pixel_rect(lx, ly + 19, lw, 1, TEAL);
        surface::fill_pixel_rect(lx, ly, 1, 20, TEAL);
        surface::fill_pixel_rect(lx + lw - 1, ly, 1, 20, TEAL);
        surface::draw_text(lx + 6, ly + 6, label, INK, 1);
    }
    if (g_band_active) {                       // the rectangle being dragged
        const int lo_x = g_band_x0 < g_band_x1 ? g_band_x0 : g_band_x1;
        const int hi_x = g_band_x0 < g_band_x1 ? g_band_x1 : g_band_x0;
        const int lo_y = g_band_y0 < g_band_y1 ? g_band_y0 : g_band_y1;
        const int hi_y = g_band_y0 < g_band_y1 ? g_band_y1 : g_band_y0;
        const std::size_t bx = static_cast<std::size_t>(lo_x), by = static_cast<std::size_t>(lo_y);
        const std::size_t bw = static_cast<std::size_t>(hi_x - lo_x) + 1, bh = static_cast<std::size_t>(hi_y - lo_y) + 1;
        surface::fill_pixel_rect(bx, by, bw, 1, TEAL);
        surface::fill_pixel_rect(bx, by + bh - 1, bw, 1, TEAL);
        surface::fill_pixel_rect(bx, by, 1, bh, TEAL);
        surface::fill_pixel_rect(bx + bw - 1, by, 1, bh, TEAL);
    }
}

// Left click on a desktop item: true when it was one (Files opens on the desktop folder).
bool desktop_open_at(int px, int py) {
    if (desktop_item_at(px, py) < 0) return false;
    for (std::size_t i = 0; DESKTOP_DIR[i] != '\0' || i == 0; ++i) {
        g_files_start[i] = DESKTOP_DIR[i];
        if (DESKTOP_DIR[i] == '\0') break;
    }
    return true;
}

// Dragging a desktop item: it (and the other selected items, when it is one of
// them) moves into the folder item it is dropped on. The target is highlighted
// and a label with the count follows the pointer.
bool desktop_drag_items(int hit, void (*redraw)(void*), void* context) {
    if (!g_desktop_marks.get(static_cast<std::size_t>(hit)))
        g_desktop_marks.set_range(static_cast<std::size_t>(hit), static_cast<std::size_t>(hit));
    const std::size_t count = desktop_count();
    g_drag_active = true;
    g_drag_target = -1;
    int drawn_x = -100, drawn_y = -100;
    bool first = true;
    while (pointer::left_down) {
        (void)input::try_read_scancode();                  // keeps the pointer moving
        int target = desktop_item_at(pointer::cursor_x, pointer::cursor_y);
        FS::DirectoryEntry over{};
        if (target >= 0 && (g_desktop_marks.get(static_cast<std::size_t>(target)) ||
                            !FS::directory_entry(DESKTOP_DIR, static_cast<std::size_t>(target), over) ||
                            !over.is_directory)) target = -1;   // only another folder takes a drop
        const int mx = pointer::cursor_x - drawn_x, my = pointer::cursor_y - drawn_y;
        if (!first && target == g_drag_target && mx > -3 && mx < 3 && my > -3 && my < 3) continue;
        first = false;
        g_drag_target = target;
        drawn_x = g_drag_x = pointer::cursor_x;
        drawn_y = g_drag_y = pointer::cursor_y;
        redraw(context);
    }
    const int target = g_drag_target;
    g_drag_active = false;
    g_drag_target = -1;
    FS::DirectoryEntry folder{};
    char dest[48];
    if (target >= 0 && FS::directory_entry(DESKTOP_DIR, static_cast<std::size_t>(target), folder) &&
        append_path(dest, sizeof(dest), DESKTOP_DIR, folder.name)) {
        g_desktop_notice = move_marked(DESKTOP_DIR, g_desktop_marks, count, dest);
        g_desktop_marks.clear();
    } else {
        g_desktop_notice = "!DROP ON A FOLDER ON THE DESKTOP";
    }
    redraw(context);
    return false;
}

// A left press on the desktop (not on a bar or an app icon). Ctrl+click toggles
// an item; dragging draws a selection rectangle and selects the items it
// touches; a plain click on an item opens it (Files on the desktop folder, as
// before) and one on empty desktop clears the selection. `redraw(context)`
// repaints the desktop. Returns true when Files should open.
bool desktop_press(int px, int py, void (*redraw)(void*), void* context) {
    const int hit = desktop_item_at(px, py);
    if (input::ctrl_held() && hit >= 0) {
        g_desktop_marks.toggle(static_cast<std::size_t>(hit));
        redraw(context);
        return false;
    }
    const selection::Marks before = g_desktop_marks;        // kept when Ctrl is held
    const unsigned tiles_before = tile_selection();
    const bool keep = input::ctrl_held();
    if (hit >= 0 && !keep) {
        // Pressed an item: dragging it moves it; a click that does not travel opens it.
        while (pointer::left_down) {
            (void)input::try_read_scancode();              // keeps the pointer moving
            if (drag_drop::moved_far_enough(px, py, pointer::cursor_x, pointer::cursor_y))
                return desktop_drag_items(hit, redraw, context);
        }
    }
    bool moved = false;
    int drawn_x = px, drawn_y = py;
    while (pointer::left_down) {
        (void)input::try_read_scancode();                  // keeps the pointer moving
        const int dx = pointer::cursor_x - px, dy = pointer::cursor_y - py;
        if (!moved && dx > -4 && dx < 4 && dy > -4 && dy < 4) continue;
        moved = true;
        const int mx = pointer::cursor_x - drawn_x, my = pointer::cursor_y - drawn_y;
        if (g_band_active && mx > -3 && mx < 3 && my > -3 && my < 3) continue;
        drawn_x = pointer::cursor_x;
        drawn_y = pointer::cursor_y;
        g_band_active = true;
        g_band_x0 = px; g_band_y0 = py; g_band_x1 = drawn_x; g_band_y1 = drawn_y;
        const int lo_x = px < drawn_x ? px : drawn_x, hi_x = px < drawn_x ? drawn_x : px;
        const int lo_y = py < drawn_y ? py : drawn_y, hi_y = py < drawn_y ? drawn_y : py;
        if (keep) g_desktop_marks = before; else g_desktop_marks.clear();
        const std::size_t count = desktop_count();
        for (std::size_t i = 0; i < count; ++i) {
            int x, y;
            desktop_slot(i, x, y);
            if (x + 76 > lo_x && x - 8 < hi_x && y + 68 > lo_y && y - 4 < hi_y) g_desktop_marks.set(i, true);
        }
        const unsigned touched = tiles_touching(lo_x, lo_y, hi_x, hi_y);   // app icons too
        set_tile_selection(keep ? (tiles_before | touched) : touched);
        redraw(context);
    }
    if (moved) {
        g_band_active = false;
        redraw(context);
        return false;
    }
    if (hit >= 0) {
        g_desktop_marks.set_range(static_cast<std::size_t>(hit), static_cast<std::size_t>(hit));
        return desktop_open_at(px, py);
    }
    if (g_desktop_marks.total(desktop_count()) > 0 || tile_selection() != 0) {
        g_desktop_marks.clear();
        set_tile_selection(0);
        redraw(context);
    }
    return false;
}

// Ctrl+C / Ctrl+A on the desktop.
void desktop_copy_selected() {
    g_menu_limited = false;
    g_desktop_notice = g_desktop_marks.total(desktop_count()) > 0
        ? copy_marked(DESKTOP_DIR, g_desktop_marks, desktop_count()) : "!SELECT FIRST: CTRL+CLICK OR RIGHT-CLICK AN ITEM";
}
void desktop_select_all() { g_desktop_marks.select_all(desktop_count()); }

// Right click on the desktop: shows the menu and remembers the choice.
// Returns true when Files should open on the desktop folder. Otherwise the
// caller repaints the desktop and then calls desktop_run_pending().
bool desktop_right_click(int px, int py) {
    g_pending = -1;
    g_menu_limited = false;
    if (!FS::is_directory(DESKTOP_DIR)) FS::create_directory(DESKTOP_DIR);
    const int hit = desktop_item_at(px, py);
    if (hit >= 0 && !g_desktop_marks.get(static_cast<std::size_t>(hit)))
        g_desktop_marks.set_range(static_cast<std::size_t>(hit), static_cast<std::size_t>(hit));
    else if (hit < 0) g_desktop_marks.clear();
    FS::DirectoryEntry entry{};
    char entry_path[48] = {};
    const char* labels[7];
    FileAction actions[7];
    std::size_t n = 0;
    if (hit >= 0 && g_desktop_marks.total(desktop_count()) > 1) {
        labels[n] = "COPY";   actions[n++] = FA_COPY;
        labels[n] = "DELETE"; actions[n++] = FA_DELETE;
    } else if (hit >= 0 && FS::directory_entry(DESKTOP_DIR, static_cast<std::size_t>(hit), entry) &&
        append_path(entry_path, sizeof(entry_path), DESKTOP_DIR, entry.name)) {
        labels[n] = "OPEN";   actions[n++] = FA_OPEN;
        labels[n] = "COPY";   actions[n++] = FA_COPY;
        labels[n] = "RENAME"; actions[n++] = FA_RENAME;
        labels[n] = "DELETE"; actions[n++] = FA_DELETE;
    } else {
        labels[n] = "NEW FILE";     actions[n++] = FA_NEW_FILE;
        labels[n] = "NEW FOLDER";   actions[n++] = FA_NEW_FOLDER;
        labels[n] = "NEW DOCUMENT"; actions[n++] = FA_NEW_DOCUMENT;
        labels[n] = "REFRESH";      actions[n++] = FA_REFRESH;
    }
    labels[n] = clipboard::has_contents() ? "PASTE" : "~PASTE"; actions[n++] = FA_PASTE;
    const int choice = context_menu(px, py, labels, n);
    if (choice < 0) return false;
    if (actions[choice] == FA_OPEN) return desktop_open_at(px, py);
    g_pending = static_cast<int>(actions[choice]);
    g_pending_hit = hit;
    return false;
}

bool desktop_icon_menu(int px, int py) {
    const char* labels[1] = {"UNPIN FROM DESKTOP"};
    return context_menu(px, py, labels, 1) == 0;
}

void desktop_notice(const char* message) { g_desktop_notice = message; }

// Runs the action chosen in the desktop menu (after the desktop was repainted).
void desktop_run_pending() {
    if (g_pending < 0) return;
    const FileAction action = static_cast<FileAction>(g_pending);
    g_pending = -1;
    if (desktop_count() >= DESKTOP_MAX &&
        (action == FA_NEW_FILE || action == FA_NEW_FOLDER ||
         action == FA_NEW_DOCUMENT || action == FA_PASTE)) {
        g_desktop_notice = "!DESKTOP IS FULL (12 ITEMS)";
        return;
    }
    if (g_desktop_marks.total(desktop_count()) > 1 && (action == FA_COPY || action == FA_DELETE)) {
        if (action == FA_COPY) g_desktop_notice = copy_marked(DESKTOP_DIR, g_desktop_marks, desktop_count());
        else {
            g_desktop_notice = delete_marked(DESKTOP_DIR, g_desktop_marks, desktop_count());
            g_desktop_marks.clear();
        }
        return;
    }
    if (action != FA_COPY) g_desktop_marks.clear();      // the items change: forget the selection
    FS::DirectoryEntry entry{};
    char entry_path[48] = {};
    const bool have_entry = g_pending_hit >= 0 &&
        FS::directory_entry(DESKTOP_DIR, static_cast<std::size_t>(g_pending_hit), entry) &&
        append_path(entry_path, sizeof(entry_path), DESKTOP_DIR, entry.name);
    g_desktop_notice = run_file_action(action, DESKTOP_DIR, have_entry ? &entry : nullptr, entry_path);
}

// Ctrl+V on the desktop: pastes into the desktop folder.
void desktop_paste() {
    g_menu_limited = false;
    if (!FS::is_directory(DESKTOP_DIR)) FS::create_directory(DESKTOP_DIR);
    if (!clipboard::has_contents()) g_desktop_notice = "!NOTHING TO PASTE";
    else if (desktop_count() >= DESKTOP_MAX) g_desktop_notice = "!DESKTOP IS FULL (12 ITEMS)";
    else g_desktop_notice = paste_into(DESKTOP_DIR);
    g_desktop_marks.clear();
}

// Shows the result of the last desktop action for a moment.
void desktop_show_notice() {
    const char* message = g_desktop_notice;
    g_desktop_notice = nullptr;
    if (!message || !surface::graphics_available()) return;
    const bool error = message[0] == '!';
    if (error) ++message;
    const std::size_t width = text_length(message) * 6 + 24;
    surface::fill_pixel_rect(232, 56, width, 26, error ? Color{250, 226, 220} : Color{222, 240, 230});
    surface::draw_text(244, 65, message, error ? CORAL : TEAL, 1);
    pointer::present();
    fx::delay_ms(1300);
}

} // namespace desktop_shell

namespace desktop_shell {

// Called once at shell startup: bring up the Wi-Fi manager, load the saved
// networks and rejoin the strongest one that is in range.
void wifi_startup() {
    // No Wi-Fi driver exists yet, so there is no adapter. A driver registers
    // itself here with init(&its_backend); see docs/wifi.md.
    wifi::manager().init(nullptr);
    wifi_load();
    wifi::manager().refresh();
}

} // namespace desktop_shell
