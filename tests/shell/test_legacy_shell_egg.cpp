// Host unit test for the hidden `con /user/MSCE.txt` memorial Easter egg in
// the ECMXS text shell (shell/src/legacy_shell.cpp). The real shell source is
// compiled against stubbed kernel services; output is captured through the
// emit sink that the graphical Terminal app normally provides.
//
// ZANOP_HOST_TEST compiles the animation's frame pacing out (fx.hpp touches
// I/O ports that do not exist on the host).
//
// NOTE: no libstdc++ headers here on purpose. The kernel's freestanding
// types.hpp typedefs max_align_t, which conflicts with <cstddef> once both
// are visible; fixed char buffers keep the test freestanding-clean like the
// shell itself.
//
// Build + run (from zanop-desktop-os/):
//   g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined
//       -DZANOP_HOST_TEST -I../zanop-kernel/src -I../zanop-kernel/src/shell
//       -Ishell/src tests/shell/test_legacy_shell_egg.cpp
//       shell/src/legacy_shell.cpp ../zanop-kernel/src/drivers/vga.cpp
//       -o /tmp/test_legacy_shell_egg && /tmp/test_legacy_shell_egg

#include <cassert>

#include "legacy_shell.hpp"
#include "fs/fs.hpp"
#include "process.hpp"
#include "auth/auth_shell.hpp"

// -- captured shell output ---------------------------------------------------
namespace {

constexpr unsigned MAX_LINES = 64;   // output() emits two entries per row
constexpr unsigned LINE_CAP = 80;
char lines[MAX_LINES][LINE_CAP];
unsigned line_count = 0;
char stream[MAX_LINES * LINE_CAP];   // everything concatenated, as seen on screen
unsigned stream_len = 0;

void collect(const char* text) {
    if (line_count >= MAX_LINES) return;  // should not happen with hlp only
    unsigned i = 0;
    for (; text[i] != '\0' && i < LINE_CAP - 1; ++i) lines[line_count][i] = text[i];
    lines[line_count][i] = '\0';
    ++line_count;
    for (i = 0; text[i] != '\0' && stream_len + 1 < sizeof(stream); ++i)
        stream[stream_len++] = text[i];
    stream[stream_len] = '\0';
}

// Substring search across the full captured output.
bool contains(const char* needle) {
    for (unsigned i = 0; stream[i] != '\0'; ++i) {
        unsigned j = 0;
        while (needle[j] != '\0' && stream[i + j] == needle[j]) ++j;
        if (needle[j] == '\0') return true;
    }
    return false;
}

// output() emits the text and then a separate "\n" line feed.
bool expect_row(unsigned& index, const char* text) {
    if (index + 1 >= line_count) return false;
    const bool text_ok = [&] {
        unsigned i = 0;
        while (text[i] != '\0' && text[i] == lines[index][i]) ++i;
        return text[i] == '\0' && lines[index][i] == '\0';
    }();
    ++index;
    const bool newline_ok = lines[index][0] == '\n' && lines[index][1] == '\0';
    ++index;
    return text_ok && newline_ok;
}

} // namespace

// -- stubbed kernel services -------------------------------------------------
namespace FS {

struct FakeEntry { const char* name; bool is_directory; };
FakeEntry fake[8];
unsigned fake_count = 0;

std::uint64_t free_bytes() { return 0; }
std::size_t directory_entry_count(const char*) { return fake_count; }
bool directory_entry(const char*, std::size_t index, DirectoryEntry& entry) {
    if (index >= fake_count) return false;
    std::size_t i = 0;
    for (; fake[index].name[i] != '\0' && i < sizeof(entry.name) - 1; ++i)
        entry.name[i] = fake[index].name[i];
    entry.name[i] = '\0';
    entry.is_directory = fake[index].is_directory;
    return true;
}
bool is_directory(const char*) { return false; }
bool create_directory(const char*) { return false; }
bool remove_directory(const char*) { return false; }
bool remove_file(const char*) { return false; }
bool remove_file_force(const char*) { return false; }
bool create_file(const char*, const char*) { return false; }
const char* read_file(const char*) { return nullptr; }
bool read_file(const char*, std::uint8_t*, std::size_t, std::size_t&) { return false; }
bool write_file(const char*, const std::uint8_t*, std::size_t) { return false; }

} // namespace FS

