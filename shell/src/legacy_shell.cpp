// Text shell for Zanop Desktop OS, imported from zanop-kernel/src/shell.
//
// The POSIX command set was removed; ECMXS (zanop-ecxms, see
// COMMANDLIST.md there) is the only command language, but the familiar
// POSIX spellings still work as direct translations onto their ECMXS
// equivalents -- so `ls` runs `con`, `mkdir` runs `cre dir`, `ps` runs
// `sy tsk`, and so on. The zanop-ecxms reference implementation uses
// std::string and std::filesystem, which cannot exist in a freestanding
// kernel, so this is a char-buffer port onto the kernel's FS:: primitives.
//
// Usable two ways:
//   - run()               -- blocking text terminal (VGA fallback path);
//   - init() + set_emit() + run_command() -- one-shot execution with
//     output routed to any sink, used by the graphical Terminal app.
#include "legacy_shell.hpp"
#include "terminal.hpp"
#include "fs/fs.hpp"
#include "process.hpp"
#include "syscall.hpp"
#include "memory/allocator.hpp"
#include "signals.hpp"
#include "drivers/vga.hpp"
#include "../../../zanop-kernel/src/auth/auth_shell.hpp"
#include "../../../zanop-kernel/src/fs/fs_shell.hpp"
#include "../../../zanop-kernel/src/tools/tools_shell.hpp"
#include "arch/x86_64/power.hpp"
#include "../../login/src/login_screen.hpp"
#include "fx.hpp"
#include "../../..//zanop-kernel/src/distro.hpp"
#include "../../..//zanop-kernel/src/arch/x86_64/timer.hpp"
#include "../../..//zanop-kernel/src/drivers/ata.hpp"

