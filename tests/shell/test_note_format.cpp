#include "../../shell/src/note_format.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace desktop_shell;
using namespace desktop_shell::note_format;

static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

struct Note {
    char text[256] = {};
    std::size_t length = 0, cursor = 0;
    selection::Range sel;
    explicit Note(const char* s = "") { length = std::strlen(s); std::memcpy(text, s, length + 1); cursor = length; }
    bool is(const char* s) const { return std::strcmp(text, s) == 0 && std::strlen(text) == length; }
};

static unsigned short st(const char* text, std::size_t i) {
    unsigned short style[256];
    analyze(text, std::strlen(text), style);
    return style[i];
}

int main() {
    // ---- analysis
    CHECK(st("a **bo** c", 0) == 0);
    CHECK(st("a **bo** c", 2) == DIM && st("a **bo** c", 3) == DIM);
    CHECK(st("a **bo** c", 4) == BOLD && st("a **bo** c", 5) == BOLD);
    CHECK(st("a **bo** c", 6) == DIM && st("a **bo** c", 8) == 0);
    CHECK(st("*it* x", 1) == ITALIC && st("*it* x", 0) == DIM);
    CHECK(st("__un__", 2) == UNDERLINE);
    CHECK(st("a **open", 3) == 0);                 // no closing mark: stays literal
    CHECK(st("a * b", 2) == 0);
    CHECK(st("**b *i* b**", 5) == (BOLD | ITALIC));
    CHECK(st("**b *i* b**", 8) == BOLD && st("**b *i* b**", 9) == DIM);
    CHECK(st("**b\nc**", 5) == 0);                 // marks do not cross a line
    CHECK(st("= Title", 0) == DIM && st("= Title", 2) == (HEAD1 | BOLD | UNDERLINE));
    CHECK(st("== Sub", 3) == (HEAD2 | BOLD));
    CHECK(st("- item", 0) == MARKER && st("- item", 2) == 0);
    CHECK(st("12. x", 0) == MARKER && st("12. x", 2) == MARKER && st("12. x", 4) == 0);
    CHECK(st("-no", 0) == 0 && st("=no", 0) == 0);
    CHECK(st(":c: hi", 0) == DIM && st(":c: hi", 3) == DIM && st(":c: hi", 4) == 0);
    CHECK(st(":c: = T", 4) == DIM && st(":c: = T", 6) == (HEAD1 | BOLD | UNDERLINE));
    CHECK(st("see http://a.b/c x", 4) == (LINK | UNDERLINE) && st("see http://a.b/c x", 16) == 0);
    CHECK(st("see WWW.X.COM", 4) == (LINK | UNDERLINE));
    CHECK(st("xhttp://a", 1) == 0);                // must start a word
    CHECK(st("a\n**b**", 3) == DIM && st("a\n**b**", 4) == BOLD);

    // ---- line info and alignment
    {
        const char* t = "x\n:r: - hi";
        CHECK(line_align(t, std::strlen(t), 2) == Align::Right);
        LineInfo i = parse_line(t, std::strlen(t), 2);
        CHECK(i.bullet && i.align_len == 4 && i.body == 6);
        CHECK(line_align(t, std::strlen(t), 0) == Align::Left);
        CHECK(line_start(t, 7) == 2 && line_end(t, std::strlen(t), 0) == 1);
    }

    // ---- links
    {
        const char* t = "go http://a.b now";
        std::size_t f = 0, l = 0;
        CHECK(link_at(t, std::strlen(t), 5, f, l) && f == 3 && l == 13);
        CHECK(!link_at(t, std::strlen(t), 1, f, l) && !link_at(t, std::strlen(t), 14, f, l));
    }

    // ---- inline toggle
    {
        Note n("hello world");
        n.sel.start(6); n.sel.extend(11); n.cursor = 11;
        CHECK(toggle_inline(n.text, n.length, 256, n.cursor, n.sel, "**"));
        CHECK(n.is("hello **world**") && n.sel.lo() == 8 && n.sel.hi() == 13);
        CHECK(toggle_inline(n.text, n.length, 256, n.cursor, n.sel, "**"));      // off again
        CHECK(n.is("hello world") && n.sel.lo() == 6 && n.sel.hi() == 11);
        CHECK(toggle_inline(n.text, n.length, 256, n.cursor, n.sel, "*"));
        CHECK(n.is("hello *world*"));
        n.sel.start(6); n.sel.extend(13);                                         // marks inside the selection
        CHECK(toggle_inline(n.text, n.length, 256, n.cursor, n.sel, "*"));
        CHECK(n.is("hello world") && n.sel.lo() == 6 && n.sel.hi() == 11);
    }
    {
        Note n("ab");
        n.cursor = 1;
        CHECK(toggle_inline(n.text, n.length, 256, n.cursor, n.sel, "__"));      // nothing selected
        CHECK(n.is("a____b") && n.cursor == 3);
    }
    {
        // Typing between a pair, then pressing the shortcut again, steps out of it.
        Note n("");
        CHECK(toggle_inline(n.text, n.length, 256, n.cursor, n.sel, "**"));
        CHECK(n.is("****") && n.cursor == 2);
        n.text[2] = 'x'; n.text[3] = '*'; n.text[4] = '*'; n.text[5] = '\0'; n.length = 5; n.cursor = 3;   // "**x|**"
        CHECK(toggle_inline(n.text, n.length, 256, n.cursor, n.sel, "**"));
        CHECK(n.is("**x**") && n.cursor == 5);
        CHECK(toggle_inline(n.text, n.length, 256, n.cursor, n.sel, "**"));      // a new pair after it
        CHECK(n.is("**x******") && n.cursor == 7);
    }
    {
        Note n("abc");
        n.sel.start(0); n.sel.extend(3);
        CHECK(!toggle_inline(n.text, n.length, 6, n.cursor, n.sel, "**"));       // would not fit
        CHECK(n.is("abc"));
    }

    // ---- line marks
    {
        Note n("one\ntwo");
        n.cursor = 5;
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Heading1));
        CHECK(n.is("one\n= two") && n.cursor == 7);
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Heading2));   // switch level
        CHECK(n.is("one\n== two"));
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Heading2));   // off
        CHECK(n.is("one\ntwo"));
    }
    {
        Note n("a\nb\nc");
        n.sel.start(0); n.sel.extend(5); n.cursor = 5;
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Bullet));
        CHECK(n.is("- a\n- b\n- c"));
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Numbered));
        CHECK(n.is("1. a\n2. b\n3. c"));
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Numbered));
        CHECK(n.is("a\nb\nc"));
    }
    {
        Note n("hi");
        n.cursor = 0;
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Center));
        CHECK(n.is(":c: hi"));
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Right));
        CHECK(n.is(":r: hi"));
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Right));
        CHECK(n.is("hi"));
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Center));
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Left));
        CHECK(n.is("hi"));
        n.cursor = 2;
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Bullet));
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Center));
        CHECK(n.is(":c: - hi"));
        CHECK(toggle_line(n.text, n.length, 256, n.cursor, n.sel, LineKind::Heading1)); // keeps the alignment
        CHECK(n.is(":c: = hi"));
    }

    // ---- Enter in a list
    {
        Note n("- one");
        CHECK(continue_list(n.text, n.length, 256, n.cursor, n.sel));
        CHECK(n.is("- one\n- ") && n.cursor == n.length);
        CHECK(continue_list(n.text, n.length, 256, n.cursor, n.sel));             // empty item ends the list
        CHECK(n.is("- one\n") && n.cursor == n.length);
    }
    {
        Note n("9. nine");
        CHECK(continue_list(n.text, n.length, 256, n.cursor, n.sel));
        CHECK(n.is("9. nine\n10. ") && n.cursor == n.length);
        Note plain("no list");
        CHECK(!continue_list(plain.text, plain.length, 256, plain.cursor, plain.sel));
        Note mid("- ab");
        mid.cursor = 3;
        CHECK(!continue_list(mid.text, mid.length, 256, mid.cursor, mid.sel));    // not at the line end
        Note al(":c: - x");
        CHECK(continue_list(al.text, al.length, 256, al.cursor, al.sel));
        CHECK(al.is(":c: - x\n:c: - "));
    }
    std::printf("%d note_format checks passed\n", checks);
}