namespace Terminal {
void init() {}
void flush_input() {}
void write(const char*) {}
void write_bytes(const std::uint8_t*, std::size_t) {}
void put(char) {}
std::size_t read_line(char*, std::size_t) { return 0; }
std::size_t read(char*, std::size_t) { return 0; }
bool try_read(char&) { return false; }
void request_interrupt() {}
} // namespace Terminal

namespace Process {
void init() {}
bool yield() { return false; }
bool info(std::size_t, ProcessInfo&) { return false; }
} // namespace Process

namespace Signals {
void init() {}
} // namespace Signals

namespace Memory {
std::size_t free_bytes() { return 0; }
} // namespace Memory

namespace auth_shell {
Result run(const char*, void (*)(const char*)) { return Result{false, false}; }
} // namespace auth_shell

namespace login_screen {
void run() {}
void open_users() {}
void request_relogin() {}
bool relogin_requested() { return false; }
void clear_relogin_request() {}
} // namespace login_screen

// -- test cases --------------------------------------------------------------
namespace {
void reset() { line_count = 0; stream_len = 0; FS::fake_count = 0; }
} // namespace

int main() {
    legacy_shell::set_emit(collect);

    // 1. The exact command runs the memorial -- and nothing else. A fake
    //    directory listing is primed to prove no listing output leaks in.
    FS::fake_count = 1; FS::fake[0] = {"system", true};
    legacy_shell::run_command("con /user/MSCE.txt");
    {
        unsigned i = 0;
        assert(expect_row(i, "   .  .  ."));
        assert(expect_row(i, "  .       ."));
        assert(expect_row(i, " .  REST   ."));
        assert(expect_row(i, " .   IN    ."));
        assert(expect_row(i, " .  PEACE  ."));
        assert(expect_row(i, "  .       ."));
        assert(expect_row(i, " "));
        assert(expect_row(i, "John Admans' Grandpa"));
        assert(expect_row(i, "Since December 1"));
        assert(i == line_count);  // no extra output, no listing rows
    }
    reset();

    // 2. Repeatable: a second invocation shows it again.
    legacy_shell::run_command("con /user/MSCE.txt");
    assert(line_count == 18);  // 9 rows, each with its line feed
    reset();

    // 3. Bare `con` keeps listing the current directory; no memorial.
    FS::fake_count = 1; FS::fake[0] = {"system", true};
    legacy_shell::run_command("con");
    assert(contains("[dir] system"));
    assert(!contains("REST") && !contains("John Admans"));
    reset();

    // 4. Any other path keeps the normal listing; no memorial.
    FS::fake_count = 2; FS::fake[0] = {"notes.txt", false}; FS::fake[1] = {"temp", true};
    legacy_shell::run_command("con /");
    assert(contains("notes.txt") && contains("[dir] temp"));
    assert(!contains("PEACE"));
    reset();

    // 5. Near-misses of the magic argument stay ordinary listings.
    const char* const misses[] = {
        "con /user/MSCE.tx",      // truncated
        "con /user/MSCE.txtx",    // trailing junk
        "con /USER/MSCE.txt",     // wrong case
        "con /user/msce.txt",     // wrong case
        "con /user/MSCE.txt ",    // trailing space
        "con  /user/MSCE.txtx",   // extra leading space + trailing junk
        "con /user",              // wrong file
        "con /user/MSCE.txt/..",  // looks like a traversal, not the egg
    };
    for (const char* miss : misses) {
        FS::fake_count = 1; FS::fake[0] = {"system", true};
        legacy_shell::run_command(miss);
        assert(!contains("John Admans") && !contains("PEACE"));
        assert(contains("[dir] system"));
        reset();
    }

    // 6. Other commands that take the same argument are untouched.
    FS::fake_count = 1; FS::fake[0] = {"system", true};
    legacy_shell::run_command("ls /user/MSCE.txt");  // POSIX spelling: plain listing
    assert(!contains("John Admans") && contains("[dir] system"));
    reset();
    legacy_shell::run_command("cat /user/MSCE.txt"); // file reader: still a file read
    assert(contains("cat: file not found") && !contains("PEACE"));
    reset();
    legacy_shell::run_command("echo hello");
    assert(line_count == 2);
    assert(contains("hello"));
    reset();

    // 7. The egg stays hidden: help never mentions it, while `con` itself
    //    remains documented as the directory lister.
    legacy_shell::run_command("hlp");
    assert(!contains("MSCE"));
    assert(!contains("Grandpa"));
    assert(contains("con [dir]"));
    reset();

    return 0;
}
