#include "../../shell/src/hit_regions.hpp"
#include <cassert>
#include <cstdio>

int main() {
    using namespace desktop_shell::fx;
    clear();
    assert(hot_at(0, 0) == -1 && !text_at(0, 0));
    add_text(10, 10, 80, 40);
    assert(text_at(10, 10) && text_at(89, 49));
    assert(!text_at(90, 49) && !text_at(89, 50));
    assert(hot_at(20, 20) == -1);
    add(20, 20, 10, 10);
    assert(hot_at(20, 20) == 1 && !text_at(20, 20));
    assert(text_at(30, 20));
    add_text(21, 21, 2, 2);
    assert(text_at(21, 21) && hot_at(21, 21) == -1);
    assert(region_at(-1, 21) == -1 && region_at(21, -1) == -1);
    clear();
    add(0, 0, 0, 10);
    assert(hot_count == 0);
    for (Size i = 0; i < MAX_HOT + 10; ++i) add(i, 0, 1, 1);
    assert(hot_count == MAX_HOT);
    assert(hot_at(static_cast<int>(MAX_HOT - 1), 0) == static_cast<int>(MAX_HOT - 1));
    assert(hot_at(static_cast<int>(MAX_HOT), 0) == -1);
    clear();
    assert(!text_at(21, 21) && hot_at(20, 20) == -1);
    std::puts("cursor hit-region regression tests passed");
}
