// Host test for the Notes file naming rules:
//   g++ -std=c++20 -Wall -Wextra -Ishell/src tests/notes/test_notes_files.cpp -o /tmp/test_notes && /tmp/test_notes
#include "notes_files.hpp"
#include <cstdio>
#include <cstring>

using namespace desktop_shell::notes_files;

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    // extension
    CHECK(has_txt_extension("note.txt"));
    CHECK(has_txt_extension("NOTE.TXT"));
    CHECK(has_txt_extension("a.TxT"));
    CHECK(!has_txt_extension(".txt"));
    CHECK(!has_txt_extension("txt"));
    CHECK(!has_txt_extension("note.txt.bak"));
    CHECK(!has_txt_extension("note.text"));
    CHECK(!has_txt_extension(""));

    // valid base names
    CHECK(valid_base_name("note"));
    CHECK(valid_base_name("Meeting-1_a"));
    CHECK(valid_base_name("abcdefghijkl"));          // 12 = limit
    CHECK(!valid_base_name("abcdefghijklm"));        // 13
    CHECK(!valid_base_name(""));
    CHECK(!valid_base_name("a b"));
    CHECK(!valid_base_name("a.b"));
    CHECK(!valid_base_name("a/b"));
    CHECK(!valid_base_name("..")); 
    CHECK(!valid_base_name("na\xC3\xA9"));

    // make_file_name / base_name
    char out[NAME_CAPACITY];
    CHECK(make_file_name("todo", out, sizeof(out)) && std::strcmp(out, "todo.txt") == 0);
    CHECK(!make_file_name("bad name", out, sizeof(out)));
    CHECK(!make_file_name("todo", out, 8));          // needs 9 bytes
    CHECK(make_file_name("todo", out, 9));
    base_name("todo.txt", out, sizeof(out));
    CHECK(std::strcmp(out, "todo") == 0);
    base_name("TODO.TXT", out, sizeof(out));
    CHECK(std::strcmp(out, "TODO") == 0);
    base_name("plain", out, sizeof(out));
    CHECK(std::strcmp(out, "plain") == 0);
    base_name("longname.txt", out, 5);               // truncates safely
    CHECK(std::strcmp(out, "long") == 0);

    // comparisons
    CHECK(equal_ignore_case("Note.TXT", "note.txt"));
    CHECK(!equal_ignore_case("note.txt", "note2.txt"));
    CHECK(compare_ignore_case("a", "B") < 0);
    CHECK(compare_ignore_case("b", "A") > 0);
    CHECK(compare_ignore_case("same", "SAME") == 0);

    // sorting
    char names[5][NAME_CAPACITY] = {"zeta.txt", "Alpha.txt", "note.txt", "beta.txt", "Note2.txt"};
    sort_names(names, 5);
    CHECK(std::strcmp(names[0], "Alpha.txt") == 0);
    CHECK(std::strcmp(names[1], "beta.txt") == 0);
    CHECK(std::strcmp(names[2], "note.txt") == 0);
    CHECK(std::strcmp(names[3], "Note2.txt") == 0);
    CHECK(std::strcmp(names[4], "zeta.txt") == 0);
    CHECK(find_name(names, 5, "NOTE.TXT") == 2);
    CHECK(find_name(names, 5, "missing.txt") == -1);
    sort_names(names, 0);                              // empty and single lists are fine
    sort_names(names, 1);

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