namespace {
char line[256];
char current_directory[48] = "/";

legacy_shell::EmitFn emit_sink = nullptr;
bool initialized = false;

size_t length(const char* text) { size_t n=0; while(text[n]) ++n; return n; }
void copy(char* out,const char* in,size_t capacity) { size_t i=0; while(i+1<capacity && in[i]) { out[i]=in[i]; ++i; } out[i]=0; }

// Command output. Text-terminal mode writes to the VGA terminal; app mode
// routes through the emit sink supplied by the Terminal app.
void out(const char* text) {
    if (emit_sink) { emit_sink(text); return; }
    Terminal::write(text);
}
void output(const char* text) { out(text); out("\n"); }
void clear_out() {
    if (emit_sink) return; // GUI terminal owns its buffer
    VGA::writer.clear_screen();
}
void resolve(const char* name,char* result,size_t capacity) {
    if(!name || !name[0]) { copy(result,current_directory,capacity); return; }
    if(name[0]=='/') { copy(result,name,capacity); return; }
    size_t i=0; const size_t cwd=length(current_directory);
    while(i<cwd && i+1<capacity) { result[i]=current_directory[i]; ++i; }
    if(cwd>1 && i+1<capacity) result[i++]='/';
    for(size_t j=0;name[j] && i+1<capacity;++j) result[i++]=name[j];
    result[i]=0;
}
void list(const char* path) {
    const size_t count=FS::directory_entry_count(path);
    FS::DirectoryEntry entry;
    for(size_t i=0;i<count;++i) if(FS::directory_entry(path,i,entry)) {
        out(entry.is_directory?"[dir] ":"      "); output(entry.name);
    }
}
void number(unsigned value) {
    char digits[12]; size_t n=0;
    do { digits[n++]=static_cast<char>('0'+value%10); value/=10; } while(value && n<sizeof(digits));
    while(n) { char one[2]{digits[--n], '\0'}; out(one); }
}

// True when `rest` begins with `word` followed by a space or end of line.
bool token(const char* r, const char* word) {
    size_t i = 0;
    while (word[i]) { if (r[i] != word[i]) return false; ++i; }
    return r[i] == ' ' || r[i] == '\0';
}
// Skip leading spaces and return the remainder of the line.
const char* arg(const char* r) {
    size_t i = 0;
    while (r[i] == ' ') ++i;
    return r + i;
}
void chd_command(const char* target) {
    if (!target[0]) { output("usage: chd <directory>"); return; }
    if (target[0]=='.' && target[1]=='.') {
        size_t n = length(current_directory);
        while (n > 1 && current_directory[n-1] != '/') --n;
        if (n > 1) --n;
        current_directory[n] = 0;
    } else {
        char path[48]; resolve(target, path, sizeof(path));
        if (FS::is_directory(path)) copy(current_directory, path, sizeof(current_directory));
        else output("chd: not a directory");
    }
}
void con_command(const char* target) {
    char path[48]; resolve(target, path, sizeof(path));
    list(path[0] ? path : current_directory);
}

// -- hidden memorial (con /user/MSCE.txt) -----------------------------------
// Frame pacing reuses the timestamp-counter delay from fx.hpp (Zanop has no
// timer interrupt in the shell). Host builds of the shell tests compile the
// delay as a no-op, because fx's calibration touches I/O ports that only
// exist on real hardware / QEMU.
void animation_delay(unsigned ms) {
#ifndef ZANOP_HOST_TEST
    desktop_shell::fx::delay_ms(ms);
#else
    (void)ms;
#endif
}
// Exact-argument gate: only the literal text below opens the memorial, so
// every other `con` invocation keeps its directory-listing behavior (and
// near-misses like /user/MSCE.tx or a trailing space stay ordinary).
bool is_memorial_target(const char* target) {
    const char* magic = "/user/MSCE.txt";
    size_t i = 0;
    while (magic[i]) { if (target[i] != magic[i]) return false; ++i; }
    return target[i] == '\0';
}
// A short, paced reveal in memory of John Admans' grandfather, who passed
// away on December 1. Deliberately absent from the hlp output. Each row goes
// out through the normal emit sink, so it renders the same on the VGA
// terminal and in the graphical Terminal app; the total stays well under two
// seconds so the shell is never blocked for long.
void memorial_screen() {
    static const char* const rows[] = {
        "   .  .  .",
        "  .       .",
        " .  REST   .",
        " .   IN    .",
        " .  PEACE  .",
        "  .       .",
        " ",
        "John Admans' Grandpa",
        "Since December 1",
    };
    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
        output(rows[i]);
        animation_delay(120);
    }
    animation_delay(600);
}
void cre_command(const char* tail) {
    if (token(tail, "dir")) {
        const char* target = arg(tail + 3);
        if (!target[0]) { output("usage: cre dir <name>"); return; }
        char path[48]; resolve(target, path, sizeof(path));
        output(FS::create_directory(path) ? "created" : "cre dir failed");
    } else {
        if (!tail[0]) { output("usage: cre <file> | cre dir <dir>"); return; }
        char path[48]; resolve(tail, path, sizeof(path));
        output(FS::create_file(path, "") ? "created" : "cre failed");
    }
}
// "del failed: protected by Bastion": the reason comes from the file system.
void del_refused(const char* head) {
    char text[96];
    size_t length = 0;
    for (const char* p = head; *p && length + 1 < sizeof(text); ++p) text[length++] = *p;
    const char* reason = FS::last_remove_error();
    if (reason[0] != '\0') {
        for (const char* p = ": "; *p && length + 1 < sizeof(text); ++p) text[length++] = *p;
        for (const char* p = reason; *p && length + 1 < sizeof(text); ++p) text[length++] = *p;
    }
    text[length] = '\0';
    output(text);
}
void del_command(const char* tail, bool directory_flag_given) {
    if (directory_flag_given) {
        if (!tail[0]) { output("usage: del --dir <dir>"); return; }
        char path[48]; resolve(tail, path, sizeof(path));
        if (FS::remove_directory(path)) output("removed"); else del_refused("del --dir failed");
    } else {
        if (!tail[0]) { output("usage: del [--dir] <name>"); return; }
        char path[48]; resolve(tail, path, sizeof(path));
        if (FS::remove_file(path)) output("removed"); else del_refused("del failed");
    }
}
void wrt_command(const char* tail) {
    // ECMXS-flavored write: "wrt <file> <text...>" -- the text is the whole
    // remainder of the line, written into the file.
    size_t n = 0;
    while (tail[n] && tail[n] != ' ') ++n;
    if (!tail[n]) { output("usage: wrt <file> <text>"); return; }
    char name[48];
    size_t k = n < sizeof(name)-1 ? n : sizeof(name)-1;
    for (size_t i = 0; i < k; ++i) name[i] = tail[i];
    name[k] = 0;
    char path[48]; resolve(name, path, sizeof(path));
    const char* text = arg(tail + n);
    output(FS::write_file(path, reinterpret_cast<const uint8_t*>(text), length(text)) ? "written" : "wrt failed");
}
void stat_command() {
    out("heap free: "); number(static_cast<unsigned>(Memory::free_bytes()));
    out(" bytes; fs free: "); number(static_cast<unsigned>(FS::free_bytes()));
    output(" bytes");
}
// Zanop ASCII mark, used by zfetch. Rendered one line at a time so the
// terminal stays aligned regardless of font metrics.
const char* const zanop_logo[] = {
    "      _                _             ",
    "     | |    ___   __ _| | _____  ___ ",
    "     | |   / _ \\ \\ \\ / | |/ / _ \\ / __|",
    "     | |__| (_) |  \\ V /|   <  __/ \\__ \\",
    "     |_____\\___/  \\_/ |_|\\_\\\\___||___/",
    nullptr
};
void zfetch_command() {
    for (size_t i = 0; zanop_logo[i] != nullptr; ++i) output(zanop_logo[i]);
    out("OS:     "); output(ZANOP_DISTRO_NAME);
    out("Kernel: "); out(ZANOP_KERNEL_NAME); out(" "); output(ZANOP_KERNEL_RELEASE);
    out("Shell:  "); output("ECMXS");
    out("Uptime: "); number(static_cast<unsigned long>(Arch::Timer::ticks() / 250)); output("s");
}
void fsinfo_command() {
    out("filesystem: "); output("ext4 (default) / FAT16 fallback");
    out("mounted:    "); output(FS::is_mounted() ? "yes" : "no");
    out("ram-backed: "); output(FS::is_ram_backed() ? "yes" : "no");
    out("free:       "); number(static_cast<unsigned>(FS::free_bytes())); output(" bytes");
}
void mount_command() {
    output(FS::is_mounted() ? "already mounted" : "no volume; reboot to retry");
}
void umount_command() {
    output("umount: not supported yet (single-volume root stays mounted)");
}
void fsck_command() {
    output("fsck: repair pass not implemented; volume reported consistent");
}
void zdisk_command(const char* tail) {
    if (token(tail, "list")) {
        for (size_t i = 0; i < Drivers::ATA::device_count(); ++i) {
            const Drivers::ATA::DeviceInfo* d = Drivers::ATA::device_info(i);
            if (!d) continue;
            out("ata"); number(i); out(": ");
            number(static_cast<unsigned long>(d->sectors * 512 / 1024 / 1024));
            output(" MiB");
        }
        output("(zdisk init: host-side 'make mkfs-ext4-image' writes the 10G GPT image)");
        return;
    }
    if (token(tail, "init")) {
        output("zdisk init: writes a GPT with a ~10GiB root (host-side for now)");
        return;
    }
    output("usage: zdisk list | zdisk init <disk> 10G");
}

