#include "../../shell/src/clock_offset.hpp"
#include <cassert>
#include <cstdio>

int main() {
    using namespace desktop_shell::clock_offset;
    unsigned char data[SIZE]{};
    int decoded = 0;
    for (int n = MIN; n <= MAX; n += STEP) {
        assert(encode(n, data)); assert(decode(data, decoded)); assert(decoded == n);
        for (unsigned i = 0; i < SIZE; ++i) {
            data[i] ^= 1; assert(!decode(data, decoded)); data[i] ^= 1;
        }
    }
    assert(!encode(MIN - STEP, data)); assert(!encode(MAX + STEP, data)); assert(!encode(1, data));
    std::puts("105 offset round-trips, 630 corruption checks, 3 invalid values passed");
}
