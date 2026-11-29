#pragma once
// Decodes the arrow keys from raw PS/2 scancodes (scan code set 1).
//
// An arrow key does not send one scancode: it sends the prefix 0xE0 followed
// by 0x48 (Up), 0x50 (Down), 0x4B (Left) or 0x4D (Right) when pressed, and
// 0xE0 followed by the same code with bit 7 set when released. The kernel's
// keyboard driver hands every byte through unchanged, so this feeds them one
// at a time and reports an arrow only on the press.
//
// Header-only with no dependencies, so it also builds as a normal program for
// the host tests in tests/input/test_arrow_keys.cpp.

namespace input {

enum class ArrowKey { Up, Down, Left, Right };

class ArrowDecoder {
public:
    // Feed every scancode, in order. Returns the arrow that was just pressed,
    // or false for anything else (ordinary keys, key releases, the prefix).
    bool feed(unsigned char scancode, ArrowKey& out) {
        if (scancode == 0xE0) { saw_prefix_ = true; return false; }
        const bool prefixed = saw_prefix_;
        saw_prefix_ = false;
        if (!prefixed) return false;
        switch (scancode) {
        case 0x48: out = ArrowKey::Up; return true;
        case 0x50: out = ArrowKey::Down; return true;
        case 0x4B: out = ArrowKey::Left; return true;
        case 0x4D: out = ArrowKey::Right; return true;
        default: return false;        // other extended keys and every release
        }
    }

private:
    bool saw_prefix_ = false;
};

} // namespace input
