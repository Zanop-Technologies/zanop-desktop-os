#include "../../shell/src/drag_drop.hpp"
#include <cstdio>
#include <cstring>
using namespace desktop_shell::drag_drop;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static bool parent_is(const char* path, const char* want) {
    char out[48];
    return parent_of(path, out, sizeof(out)) && std::strcmp(out, want) == 0;
}
int main() {
    // A press only becomes a drag after the pointer has really travelled.
    CHECK(!moved_far_enough(100, 100, 100, 100));
    CHECK(!moved_far_enough(100, 100, 105, 95));
    CHECK(moved_far_enough(100, 100, 106, 100));
    CHECK(moved_far_enough(100, 100, 100, 94));
    CHECK(moved_far_enough(100, 100, 40, 160));

    CHECK(parent_is("/a", "/"));
    CHECK(parent_is("/a/b", "/a"));
    CHECK(parent_is("/home/Desktop/x.txt", "/home/Desktop"));
    CHECK(parent_is("/a/b/", "/a"));
    char out[4];
    CHECK(!parent_of("/", out, sizeof(out)));
    CHECK(!parent_of("/home/Desktop/x.txt", out, sizeof(out)));   // does not fit
    CHECK(parent_of("/a", out, sizeof(out)) && out[0] == '/' && out[1] == '\0');

    CHECK(same_path("/a/b", "/a/b/"));
    CHECK(same_path("/", "/"));
    CHECK(!same_path("/a", "/ab"));

    // Moves that work.
    CHECK(check_move("/home/a.txt", false, "/home/Desktop") == Verdict::Ok);
    CHECK(check_move("/home/Desktop/a.txt", false, "/home") == Verdict::Ok);
    CHECK(check_move("/home/Documents", true, "/home/Desktop") == Verdict::Ok);
    CHECK(check_move("/a.txt", false, "/home") == Verdict::Ok);
    CHECK(check_move("/home/a", true, "/home/ab") == Verdict::Ok);          // a name prefix is not inside

    // Refused.
    CHECK(check_move("/home/a.txt", false, "/home") == Verdict::SameFolder);
    CHECK(check_move("/home/a.txt", false, "/home/") == Verdict::SameFolder);
    CHECK(check_move("/a.txt", false, "/") == Verdict::SameFolder);
    CHECK(check_move("/home/a", true, "/home/a") == Verdict::IntoItself);
    CHECK(check_move("/home/a", true, "/home/a/b/c") == Verdict::IntoItself);
    CHECK(check_move("/home/a.txt", false, "/system") == Verdict::Protected);
    CHECK(check_move("/home/a.txt", false, "/system/boot") == Verdict::Protected);
    CHECK(check_move("/system/PINS.CFG", false, "/home") == Verdict::Protected);
    CHECK(check_move("/", true, "/home") == Verdict::BadPath);
    CHECK(check_move("home/a", false, "/home") == Verdict::BadPath);
    CHECK(check_move("/home/a", false, "home") == Verdict::BadPath);

    CHECK(refusal(Verdict::SameFolder)[0] == '!' && refusal(Verdict::IntoItself)[0] == '!');
    CHECK(refusal(Verdict::Ok)[0] != '!');

    std::printf("drag_drop: %d checks, %d failures\n", checks, fails);
    return fails == 0 ? 0 : 1;
}
