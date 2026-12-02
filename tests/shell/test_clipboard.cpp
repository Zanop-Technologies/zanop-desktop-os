#include "../../shell/src/clipboard.hpp"
#include <cstdio>
#include <cstring>
using namespace desktop_shell::clipboard;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static bool cn(const char* n, unsigned k, const char* want) {
    char out[48];
    return copy_name(n, k, out, sizeof(out)) && std::strcmp(out, want) == 0;
}
int main() {
    CHECK(!has_contents());
    CHECK(!set_text("", 0));
    CHECK(!has_contents());
    CHECK(set_text("12+3*4 = 24 !?#", 15));
    CHECK(has_contents() && current.kind == Kind::Text);
    CHECK(std::strcmp(current.text, "12+3*4 = 24 !?#") == 0 && current.text_length == 15);
    char big[400]; std::memset(big, 'x', sizeof(big));
    CHECK(set_text(big, sizeof(big)) && current.text_length == TEXT_CAPACITY - 1);
    CHECK(set_entry("/home/a.txt", false));
    CHECK(current.kind == Kind::Entry && !current.is_directory && std::strcmp(current.path, "/home/a.txt") == 0);
    CHECK(current.text_length == 0);               // a new copy replaces the old one
    CHECK(set_entry("/home", true) && current.is_directory);
    CHECK(!set_entry("", false));
    CHECK(current.entry_count == 1 || !has_contents());   // the failed copy left the old one
    begin_entries();
    CHECK(add_entry("/a.txt", false) && add_entry("/docs", true) && add_entry("/b.txt", false));
    CHECK(current.entry_count == 3 && current.directories[1] && !current.directories[2]);
    CHECK(std::strcmp(current.paths[2], "/b.txt") == 0 && std::strcmp(current.path, "/a.txt") == 0);
    CHECK(!add_entry("", false) && current.entry_count == 3);
    for (unsigned i = 3; i < MAX_ENTRIES; ++i) CHECK(add_entry("/x", false));
    CHECK(!add_entry("/overflow", false) && current.entry_count == MAX_ENTRIES);
    CHECK(set_entry("/one", false) && current.entry_count == 1);
    char longp[80]; std::memset(longp, 'a', 79); longp[79] = 0;
    CHECK(!set_entry(longp, false));
    clear();
    CHECK(!has_contents());

    CHECK(std::strcmp(base_name("/home/a.txt"), "a.txt") == 0);
    CHECK(std::strcmp(base_name("/home"), "home") == 0);
    CHECK(std::strcmp(base_name("/"), "/") == 0);
    CHECK(std::strcmp(base_name("name"), "name") == 0);

    CHECK(is_inside("/a/b", "/a"));
    CHECK(is_inside("/a", "/a"));
    CHECK(!is_inside("/ab", "/a"));
    CHECK(is_inside("/anything", "/"));
    CHECK(!is_inside("/a", "/a/b"));
    CHECK(is_inside("/a/b/c", "/a/"));

    CHECK(cn("a.txt", 1, "a_copy.txt"));
    CHECK(cn("a.txt", 2, "a_copy2.txt"));
    CHECK(cn("a.txt", 12, "a_copy12.txt"));
    CHECK(cn("noext", 1, "noext_copy"));
    CHECK(cn(".hidden", 1, ".hidden_copy"));
    CHECK(cn("a.b.c", 3, "a.b_copy3.c"));
    char tiny[8];
    CHECK(!copy_name("longname.txt", 1, tiny, sizeof(tiny)));
    CHECK(copy_name("a", 1, tiny, sizeof(tiny)));  // "a_copy" = 6 + NUL fits in 8

    CHECK(valid_entry_name("notes-1_a.txt"));
    CHECK(!valid_entry_name(""));
    CHECK(!valid_entry_name("."));
    CHECK(!valid_entry_name(".."));
    CHECK(!valid_entry_name("a/b"));
    CHECK(!valid_entry_name("a b"));
    CHECK(!valid_entry_name("abcdefghijklmnopqrstuvwxyz"));
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails != 0;
}
