#include <cstddef>
#include <cstdint>
#include "pin_layout.hpp"
#include <cstdio>
using namespace pin_layout;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
int main() {
    // Slots match the original fixed grid.
    CHECK(slot_x(0) == 32 && slot_y(0) == 86);
    CHECK(slot_x(3) == 32 && slot_y(3) == 350);
    CHECK(slot_x(4) == 132 && slot_y(4) == 86);
    CHECK(slot_x(7) == 132 && slot_y(7) == 350);
    // Slots never repeat.
    for (std::size_t a = 0; a < 12; ++a)
        for (std::size_t b = a + 1; b < 12; ++b)
            CHECK(slot_x(a) != slot_x(b) || slot_y(a) != slot_y(b));
    // Save/load round trip for every mask.
    const unsigned all = 0xFF;
    for (unsigned m = 0; m <= all; ++m) {
        std::uint8_t buf[FILE_SIZE];
        encode(m, all, buf);
        unsigned got = 0xFFFF;
        CHECK(decode(buf, sizeof buf, all, got) && got == m);
    }
    // Damaged data is refused and leaves the mask alone.
    std::uint8_t buf[FILE_SIZE];
    encode(0x35, all, buf);
    unsigned keep = 123;
    buf[5] ^= 1;      CHECK(!decode(buf, sizeof buf, all, keep) && keep == 123);
    encode(0x35, all, buf); buf[0] = 'X'; CHECK(!decode(buf, sizeof buf, all, keep));
    encode(0x35, all, buf); CHECK(!decode(buf, 5, all, keep));
    CHECK(!decode(nullptr, 0, all, keep));
    std::printf("%s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
