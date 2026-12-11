#include "boot.hpp"
#include "../../assets/bootloader-logo/embedded_logo.hpp"
#include "../../compositor/src/surface.hpp"
#include "../../input/src/input.hpp"
#include "../../shell/src/fx.hpp"
#include "../../../zanop-kernel/src/fs/fs.hpp"

// FIRST-BOOT FLOW
// ---------------
// 1) play_animation(): the embedded bootloader logo fades in, holds with a
//    gentle pulse, then fades out. Purely cosmetic; runs on every boot.
// 2) run_first_boot_menu(): on a brand-new system (no choice marker file on
//    disk yet) the user picks "TRY IT OUT" or "SET UP NOW" with on-screen
//    buttons -- mouse click or keyboard (T / S, arrows+Enter, 1/2). The
//    choice is written back to /system/FIRSTBOOT.CFG so this menu never
//    appears again.
//
// Both stages use the shared compositor surface (same palette constants as
// installer/gui.cpp so the whole boot -> installer -> desktop arc reads as
// one product).

namespace boot {
namespace {

using surface::Color;

constexpr Color NAVY{16, 30, 43};      // button, unselected
constexpr Color DEEP{9, 19, 29};       // background
constexpr Color WHITE{252, 253, 250};
constexpr Color MUTED{108, 128, 136};
constexpr Color TEAL{66, 201, 183};    // accent / focused button

constexpr std::uint8_t SC_T = 0x14;
constexpr std::uint8_t SC_S = 0x1F;
constexpr std::uint8_t SC_ENTER = 0x1C;
constexpr std::uint8_t SC_ONE = 0x02;
constexpr std::uint8_t SC_TWO = 0x03;

constexpr const char* MARKER_FILE = "/system/FIRSTBOOT.CFG";

int cursor_x = 32;
int cursor_y = 32;
bool cursor_visible = false;

bool inside(int x, int y, int left, int top, int width, int height) {
    return x >= left && y >= top && x < left + width && y < top + height;
}

// Reads one RGBA pixel of the embedded logo into a compositor Color + alpha.
inline void logo_pixel(std::size_t index, Color& color, std::uint8_t& alpha) {
    const unsigned char* p = &boot_logo::RGBA[index * 4];
    color = {p[0], p[1], p[2]};
    alpha = p[3];
}

// Blends the logo onto the back buffer at (left, top) with 0..255 opacity.
// Used by every animation frame: a full-strength blit for the hold frames,
// partial values for fade-in/out and the pulse.
void draw_logo(std::size_t left, std::size_t top, std::uint8_t opacity) {
    const std::size_t size = boot_logo::LOGO_SIZE;
    const std::size_t width = surface::pixel_width();
    const std::size_t height = surface::pixel_height();
    for (std::size_t row = 0; row < size; ++row) {
        const std::size_t y = top + row;
        if (y >= height) break;
        for (std::size_t column = 0; column < size; ++column) {
            const std::size_t x = left + column;
            if (x >= width) break;
            Color source;
            std::uint8_t alpha;
            logo_pixel(row * size + column, source, alpha);
            if (alpha == 0) continue;
            // result = background*(1-a) + source*a, both scaled by opacity
            const unsigned a = (static_cast<unsigned>(alpha) * opacity) / 255;
            if (a == 0) continue;
            const std::uint32_t raw = surface::read_pixel_raw(x, y);
            Color under{
                static_cast<std::uint8_t>((raw >> 16) & 0xFF),
                static_cast<std::uint8_t>((raw >> 8) & 0xFF),
                static_cast<std::uint8_t>(raw & 0xFF)};
            Color blended{
                static_cast<std::uint8_t>((under.red * (255 - a) + source.red * a) / 255),
                static_cast<std::uint8_t>((under.green * (255 - a) + source.green * a) / 255),
                static_cast<std::uint8_t>((under.blue * (255 - a) + source.blue * a) / 255)};
            surface::draw_pixel(x, y, blended);
        }
    }
}

void draw_soft_cursor() {
    if (!cursor_visible) return;
    surface::fill_pixel_rect(static_cast<std::size_t>(cursor_x),
                             static_cast<std::size_t>(cursor_y), 10, 14, WHITE);
}

// The menu itself: two big buttons under the logo, centred.
struct ButtonRect {
    int x;
    int y;
    int w;
    int h;
};

constexpr int BUTTON_WIDTH = 220;
constexpr int BUTTON_HEIGHT = 52;
constexpr int BUTTON_GAP = 28;

ButtonRect button_rect(int index) {
    const int screen_w = static_cast<int>(surface::pixel_width());
    const int screen_h = static_cast<int>(surface::pixel_height());
    const int total = BUTTON_WIDTH * 2 + BUTTON_GAP;
    const int left = (screen_w - total) / 2;
    const int top = screen_h - 150;
    return ButtonRect{left + index * (BUTTON_WIDTH + BUTTON_GAP), top,
                      BUTTON_WIDTH, BUTTON_HEIGHT};
}

void draw_menu(int selected) {
    const std::size_t width = surface::pixel_width();
    const std::size_t height = surface::pixel_height();

    surface::fill_pixel_rect(0, 0, width, height, DEEP);
    surface::fill_pixel_rect(0, 0, width, 6, TEAL);

    // Logo, full strength, above the wordmark.
    const std::size_t logo_left = (width - boot_logo::LOGO_SIZE) / 2;
    const std::size_t logo_top = height > 420 ? (height - 420) / 2 : 30;
    draw_logo(logo_left, logo_top, 255);

    surface::draw_text((width - 9 * 9 * 3) / 2, logo_top + boot_logo::LOGO_SIZE + 18,
                       "ZANOP OS", WHITE, 3, surface::Font::Wobbly);
    surface::draw_text((width - 9 * 24) / 2, logo_top + boot_logo::LOGO_SIZE + 64,
                       "WELCOME  --  CHOOSE HOW TO CONTINUE", MUTED, 1);

    const char* labels[2] = {"TRY IT OUT", "SET UP NOW"};
    const char* hints[2] = {"(T)  LIVE DESKTOP", "(S)  RUN THE INSTALLER"};
    for (int index = 0; index < 2; ++index) {
        const ButtonRect rect = button_rect(index);
        const bool focused = selected == index;
        surface::fill_pixel_rect(static_cast<std::size_t>(rect.x),
                                 static_cast<std::size_t>(rect.y),
                                 static_cast<std::size_t>(rect.w),
                                 static_cast<std::size_t>(rect.h),
                                 focused ? TEAL : NAVY);
        if (focused) {
            // 2px outline so keyboard focus is obvious.
            surface::fill_pixel_rect(static_cast<std::size_t>(rect.x - 3),
                                     static_cast<std::size_t>(rect.y - 3),
                                     static_cast<std::size_t>(rect.w + 6), 2, TEAL);
            surface::fill_pixel_rect(static_cast<std::size_t>(rect.x - 3),
                                     static_cast<std::size_t>(rect.y + rect.h + 1),
                                     static_cast<std::size_t>(rect.w + 6), 2, TEAL);
        }
        surface::draw_text(rect.x + 40, rect.y + 18, labels[index],
                           focused ? DEEP : WHITE, 2);
        surface::draw_text(rect.x + 12, rect.y + rect.h + 10, hints[index], MUTED, 1);
    }
    draw_soft_cursor();
    surface::present();
}

bool choice_saved() {
    // FS::read_file(name) returns nullptr when the file does not exist.
    return FS::read_file(MARKER_FILE) != nullptr;
}

void save_choice(FirstBootChoice choice) {
    FS::create_file(MARKER_FILE, choice == FirstBootChoice::Setup
                                     ? "CHOICE=SETUP\n"
                                     : "CHOICE=TRY\n");
}

} // namespace

void play_animation() {
    if (!surface::graphics_available()) return;

    const std::size_t width = surface::pixel_width();
    const std::size_t height = surface::pixel_height();
    const std::size_t logo_left = (width - boot_logo::LOGO_SIZE) / 2;
    const std::size_t logo_top = height > boot_logo::LOGO_SIZE
                                     ? (height - boot_logo::LOGO_SIZE) / 2 - 10 : 0;

    // Fade in: 0 -> 255 opacity over 32 steps, ~25 ms each (~0.8 s).
    for (int step = 0; step <= 32; ++step) {
        surface::fill_pixel_rect(0, 0, width, height, DEEP);
        surface::fill_pixel_rect(0, 0, width, 6, TEAL);
        draw_logo(logo_left, logo_top, static_cast<std::uint8_t>(step * 255 / 32));
        surface::present();
        desktop_shell::fx::delay_ms(25);
    }

    // Hold with a gentle brightness pulse (three slow breaths, ~2.4 s).
    for (int pulse = 0; pulse < 3; ++pulse) {
        for (int up = 0; up <= 12; ++up) {
            draw_logo(logo_left, logo_top, static_cast<std::uint8_t>(200 + up * 55 / 12));
            surface::present();
            desktop_shell::fx::delay_ms(33);
        }
        for (int down = 12; down >= 0; --down) {
            draw_logo(logo_left, logo_top, static_cast<std::uint8_t>(200 + down * 55 / 12));
            surface::present();
            desktop_shell::fx::delay_ms(33);
        }
    }

    // Fade back out into the plain background; whoever comes next paints over it.
    for (int step = 32; step >= 0; --step) {
        surface::fill_pixel_rect(0, 0, width, height, DEEP);
        surface::fill_pixel_rect(0, 0, width, 6, TEAL);
        draw_logo(logo_left, logo_top, static_cast<std::uint8_t>(step * 255 / 32));
        surface::present();
        desktop_shell::fx::delay_ms(25);
    }
    surface::fill_pixel_rect(0, 0, width, height, DEEP);
    surface::present();
}

FirstBootChoice run_first_boot_menu() {
    if (!surface::graphics_available()) return FirstBootChoice::TryIt;
    // The marker file means setup (or a previous boot) already answered.
    if (choice_saved()) return FirstBootChoice::None;

    cursor_x = static_cast<int>(surface::pixel_width() / 2);
    cursor_y = static_cast<int>(surface::pixel_height() / 2);
    cursor_visible = input::mouse_available();

    int selected = 0;
    draw_menu(selected);

    bool left_was_down = false;
    while (true) {
        if (auto scancode = input::try_read_scancode()) {
            const std::uint8_t code = *scancode;
            if (code == SC_T || code == SC_ONE) return FirstBootChoice::TryIt;
            if (code == SC_S || code == SC_TWO) return FirstBootChoice::Setup;
            if (code == SC_ENTER) {
                save_choice(selected == 0 ? FirstBootChoice::TryIt
                                          : FirstBootChoice::Setup);
                return selected == 0 ? FirstBootChoice::TryIt
                                     : FirstBootChoice::Setup;
            }
            if (code == 0x4B || code == 0x4D) {          // left / right arrow
                selected = 1 - selected;
                draw_menu(selected);
            }
        }
        if (auto event = input::try_read_mouse_event()) {
            const int max_x = static_cast<int>(surface::pixel_width()) - 10;
            const int max_y = static_cast<int>(surface::pixel_height()) - 14;
            cursor_x += (*event).delta_x;
            cursor_y += (*event).delta_y;
            if (cursor_x < 0) cursor_x = 0;
            if (cursor_y < 0) cursor_y = 0;
            if (cursor_x > max_x) cursor_x = max_x;
            if (cursor_y > max_y) cursor_y = max_y;

            // Hover highlights the button under the pointer.
            for (int index = 0; index < 2; ++index) {
                const ButtonRect rect = button_rect(index);
                if (inside(cursor_x, cursor_y, rect.x, rect.y, rect.w, rect.h)) {
                    if (selected != index) {
                        selected = index;
                        draw_menu(selected);
                    }
                }
            }

            const bool left_down = ((*event).buttons & 0x01) != 0;
            if (left_down && !left_was_down) {
                for (int index = 0; index < 2; ++index) {
                    const ButtonRect rect = button_rect(index);
                    if (inside(cursor_x, cursor_y, rect.x, rect.y, rect.w, rect.h)) {
                        const FirstBootChoice choice = index == 0
                            ? FirstBootChoice::TryIt : FirstBootChoice::Setup;
                        save_choice(choice);
                        return choice;
                    }
                }
            }
            left_was_down = left_down;
            draw_menu(selected);
        }
        __asm__ volatile("pause");
    }
}

} // namespace boot