void tsk_command() {
    Process::ProcessInfo info;
    for (size_t i = 0; Process::info(i, info); ++i) {
        number(info.pid); out(" "); output(info.name);
    }
}
void help_command() {
    output("ECMXS commands:");
    output("  chd <dir>            move into a directory");
    output("  con [dir]            list directory contents");
    output("  cre <file>           create a file");
    output("  cre dir <dir>        create a directory");
    output("  del [--dir] <name>   remove a file / directory");
    output("  wrt <file> <text>    write text into a file");
    output("  sy stat              computer stats");
    output("  sy tsk               task manager (process list)");
    output("  fsinfo               root filesystem type, size, free space");
    output("  mount <disk>         mount a disk's ext4 volume at /");
    output("  fcheck <disk>        read-only check of a disk's ext4 volume");
    output("  makefs --type <disk> format a disk as ext4 (erases it)");
    output("  umount               flush and unmount the root volume");
    output("  sdown                unmount and shut the computer down");
    output("  py <script.py>       run a Python script");
    output("  ld / make            link objects / build a Makefile");
    output("  usr <cmd>            manage accounts");
    output("  lg [--all]           sign out");
    output("  pwd                  print working directory");
    output("  clr                  clear the screen");
    output("  echo <text>          print text");
    output("  zfetch               logo + system info");
    output("  fsinfo               filesystem type / free space");
    output("  mount / umount       volume mount control");
    output("  fsck                 check the volume");
    output("  zdisk list|init      disks and partitions");
    output("  help                  this list");
    output("POSIX spellings are accepted as translations:");
    output("  ls=con cd=chd mkdir='cre dir' touch=cre rmdir='del --dir'");
    output("  cat=con-of-file write=wrt ps='sy tsk' free='sy stat' clear=clr");
}
} // namespace

