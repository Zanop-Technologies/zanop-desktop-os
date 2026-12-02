#include "../../shell/src/scrollbar.hpp"
#include <cstdio>
using namespace desktop_shell::scrollbar;
static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int main() {
    CHECK(max_first(20, 8) == 12);
    CHECK(max_first(5, 8) == 0);
    CHECK(max_first(8, 8) == 0);
    CHECK(thumb_height(200, 8, 8) == 200);
    CHECK(thumb_height(200, 16, 8) == 100);
    CHECK(thumb_height(200, 1000, 8) == MIN_THUMB);
    CHECK(thumb_offset(200, 16, 8, 0) == 0);
    CHECK(thumb_offset(200, 16, 8, 8) == 100);
    CHECK(thumb_offset(200, 16, 8, 99) == 100);
    CHECK(thumb_offset(200, 5, 8, 0) == 0);
    CHECK(first_for_click(200, 16, 8, 0) == 0);
    CHECK(first_for_click(200, 16, 8, 199) == 8);
    CHECK(first_for_click(200, 16, 8, 100) == 4);
    CHECK(first_for_click(200, 5, 8, 100) == 0);
    for (std::size_t total = 9; total < 60; ++total)
        for (std::size_t off = 0; off < 212; ++off) {
            std::size_t f = first_for_click(212, total, 8, off);
            CHECK(f <= max_first(total, 8));
            CHECK(thumb_offset(212, total, 8, f) + thumb_height(212, total, 8) <= 212);
        }
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails != 0;
}
