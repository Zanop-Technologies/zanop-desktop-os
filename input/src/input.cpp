#include "input.hpp"
#include "../../../zanop-kernel/src/drivers/keyboard.hpp"
#include "../../../zanop-kernel/src/drivers/mouse.hpp"

namespace input {

namespace {
MouseSink mouse_sink = nullptr;
int click_x = 0;
int click_y = 0;
int pending_wheel = 0; // notches not yet returned; positive = down
bool pending_right = false;
int right_x = 0;
int right_y = 0;

bool ctrl_is_down = false;

// The next keyboard scancode, remembering whether Ctrl is held.
std::optional<std::uint8_t> keyboard_event() {
    auto code = Drivers::Keyboard::try_read_scancode();
    if (code) {
        if (*code == 0x1D) ctrl_is_down = true;        // Ctrl pressed
        else if (*code == 0x9D) ctrl_is_down = false;  // Ctrl released
    }
    return code;
}

bool poll_mouse() {
    return mouse_sink != nullptr && mouse_sink(click_x, click_y);
}

// A pending right-button press as a pseudo-scancode, or 0 if none.
std::uint8_t take_right() {
    if (!pending_right) return 0;
    pending_right = false;
    click_x = right_x;
    click_y = right_y;
    return SC_MOUSE_RIGHT;
}

// One wheel notch as a pseudo-scancode, or 0 if none is waiting.
std::uint8_t take_wheel() {
    if (pending_wheel > 0) { --pending_wheel; return SC_WHEEL_DOWN; }
    if (pending_wheel < 0) { ++pending_wheel; return SC_WHEEL_UP; }
    return 0;
}
} // namespace

void add_right_click(int x, int y) {
    pending_right = true;
    right_x = x;
    right_y = y;
}

void add_wheel(int notches) {
    pending_wheel += notches;
    if (pending_wheel > 32) pending_wheel = 32;
    if (pending_wheel < -32) pending_wheel = -32;
}

void set_mouse_sink(MouseSink sink) { mouse_sink = sink; }
int last_click_x() { return click_x; }
int last_click_y() { return click_y; }

static bool redraw_requested = false;
void request_redraw() { redraw_requested = true; }
static std::uint8_t take_redraw() {
    if (!redraw_requested) return 0;
    redraw_requested = false;
    return SC_REDRAW;
}

std::uint8_t read_scancode() {
    while (true) {
        if (auto code = keyboard_event()) return *code;
        if (poll_mouse()) return SC_MOUSE_CLICK;
        if (auto right = take_right()) return right;
        if (auto wheel = take_wheel()) return wheel;
        if (auto redraw = take_redraw()) return redraw;
        __asm__ volatile("hlt"); // any interrupt (keyboard, mouse, timer) wakes us
    }
}

std::optional<std::uint8_t> try_read_scancode() {
    if (auto code = keyboard_event()) return code;
    if (poll_mouse()) return SC_MOUSE_CLICK;
    if (auto right = take_right()) return right;
    if (auto wheel = take_wheel()) return wheel;
    if (auto redraw = take_redraw()) return redraw;
    return std::nullopt;
}

bool ctrl_held() { return ctrl_is_down; }

std::optional<char> scancode_to_ascii(std::uint8_t code) {
    const auto ch = Drivers::Keyboard::scancode_to_ascii(code);
    if (ch && ctrl_is_down) {
        const char c = *ch;
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (letter) {
            const char lower = c >= 'a' ? c : static_cast<char>(c - 'A' + 'a');
            if (lower == 'c') return KEY_COPY;
            if (lower == 'v') return KEY_PASTE;
            if (lower == 'x') return KEY_CUT;
            if (lower == 'a') return KEY_SELECT_ALL;
            if (lower == 'f') return KEY_FIND;
            if (lower == 'b') return KEY_BOLD;
            if (lower == 'i') return KEY_ITALIC;
            if (lower == 'u') return KEY_UNDERLINE;
            if (lower == 'l') return KEY_LIST;
            if (lower == 'e') return KEY_CENTER;
            if (lower == 'r') return KEY_RIGHT_ALIGN;
            if (lower == 't') return KEY_HEADING;
            return std::nullopt;
        }
    }
    return ch;
}

std::optional<ArrowKey> decode_arrow_key(std::uint8_t scancode) {
    static ArrowDecoder decoder;
    ArrowKey key;
    if (decoder.feed(scancode, key)) return key;
    return std::nullopt;
}

std::optional<MouseEvent> try_read_mouse_event() {
    auto event = Drivers::Mouse::try_read_event();
    if (!event) return std::nullopt;
    return MouseEvent{(*event).delta_x, (*event).delta_y, (*event).buttons, (*event).wheel};
}

bool mouse_available() {
    return Drivers::Mouse::is_available();
}

std::uint8_t mouse_init_error() {
    return Drivers::Mouse::init_error();
}

} // namespace input