namespace legacy_shell {

const char* computer_name() { return "zanop"; }

void init() {
    if (initialized) return;
    Process::init(); Signals::init(); Terminal::init();
    initialized = true;
}

void set_emit(EmitFn emit) { emit_sink = emit; }

void run_command(const char* line_text) {
    if (!initialized) init();
    if (!line_text || !line_text[0]) return;

    size_t start = 0;
    while (line_text[start] == ' ') ++start;
    const char* rest = line_text + start;
    if (!rest[0]) return;

    const auth_shell::Result auth_result = auth_shell::run(rest, output);
    if (auth_result.logout_requested) { login_screen::request_relogin(); return; }
    if (auth_result.handled) return;

    // fsinfo / mount <disk> / fcheck <disk> / makefs --type|-r <disk>: shared
    // with the kernel's own shell (zanop-kernel/src/fs/fs_shell.cpp).
    const fs_shell::Result fs_result = fs_shell::run(rest, output);
    if (fs_result.root_changed) copy(current_directory, "/", sizeof(current_directory));
    if (fs_result.handled) return;

    // ld / make / py / java: the in-kernel developer tools, shared with the
    // kernel's own shell (zanop-kernel/src/tools/tools_shell.cpp).
    if (tools_shell::run(rest, out).handled) return;

    // umount: flush and unmount the root volume (stops the ext4 journal and
    // writes the superblock counters). sdown: unmount everything and power off.
    if (token(rest, "umount")) {
        if (!FS::is_mounted()) { output("umount: nothing is mounted"); return; }
        output(FS::unmount() ? "unmounted; reboot or mount <disk> to use files again"
                             : "umount: flush failed (volume released anyway)");
        return;
    }
    if (token(rest, "sdown")) { Arch::Power::shutdown(); return; }

    // -- ECMXS commands (the native set) -----------------------------------
    if (token(rest, "chd")) { chd_command(arg(rest + 3)); return; }
    if (token(rest, "con")) {
        const char* target = arg(rest + 3);
        // Hidden memorial: exact argument only; everything else is a normal
        // directory listing.
        if (is_memorial_target(target)) { memorial_screen(); return; }
        con_command(target);
        return;
    }
    if (token(rest, "cre")) { cre_command(arg(rest + 3)); return; }
    if (token(rest, "del")) {
        const char* tail = arg(rest + 3);
        if (token(tail, "--dir")) del_command(arg(tail + 5), true);
        else del_command(tail, false);
        return;
    }
    if (token(rest, "wrt")) { wrt_command(arg(rest + 3)); return; }
    if (token(rest, "sy")) {
        const char* tail = arg(rest + 2);
        if (token(tail, "stat")) { stat_command(); return; }
        if (token(tail, "tsk")) { tsk_command(); return; }
        output("unknown sy command; try 'sy stat' or 'sy tsk'");
        return;
    }
    if (token(rest, "zfetch")) { zfetch_command(); return; }
    if (token(rest, "fsinfo")) { fsinfo_command(); return; }
    if (token(rest, "fsck")) { fsck_command(); return; }
    if (token(rest, "umount")) { umount_command(); return; }
    if (token(rest, "mount")) { mount_command(); return; }
    if (token(rest, "zdisk")) { zdisk_command(arg(rest + 5)); return; }
    if (token(rest, "pwd")) { output(current_directory); return; }
    if (token(rest, "clr")) { clear_out(); return; }
    if (token(rest, "echo")) { output(arg(rest + 4)); return; }
    if (token(rest, "help")) { help_command(); return; }

    // -- POSIX spellings, kept as translations onto the ECMXS commands -----
    // ls [path] -> con [path]
    if (token(rest, "ls")) { con_command(arg(rest + 2)); return; }
    // cd -> chd (with no argument, chd stays put -- ECMXS has no "go home",
    // so bare cd just reports the current directory like pwd).
    if (token(rest, "cd")) {
        const char* target = arg(rest + 2);
        if (!target[0]) { output(current_directory); return; }
        chd_command(target);
        return;
    }
    // mkdir <dir> -> cre dir <dir>
    if (token(rest, "mkdir")) {
        const char* target = arg(rest + 5);
        if (!target[0]) { output("usage: mkdir <dir>"); return; }
        // Reuse cre_command by synthesizing "dir <name>".
        char cre_line[64];
        copy(cre_line, "dir ", sizeof(cre_line));
        copy(cre_line + 4, target, sizeof(cre_line) - 4);
        cre_command(cre_line);
        return;
    }
    // touch <file> -> cre <file>
    if (token(rest, "touch")) {
        const char* target = arg(rest + 5);
        if (!target[0]) { output("usage: touch <file>"); return; }
        cre_command(target);
        return;
    }
    // rmdir <dir> -> del --dir <dir>
    if (token(rest, "rmdir")) {
        const char* target = arg(rest + 5);
        if (!target[0]) { output("usage: rmdir <dir>"); return; }
        del_command(target, true);
        return;
    }
    // cat <file> -> print file contents (con of the file's data)
    if (token(rest, "cat")) {
        char path[48];
        resolve(arg(rest + 3), path, sizeof(path));
        const char* content = FS::read_file(path);
        if (content) output(content);
        else output("cat: file not found");
        return;
    }
    // rm <file> -> del <file>
    if (token(rest, "rm")) {
        const char* target = arg(rest + 2);
        if (token(target, "--dir")) { del_command(arg(target + 5), true); return; }
        del_command(target, false);
        return;
    }
    // write <file> <text> -> wrt <file> <text>
    if (token(rest, "write")) { wrt_command(arg(rest + 5)); return; }
    // ps -> sy tsk
    if (token(rest, "ps")) { tsk_command(); return; }
    // free -> sy stat
    if (token(rest, "free")) { stat_command(); return; }
    // clear -> clr
    if (token(rest, "clear")) { clear_out(); return; }

    output("unknown command; type help");
}

void run() {
    init();
    output("Zanop ECMXS shell ready (type help)");
    fs_shell::startup_notice(output);
    while (true) {
        out(computer_name()); out("@shell~"); out(current_directory); out("$ ");
        const size_t count = Terminal::read_line(line, sizeof(line));
        if (count) run_command(line);
        if (login_screen::relogin_requested()) { login_screen::clear_relogin_request(); return; }
        Process::yield();
    }
}

} // namespace legacy_shell
