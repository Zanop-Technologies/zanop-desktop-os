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

std::uint8_t read_scancode() {
    while (true) {
        if (auto code = Drivers::Keyboard::try_read_scancode()) return *code;
        if (poll_mouse()) return SC_MOUSE_CLICK;
        if (auto right = take_right()) return right;
        if (auto wheel = take_wheel()) return wheel;
        __asm__ volatile("hlt"); // any interrupt (keyboard, mouse, timer) wakes us
    }
}

std::optional<std::uint8_t> try_read_scancode() {
    if (auto code = Drivers::Keyboard::try_read_scancode()) return code;
    if (poll_mouse()) return SC_MOUSE_CLICK;
    if (auto right = take_right()) return right;
    if (auto wheel = take_wheel()) return wheel;
    return std::nullopt;
}

std::optional<char> scancode_to_ascii(std::uint8_t code) {
    return Drivers::Keyboard::scancode_to_ascii(code);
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