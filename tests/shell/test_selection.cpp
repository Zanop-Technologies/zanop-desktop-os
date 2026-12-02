// Host test for shell/src/selection.hpp:  g++ -std=c++20 -I. tests/shell/test_selection.cpp
#include "../../shell/src/selection.hpp"
#include <cstdio>
#include <cstring>

using namespace desktop_shell::selection;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
    Marks m;
    CHECK(m.total(10) == 0);
    m.set_range(5, 2);
    CHECK(m.total(10) == 4 && m.get(2) && m.get(5) && !m.get(1) && !m.get(6));
    m.set_range(7, 7);
    CHECK(m.total(10) == 1 && m.get(7) && !m.get(5));
    m.toggle(3);
    CHECK(m.total(10) == 2);
    m.toggle(3);
    CHECK(m.total(10) == 1);
    m.select_all(6);
    CHECK(m.total(10) == 6 && !m.get(6));
    CHECK(m.total(4) == 4);
    m.clear();
    CHECK(m.total(10) == 0);
    m.set(MAX_MARKS + 5, true);
    CHECK(!m.get(MAX_MARKS + 5));
    m.set_range(MAX_MARKS - 2, MAX_MARKS + 40);
    CHECK(m.total(MAX_MARKS) == 2);

    CHECK(row_at(100, 120, 32, 8) == 0);
    CHECK(row_at(120, 120, 32, 8) == 0);
    CHECK(row_at(152, 120, 32, 8) == 1);
    CHECK(row_at(1000, 120, 32, 8) == 7);
    CHECK(row_at(500, 120, 32, 3) == 2);
    CHECK(row_at(500, 120, 32, 0) == 0);

    Range r;
    CHECK(r.empty() && r.length() == 0);
    r.start(4);
    CHECK(r.empty());
    r.extend(9);
    CHECK(!r.empty() && r.lo() == 4 && r.hi() == 9 && r.length() == 5);
    CHECK(r.contains(4) && r.contains(8) && !r.contains(9) && !r.contains(3));
    r.extend(1);                         // dragging back past the start
    CHECK(r.lo() == 1 && r.hi() == 4 && r.length() == 3);
    r.select_all(12);
    CHECK(r.lo() == 0 && r.hi() == 12);
    r.clamp(5);
    CHECK(r.hi() == 5);
    r.clear();
    CHECK(r.empty());
    r.select_all(0);
    CHECK(r.empty());

    char text[32] = "hello big world";
    std::size_t n = std::strlen(text);
    Range s;
    s.start(5);
    s.extend(9);                         // " big"
    n = erase(text, n, s);
    CHECK(n == 11 && std::strcmp(text, "hello world") == 0);
    CHECK(s.empty() && s.caret == 5);
    s.start(6);
    s.extend(40);                        // past the end is clipped
    n = erase(text, n, s);
    CHECK(std::strcmp(text, "hello ") == 0 && n == 6);
    n = erase(text, n, s);               // nothing selected: unchanged
    CHECK(n == 6);

    std::printf(failures ? "%d FAILED\n" : "all selection checks passed\n", failures);
    return failures ? 1 : 0;
}
