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
    // Dragging the thumb: 200px track, 16 rows of which 8 show -> thumb 100px.
    CHECK(thumb_hit(50, 40, 200, 16, 8, 0) && thumb_hit(139, 40, 200, 16, 8, 0));
    CHECK(!thumb_hit(140, 40, 200, 16, 8, 0) && !thumb_hit(39, 40, 200, 16, 8, 0));
    CHECK(!thumb_hit(50, 40, 200, 8, 8, 0));                 // nothing to scroll
    CHECK(thumb_hit(200, 40, 200, 16, 8, 8) && !thumb_hit(60, 40, 200, 16, 8, 8));
    CHECK(thumb_grab(90, 40, 200, 16, 8, 0) == 0);           // grabbed at the centre
    CHECK(thumb_grab(60, 40, 200, 16, 8, 0) == -30);
    CHECK(drag_click_y(100, 0, 40, 200) == 100);
    CHECK(drag_click_y(100, -30, 40, 200) == 130);           // pointer above centre: thumb centre below
    CHECK(drag_click_y(0, 0, 40, 200) == 40);                // clamped into the track
    CHECK(drag_click_y(900, 0, 40, 200) == 239);
    // Grab the thumb 30px above its centre, move the pointer 50px down: the
    // thumb moves 50px, never jumping to centre under the pointer.
    {
        const int grab = thumb_grab(60, 40, 200, 16, 8, 0);
        const int y = drag_click_y(60 + 50, grab, 40, 200);
        const std::size_t f = first_for_click(200, 16, 8, static_cast<std::size_t>(y - 40));
        CHECK(thumb_offset(200, 16, 8, f) >= 45 && thumb_offset(200, 16, 8, f) <= 55);
    }
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails != 0;
}
