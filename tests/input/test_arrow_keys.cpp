// Host test for the arrow key decoder:
//   g++ -std=c++20 -Wall -Wextra -Iinput/src tests/input/test_arrow_keys.cpp -o /tmp/test_arrow && /tmp/test_arrow
#include "arrow_keys.hpp"
#include <cstdio>

using input::ArrowDecoder;
using input::ArrowKey;

static int failures = 0;
static int checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static bool press(ArrowDecoder& d, unsigned char prefix, unsigned char code, ArrowKey& k) {
    if (prefix) d.feed(prefix, k);
    return d.feed(code, k);
}

int main() {
    ArrowKey k = ArrowKey::Up;
    {   ArrowDecoder d;
        CHECK(press(d, 0xE0, 0x48, k) && k == ArrowKey::Up);
        CHECK(press(d, 0xE0, 0x50, k) && k == ArrowKey::Down);
        CHECK(press(d, 0xE0, 0x4B, k) && k == ArrowKey::Left);
        CHECK(press(d, 0xE0, 0x4D, k) && k == ArrowKey::Right);
    }
    {   ArrowDecoder d;                                   // releases are not arrows
        CHECK(!press(d, 0xE0, 0xC8, k));
        CHECK(!press(d, 0xE0, 0xD0, k));
        CHECK(!press(d, 0xE0, 0xCB, k));
        CHECK(!press(d, 0xE0, 0xCD, k));
    }
    {   ArrowDecoder d;                                   // keypad 8/2/4/6 without the prefix
        CHECK(!d.feed(0x48, k));
        CHECK(!d.feed(0x50, k));
        CHECK(!d.feed(0x4B, k));
        CHECK(!d.feed(0x4D, k));
    }
    {   ArrowDecoder d;                                   // other extended keys, fake shifts
        CHECK(!press(d, 0xE0, 0x2A, k));
        CHECK(!press(d, 0xE0, 0x47, k));                  // Home
        CHECK(!press(d, 0xE0, 0x53, k));                  // Delete
        CHECK(!press(d, 0xE0, 0x1D, k));                  // right Ctrl
        CHECK(!d.feed(0x1E, k));                          // 'a'
    }
    {   ArrowDecoder d;                                   // the prefix applies to one byte only
        d.feed(0xE0, k);
        CHECK(!d.feed(0x2A, k));
        CHECK(!d.feed(0x48, k));
    }
    {   ArrowDecoder d;                                   // 0xE0 0xE0 0x48 still gives Up
        d.feed(0xE0, k);
        CHECK(!d.feed(0xE0, k));
        CHECK(d.feed(0x48, k) && k == ArrowKey::Up);
    }
    {   ArrowDecoder d;                                   // full press/release/press sequence
        int arrows = 0;
        const unsigned char stream[] = {0xE0,0x48, 0xE0,0xC8, 0x1E, 0x9E, 0xE0,0x50, 0xE0,0xD0};
        for (unsigned char b : stream) if (d.feed(b, k)) ++arrows;
        CHECK(arrows == 2);
    }
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
