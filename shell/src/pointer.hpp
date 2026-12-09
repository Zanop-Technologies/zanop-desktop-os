#pragma once
// The mouse pointer, shared by the desktop and by every app.
//
// The pointer is never drawn into the back buffer. It is composited onto the
// *display* after each flip: surface::set_present_hook() runs pointer::
// on_present() after every present()/present_rect(), which copies the pointer
// onto the screen only. Apps therefore never have to know about the pointer;
// whatever they paint and flip, the pointer reappears on top of it.
//
// Header-only on purpose: the kernel's Makefile lists source files explicitly,
// and this needs no new object file.
#include "../../compositor/src/surface.hpp"
#include "../../input/src/input.hpp"
#include "fx.hpp"
#include "scrollbar.hpp"
#include "windows.hpp"

namespace desktop_shell {
namespace pointer {

constexpr std::size_t WIDTH = 12;
constexpr std::size_t HEIGHT = 16;

inline int cursor_x = 0;        // logical position
inline int cursor_y = 0;
inline int shown_x = 0;         // where the pointer currently is on the display
inline int shown_y = 0;
inline bool left_down = false;  // last seen state of the left button
inline bool right_down = false; // ... and of the right button
inline bool enabled = true;     // false while a screen draws its own pointer
inline bool compositing = false;
using Shape = fx::Shape;        // defined with the click regions, which can ask for one
inline Shape shape = Shape::automatic;
inline void set_shape(Shape value) { shape = value; }

// Dragging a scrollbar thumb. While the button is held, service() reports a
// click on the track at the thumb's new place, so every scrollbar handles the
// drag with the code it already has for clicks. See scrollbar.hpp.
struct ThumbDrag { bool active; int bar_x; int track_top; int track_h; int grab; int last_y; };
inline ThumbDrag thumb_drag = {false, 0, 0, 0, 0, 0};
inline void begin_thumb_drag(int bar_x, int track_top, std::size_t track_h, int grab) {
    thumb_drag = {true, bar_x, track_top, static_cast<int>(track_h), grab, cursor_y};
    shape = Shape::grabbing;
}
inline void end_thumb_drag() {
    thumb_drag.active = false;
    shape = Shape::automatic;
}

inline const char* const* glyph(Shape value) {
    static const char* const arrow[] = {"#           ","##          ","#.#         ","#..#        ","#...#       ","#....#      ","#.....#     ","#......#    ","#.......#   ","#....#####  ","#..#.#      ","#.# #.#     ","##  #.#     ","#    #.#    ","     ###    ","            "};
    static const char* const hand[] = {"    ##","    #.#","    #.#","    #.#","    #.###","    #.#.##"," ## #.#.#.#"," #.##.....#","  #.......#","  #.......#","   #......#","   #......#","    #....#","    ######","",""};
    static const char* const text[] = {"  #######","     #","     #","     #","     #","     #","     #","     #","     #","     #","     #","     #","     #","  #######","",""};
    static const char* const grab[] = {"  ## ##"," #.###.##"," #.#.#.#.#"," #.......#"," #.......#"," #.......#"," #.......#","  #.....#","  #######","","","","","","",""};
    static const char* const resize[] = {"#           ","##          ","###         ","#..#        ","    #       ","     #      ","      #     ","       #    ","        #   ","        #..#","         ###","          ##","           #","","",""};
    static const char* const wait[] = {" ########"," #......#","  #....#","   #..#","    ##","    ##","   #..#","  #....#"," #......#"," ########","","","","","",""};
    static const char* const forbidden[] = {"   #####","  #.....#"," #.#.....#"," #..#....#"," #...#...#"," #....#..#"," #.....#.#","  #.....#","   #####","","","","","","",""};
    switch (value) {
        case Shape::hand: return hand;
        case Shape::text: return text;
        case Shape::grab: case Shape::grabbing: return grab;
        case Shape::resize: return resize;
        case Shape::wait: return wait;
        case Shape::forbidden: return forbidden;
        default: return arrow;
    }
}
inline std::uint32_t underlay[WIDTH * HEIGHT];

inline void center() {
    cursor_x = static_cast<int>(surface::pixel_width() / 2);
    cursor_y = static_cast<int>(surface::pixel_height() / 2);
    shown_x = cursor_x;
    shown_y = cursor_y;
}

// Draws the pointer onto the display (not into the persistent back buffer): it
// is painted into the back buffer, that small rectangle is flipped, and the
// saved pixels are put back so the back buffer stays pointer-free.
inline void paint_pointer() {
    const std::size_t x = static_cast<std::size_t>(cursor_x);
    const std::size_t y = static_cast<std::size_t>(cursor_y);
    for (std::size_t row = 0; row < HEIGHT; ++row)
        for (std::size_t column = 0; column < WIDTH; ++column)
            underlay[row * WIDTH + column] = surface::read_pixel_raw(x + column, y + row);
    Shape active = shape == Shape::automatic ? fx::shape_at(cursor_x, cursor_y) : shape;
    if (active == Shape::grab && left_down) active = Shape::grabbing;   // closed hand while held
    const auto rows = glyph(active);
    for (std::size_t row = 0; row < HEIGHT; ++row) {
        for (std::size_t col = 0; col < WIDTH && rows[row][col]; ++col) {
            const char pixel = rows[row][col];
            if (pixel == '#') surface::draw_pixel(x + col, y + row, {5, 15, 22});
            else if (pixel == '.') surface::draw_pixel(x + col, y + row,
                left_down || active == Shape::grabbing ? surface::Color{83, 220, 206}
                                                      : surface::Color{244, 248, 242});
        }
    }
}

// Puts back the pixels paint_pointer() covered.
inline void unpaint_pointer() {
    const std::size_t x = static_cast<std::size_t>(cursor_x);
    const std::size_t y = static_cast<std::size_t>(cursor_y);
    for (std::size_t row = 0; row < HEIGHT; ++row)
        for (std::size_t column = 0; column < WIDTH; ++column)
            surface::draw_pixel_raw(x + column, y + row, underlay[row * WIDTH + column]);
}

inline void overlay() {
    if (!enabled || !surface::graphics_available()) return;
    const std::size_t x = static_cast<std::size_t>(cursor_x);
    const std::size_t y = static_cast<std::size_t>(cursor_y);
    paint_pointer();
    compositing = true;
    surface::present_rect(x, y, WIDTH, HEIGHT);
    compositing = false;
    unpaint_pointer();
    shown_x = cursor_x;
    shown_y = cursor_y;
}

// A full-screen present() copies the whole frame to the display, which takes a
// while; the pointer lives only on the display, so it used to disappear for that
// time on every redraw (every key press in the Calculator, say). pointer::present()
// draws it into the frame just before the copy; on_present() (run by the copy
// itself) takes it out of the frame again before anything else touches it.
inline bool flip_has_pointer = false;
inline void after_full_flip() {
    if (!flip_has_pointer) return;
    flip_has_pointer = false;
    unpaint_pointer();
    shown_x = cursor_x;
    shown_y = cursor_y;
}

// Puts the pointer back on the display at its current position after a highlight
// was repainted underneath it (see fx::on_move): without this it vanished for
// the length of the fade every time it crossed from one button to the next.
inline void restore_after_paint() {
    if (!enabled || !surface::graphics_available()) return;
    if (shown_x != cursor_x || shown_y != cursor_y) {
        compositing = true;                       // flip the old spot back, pointer-free
        surface::present_rect(static_cast<std::size_t>(shown_x), static_cast<std::size_t>(shown_y),
                              WIDTH, HEIGHT);
        compositing = false;
    }
    overlay();
}

// Registered with surface::set_present_hook().
inline void on_present() {
    if (compositing || fx::busy) return;
    after_full_flip();
    if (enabled && !thumb_drag.active) { // hover/press highlight under the pointer (not mid-drag)
        fx::px = cursor_x; fx::py = cursor_y; fx::pdown = left_down;
        fx::on_flip();
    }
    overlay();
}

// Use this instead of surface::present() for a full-screen flip.
inline void (*before_flip)() = nullptr;   // set by the apps: cuts off what hangs out of a small window
inline void present() {
    if (before_flip) before_flip();
    if (enabled && surface::graphics_available() && !compositing && !fx::busy) {
        paint_pointer();
        flip_has_pointer = true;
    }
    surface::present();
    after_full_flip();                    // in case the hook did not run
}

// Moves the pointer on the display after cursor_x/cursor_y changed: the old
// spot is repainted from the pointer-free back buffer, then the pointer is
// drawn at the new one.
inline void refresh() {
    if (!surface::graphics_available()) return;
    surface::present_rect(static_cast<std::size_t>(shown_x), static_cast<std::size_t>(shown_y),
                          WIDTH, HEIGHT); // the present hook redraws the pointer
    if (shown_x != cursor_x || shown_y != cursor_y) overlay(); // no hook installed
}

// Shows the wait cursor for as long as it lives: put one in the scope of a slow
// job (a save, a delete, a copy) and the pointer turns into the hourglass for
// the job, then goes back. Nested ones are harmless.
struct Busy {
    Shape before;
    Busy() : before(shape) {
        if (shape != Shape::wait) { shape = Shape::wait; refresh(); }
    }
    ~Busy() {
        if (before != Shape::wait) { shape = before; refresh(); }
    }
    Busy(const Busy&) = delete;
    Busy& operator=(const Busy&) = delete;
};

// Applies one mouse packet. Returns true if it is a new left-button press.
inline bool apply(const input::MouseEvent& event) {
    const int max_x = surface::pixel_width() > WIDTH
        ? static_cast<int>(surface::pixel_width() - WIDTH) : 0;
    const int max_y = surface::pixel_height() > HEIGHT
        ? static_cast<int>(surface::pixel_height() - HEIGHT) : 0;
    const int next_x = cursor_x + event.delta_x;
    const int next_y = cursor_y + event.delta_y;
    cursor_x = next_x < 0 ? 0 : (next_x > max_x ? max_x : next_x);
    cursor_y = next_y < 0 ? 0 : (next_y > max_y ? max_y : next_y);
    const bool down = (event.buttons & 0x01) != 0;
    const bool pressed = down && !left_down;
    left_down = down;
    return pressed;
}

// Handles every queued mouse packet, moves the pointer once, and reports a left
// click (where the press happened). Installed as the input layer's mouse sink,
// so it runs whenever any screen waits for or polls the keyboard.
inline bool service(int& click_x, int& click_y) {
    if (!enabled) return false;
    bool moved = false;
    bool clicked = false;
    while (auto event = input::try_read_mouse_event()) {
        moved = true;
        if ((*event).wheel != 0) input::add_wheel((*event).wheel);
        const bool right = ((*event).buttons & 0x02) != 0;
        const bool right_pressed = right && !right_down;
        right_down = right;
        if (apply(*event)) {
            clicked = true;
            click_x = cursor_x;
            click_y = cursor_y;
        }
        if (right_pressed) input::add_right_click(cursor_x, cursor_y);
    }
    bool dragged = false;
    if (thumb_drag.active) {
        if (!left_down) end_thumb_drag();
        else if (cursor_y != thumb_drag.last_y) {
            thumb_drag.last_y = cursor_y;
            click_x = thumb_drag.bar_x;
            click_y = scrollbar::drag_click_y(cursor_y, thumb_drag.grab,
                          thumb_drag.track_top, static_cast<std::size_t>(thumb_drag.track_h));
            clicked = true;
            dragged = true;
        }
    }
    fx::px = cursor_x; fx::py = cursor_y; fx::pdown = left_down;
    if (moved) {
        if (!thumb_drag.active) fx::on_move();   // fade the hover highlight in/out
        refresh();
    }
    if (clicked && !dragged && fx::cur >= 0) {   // show the press before the screen reacts
        fx::flash_pressed();
        overlay();
    }
    // While a window shows, its minimise button and the bottom-bar buttons are
    // handled here, so no app has to know about them (see windows.hpp). The
    // window comes back by itself when it is shown again; the click is spent.
    if (clicked && !dragged && wm::cur >= 0 && wm::action_hook) {
        const int action = wm::click_action(click_x, click_y);
        if (action != wm::NO_ACTION) {
            if (thumb_drag.active) end_thumb_drag();
            clicked = false;
            wm::action_hook(action);
        }
    }
    return clicked;
}

inline void install() {
    surface::set_present_hook(on_present);
    fx::after_paint = restore_after_paint;
    input::set_mouse_sink(service);
}

} // namespace pointer
} // namespace desktop_shell
