#pragma once
#include "types.hpp"
#include "arrow_keys.hpp"

// Central input adapter for the desktop shell. It keeps keyboard and
// PS/2 mouse callers independent of the kernel driver namespaces.
//
// NOTE: the wrapped functions below assume the kernel's keyboard
// driver lives in `Drivers::Keyboard::` with this signature -- this
// is UNVERIFIED as of this file's writing (the real current
// keyboard.hpp hasn't been confirmed this session). If it differs,
// only this file needs to change, not every caller.

namespace input {

// Pseudo-scancode returned by read_scancode()/try_read_scancode() when the
// mouse was clicked; the position is in last_click_x()/last_click_y(). It has
// the high bit set, so scancode_to_ascii() ignores it like a key release.
constexpr std::uint8_t SC_MOUSE_CLICK = 0xFE;

// Pseudo-scancodes for one notch of the mouse wheel. Like SC_MOUSE_CLICK they
// have the high bit set, so screens that do not scroll ignore them as they
// ignore a key release.
constexpr std::uint8_t SC_WHEEL_UP = 0xFD;
constexpr std::uint8_t SC_WHEEL_DOWN = 0xFC;

// Pseudo-scancode for a press of the right mouse button; the position is in
// last_click_x()/last_click_y() as for SC_MOUSE_CLICK. Screens that do not use
// the right button ignore it.
constexpr std::uint8_t SC_MOUSE_RIGHT = 0xFB;

// Pseudo-scancode asking the running app to redraw: its window moved or changed
// size, so it must draw it again and work out where its buttons now are. It is
// delivered once per request_redraw(). Apps that do not know it ignore it like
// any unused key, which makes most of them redraw anyway.
constexpr std::uint8_t SC_REDRAW = 0xFA;
void request_redraw();

// The mouse sink is called whenever a screen waits for or polls the keyboard;
// it moves the pointer and returns true (with the click position) on a click.
using MouseSink = bool (*)(int& click_x, int& click_y);
void set_mouse_sink(MouseSink sink);
int last_click_x();
int last_click_y();

// Ctrl+C, Ctrl+V and Ctrl+X: while Ctrl is held, scancode_to_ascii() returns
// these control codes instead of the letter (as terminals do), so every text
// screen can offer copy, paste and cut. Other Ctrl+letter combinations return
// nothing. Ctrl is tracked from the scancodes read by read_scancode() and
// try_read_scancode().
constexpr char KEY_COPY = 3;
constexpr char KEY_PASTE = 22;
constexpr char KEY_CUT = 24;
constexpr char KEY_SELECT_ALL = 1;   // Ctrl+A
constexpr char KEY_FIND = 6;         // Ctrl+F: search
// Formatting shortcuts for the Notes editor. Codes are the usual control
// characters, except italic: Ctrl+I would be 9, which is the Tab key.
constexpr char KEY_BOLD = 2;         // Ctrl+B
constexpr char KEY_CENTER = 5;       // Ctrl+E
constexpr char KEY_LIST = 12;        // Ctrl+L
constexpr char KEY_RIGHT_ALIGN = 18; // Ctrl+R
constexpr char KEY_HEADING = 20;     // Ctrl+T
constexpr char KEY_UNDERLINE = 21;   // Ctrl+U
constexpr char KEY_ITALIC = 29;      // Ctrl+I
bool ctrl_held();

std::uint8_t read_scancode();                    // blocks until a key event or a click
std::optional<std::uint8_t> try_read_scancode();  // non-blocking
std::optional<char> scancode_to_ascii(std::uint8_t code);

struct MouseEvent {
	int delta_x;
	int delta_y;
	std::uint8_t buttons;
	int wheel; // positive = scroll down
};

// Called by the mouse sink with the wheel movement of each packet; the notches
// are handed out one at a time by read_scancode()/try_read_scancode().
void add_wheel(int notches);

// Called by the mouse sink when the right button is pressed at (x, y).
void add_right_click(int x, int y);

// Arrow keys arrive as an 0xE0 prefix byte followed by a second scancode (see
// arrow_keys.hpp). Pass EVERY scancode a screen reads to this, in order; it
// returns the arrow when one is pressed and nullopt for anything else.
std::optional<ArrowKey> decode_arrow_key(std::uint8_t scancode);
std::optional<MouseEvent> try_read_mouse_event();
bool mouse_available();
std::uint8_t mouse_init_error();

} // namespace input