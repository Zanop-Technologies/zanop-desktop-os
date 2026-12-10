#pragma once
// Several apps open at once.
//
// Every app is a function with its own loop that runs until the app is closed,
// and keeps its working state (the Notes text, the Calculator expression) in
// that function. To hide an app without losing any of that, each open app runs
// on a stack of its own and the desktop switches between them: minimising
// switches back to the desktop, and clicking the app's button on the bottom bar
// switches into it again, right where it stopped. The apps need no changes.
//
// Everything here is pure bookkeeping plus the stack switch, so it is tested on
// the host (tests/shell/test_windows.cpp). Drawing the dock and saving the
// window's pixels live in taskbar.cpp and apps_gui.cpp. Header-only: the
// kernel's Makefile lists source files explicitly.
namespace std { using size_t = decltype(sizeof(0)); }

namespace desktop_shell {
namespace wm {

constexpr int MAX_WINDOWS = 9;
constexpr std::size_t STACK_BYTES = 128 * 1024;

enum class State : unsigned char { Free, Active, Minimised };

struct Frame { int x, y, w, h; };

struct Slot {
    const char* app;      // canonical app name, e.g. "notes"
    State state;
    bool started;         // has its stack been set up yet
    bool finished;        // its function returned (the app was closed)
    void* sp;             // saved stack pointer while it is not running
    Frame frame;          // where its window was last drawn
    Frame normal;         // where it sits when not maximised (valid when `placed`)
    bool placed;          // has the person moved it? otherwise it is centred
    bool maximised;
};

inline Slot slots[MAX_WINDOWS];
alignas(16) inline unsigned char stacks[MAX_WINDOWS][STACK_BYTES];
inline int dock[MAX_WINDOWS];          // slots in the order they were opened
inline int dock_count = 0;
inline int cur = -1;                   // the slot running now, or -1 for the desktop
inline int next_request = -1;          // slot to show next, set when switching windows
inline void* desk_sp = nullptr;        // the desktop's stack while an app runs
inline void (*runner)(const char* app) = nullptr;   // runs one app until it is closed
inline void (*action_hook)(int action) = nullptr;   // carries out a title-bar or bottom-bar click (apps_gui.cpp)

// -- the stack switch ---------------------------------------------------------
// Saves the callee-saved registers on the current stack, stores the stack
// pointer in *save, then continues on the stack `next` points to.
inline __attribute__((naked, noinline)) void switch_stacks(void** save __attribute__((unused)),
                                                         void* next __attribute__((unused))) {
    __asm__ volatile(
        "pushq %rbp\n\t"
        "pushq %rbx\n\t"
        "pushq %r12\n\t"
        "pushq %r13\n\t"
        "pushq %r14\n\t"
        "pushq %r15\n\t"
        "movq %rsp, (%rdi)\n\t"
        "movq %rsi, %rsp\n\t"
        "popq %r15\n\t"
        "popq %r14\n\t"
        "popq %r13\n\t"
        "popq %r12\n\t"
        "popq %rbx\n\t"
        "popq %rbp\n\t"
        "ret\n\t");
}

// First thing an app's stack runs: the app, then back to the desktop for good.
inline void app_main() {
    const int i = cur;
    runner(slots[i].app);
    slots[i].finished = true;
    switch_stacks(&slots[i].sp, desk_sp);
    for (;;) {}                        // never resumed
}

// Lays out a fresh stack so the first switch into it "returns" into app_main()
// with the alignment the compiler expects at a function's entry.
inline void prepare(int i) {
    unsigned long top = reinterpret_cast<unsigned long>(stacks[i]) + STACK_BYTES;
    top &= ~15ul;
    void** p = reinterpret_cast<void**>(top);
    *--p = nullptr;                                        // fake return address of app_main
    *--p = reinterpret_cast<void*>(&app_main);             // where the first switch returns to
    for (int k = 0; k < 6; ++k) *--p = nullptr;            // rbp rbx r12-r15
    slots[i].sp = p;
    slots[i].started = true;
}

// -- the table ------------------------------------------------------------------
inline int find(const char* app) {
    for (int i = 0; i < MAX_WINDOWS; ++i)
        if (slots[i].state != State::Free && slots[i].app == app) return i;
    return -1;
}

inline int open_count() { return dock_count; }
inline const char* app_of(int slot) { return slots[slot].app; }
inline State state_of(int slot) { return slots[slot].state; }

// How many windows the bottom bar has room for (set_screen() sets the width).
inline int screen_w = 800;
inline int screen_h = 600;
constexpr int DOCK_X = 256;            // first button, clear of START and DESKTOP
constexpr int DOCK_PITCH = 56;
constexpr int DOCK_BUTTON_W = 52;
constexpr int DOCK_RIGHT_RESERVE = 112; // the "N APPS" text at the right edge

inline void set_screen(int w, int h) { screen_w = w; screen_h = h; }

inline int capacity() {
    int c = (screen_w - DOCK_RIGHT_RESERVE - DOCK_X) / DOCK_PITCH;
    if (c > MAX_WINDOWS) c = MAX_WINDOWS;
    return c < 1 ? 1 : c;
}

// The slot for `app`, opened if it was not yet; -1 if the bottom bar is full.
inline int open(const char* app) {
    const int existing = find(app);
    if (existing >= 0) return existing;
    if (dock_count >= capacity()) return -1;
    for (int i = 0; i < MAX_WINDOWS; ++i) {
        if (slots[i].state != State::Free) continue;
        slots[i] = Slot{};
        slots[i].app = app;
        slots[i].state = State::Active;
        dock[dock_count++] = i;
        return i;
    }
    return -1;
}

inline void release(int slot) {
    slots[slot] = Slot{};
    int out = 0;
    for (int k = 0; k < dock_count; ++k)
        if (dock[k] != slot) dock[out++] = dock[k];
    dock_count = out;
}

// Forgets every window (used when someone signs out: their apps must not
// survive into the next session).
inline void reset() {
    for (int i = 0; i < MAX_WINDOWS; ++i) slots[i] = Slot{};
    dock_count = 0;
    cur = -1;
    next_request = -1;
}

// -- bottom bar buttons ---------------------------------------------------------
inline Frame dock_button(int position) {
    const int bar_y = screen_h > 56 ? screen_h - 56 : 0;
    return {DOCK_X + position * DOCK_PITCH, bar_y + 4, DOCK_BUTTON_W, 48};
}

constexpr bool inside(int px, int py, int x, int y, int w, int h) {
    return px >= x && px < x + w && py >= y && py < y + h;
}

// The slot whose bottom-bar button is at (px, py), or -1.
inline int dock_hit(int px, int py) {
    for (int k = 0; k < dock_count; ++k) {
        const Frame b = dock_button(k);
        if (inside(px, py, b.x, b.y, b.w, b.h)) return dock[k];
    }
    return -1;
}

// -- title bar ------------------------------------------------------------------
// Three squares at the right end of the title bar: minimise, maximise/restore,
// close (the close square is handled by every app for itself). Each has a
// generous hit area. The rest of the title bar drags the window.
constexpr int TITLE_H = 58;
constexpr bool minimise_hit(const Frame& f, int px, int py) {
    return f.w > 0 && inside(px, py, f.x + f.w - 98, f.y + 8, 26, 40);
}
constexpr bool maximise_hit(const Frame& f, int px, int py) {
    return f.w > 0 && inside(px, py, f.x + f.w - 72, f.y + 8, 26, 40);
}
constexpr bool title_drag_hit(const Frame& f, int px, int py) {
    return f.w > 100 && inside(px, py, f.x, f.y, f.w - 98, TITLE_H);
}

// -- resizing -------------------------------------------------------------------
// A thin band around the window edge (a little inside, a little outside) and
// larger squares at the corners. The edges are the bits of the result.
constexpr int EDGE_LEFT = 1, EDGE_RIGHT = 2, EDGE_TOP = 4, EDGE_BOTTOM = 8;
constexpr int MIN_W = 400, MIN_H = 300;
constexpr int GRIP_IN = 6, GRIP_OUT = 4, GRIP_CORNER = 16;

// Which edges of the window the point grabs (0 for none).
constexpr int resize_edges(const Frame& f, int px, int py) {
    if (f.w < 120 || f.h < 120) return 0;
    if (px < f.x - GRIP_OUT || px >= f.x + f.w + GRIP_OUT) return 0;
    if (py < f.y - GRIP_OUT || py >= f.y + f.h + GRIP_OUT) return 0;
    int e = 0;
    if (px < f.x + GRIP_IN) e |= EDGE_LEFT;
    else if (px >= f.x + f.w - GRIP_IN) e |= EDGE_RIGHT;
    if (py < f.y + GRIP_IN) e |= EDGE_TOP;
    else if (py >= f.y + f.h - GRIP_IN) e |= EDGE_BOTTOM;
    if (e == 0) return 0;
    // near a corner, on either band, grabs both edges
    const bool near_x = px < f.x + GRIP_CORNER || px >= f.x + f.w - GRIP_CORNER;
    const bool near_y = py < f.y + GRIP_CORNER || py >= f.y + f.h - GRIP_CORNER;
    if (near_y && (e & (EDGE_LEFT | EDGE_RIGHT)))
        e |= py < f.y + f.h / 2 ? EDGE_TOP : EDGE_BOTTOM;
    if (near_x && (e & (EDGE_TOP | EDGE_BOTTOM)))
        e |= px < f.x + f.w / 2 ? EDGE_LEFT : EDGE_RIGHT;
    return e;
}

// -- where windows go -------------------------------------------------------------
constexpr int TOP_BAR_H = 42;
constexpr int BOTTOM_BAR_H = 56;

// The room windows may use: between the top bar and the bottom bar.
inline Frame work_area() {
    const int h = screen_h - TOP_BAR_H - BOTTOM_BAR_H;
    return {0, TOP_BAR_H, screen_w, h > 0 ? h : 0};
}

// Where a new window opens: centred, 640 by 440 (smaller on small screens).
inline Frame default_frame() {
    const int w = screen_w > 700 ? 640 : (screen_w > 48 ? screen_w - 48 : screen_w);
    const int h = screen_h > 520 ? 440 : (screen_h > 112 ? screen_h - 112 : screen_h);
    return {(screen_w - w) / 2, (screen_h - h) / 2, w, h};
}

// How much of a window must stay on the screen when it is dragged past an edge:
// past the left edge its buttons (the right 150 pixels), past the right edge the
// left of its title bar, and always the whole title bar above the bottom bar,
// whose buttons must stay clickable. The top stays below the top bar.
constexpr int KEEP_LEFT = 150, KEEP_RIGHT = 120;

// Keeps a window where it can still be reached.
inline Frame clamp_frame(Frame f) {
    const Frame area = work_area();
    int min_x = KEEP_LEFT - f.w;
    if (min_x > 0) min_x = 0;
    int max_x = screen_w - KEEP_RIGHT;
    if (max_x < 0) max_x = 0;
    int max_y = area.y + area.h - TITLE_H;
    if (max_y < area.y) max_y = area.y;
    if (f.x > max_x) f.x = max_x;
    if (f.x < min_x) f.x = min_x;
    if (f.y > max_y) f.y = max_y;
    if (f.y < area.y) f.y = area.y;
    return f;
}

// The frame a window should be drawn at right now.
inline Frame frame_of(int slot) {
    const Slot& s = slots[slot];
    if (s.maximised) return work_area();
    if (s.placed) return clamp_frame(s.normal);
    return default_frame();
}

// The frame for whatever window is running (the default when there is none).
inline Frame current_frame() { return cur >= 0 ? frame_of(cur) : default_frame(); }

// Moves a window (it stays that size). Ignored while maximised.
inline void move_to(int slot, int x, int y) {
    Slot& s = slots[slot];
    if (s.maximised) return;
    Frame f = frame_of(slot);
    f.x = x;
    f.y = y;
    s.normal = clamp_frame(f);
    s.placed = true;
}

// Maximise, or restore the size and place it had before.
inline void toggle_maximise(int slot) {
    Slot& s = slots[slot];
    if (!s.maximised) {
        if (!s.placed) { s.normal = default_frame(); s.placed = true; }
        else s.normal = frame_of(slot);
        s.maximised = true;
    } else {
        s.maximised = false;
    }
}

// The frame that results from dragging `edges` of `start` by (dx, dy): never
// smaller than MIN_W by MIN_H, never past the work area.
inline Frame resized(const Frame& start, int edges, int dx, int dy) {
    const Frame area = work_area();
    int left = start.x, top = start.y;
    int right = start.x + start.w, bottom = start.y + start.h;
    if (edges & EDGE_LEFT) left += dx;
    if (edges & EDGE_RIGHT) right += dx;
    if (edges & EDGE_TOP) top += dy;
    if (edges & EDGE_BOTTOM) bottom += dy;
    const int min_w = MIN_W < area.w ? MIN_W : area.w;
    const int min_h = MIN_H < area.h ? MIN_H : area.h;
    if (top < area.y) top = area.y;                              // the top stays below the top bar
    if (right - left < min_w) { if (edges & EDGE_LEFT) left = right - min_w; else right = left + min_w; }
    if (bottom - top < min_h) { if (edges & EDGE_TOP) top = bottom - min_h; else bottom = top + min_h; }
    return {left, top, right - left, bottom - top};
}

// Gives a window a new place and size (the one it will be restored to).
inline void set_normal(int slot, const Frame& f) {
    Slot& s = slots[slot];
    if (s.maximised) return;
    s.normal = clamp_frame(f);
    s.placed = true;
}

inline void set_frame(const Frame& f) {
    if (cur >= 0) slots[cur].frame = f;
}

// What a click means while a window is showing: minimise it, maximise or
// restore it, start dragging it, switch to another window (its slot, 0 or more),
// or nothing for the window itself to handle.
constexpr int MINIMISE = -1;
constexpr int NO_ACTION = -2;
constexpr int MAXIMISE = -3;
constexpr int DRAG = -4;
constexpr int DESKTOP_CLICK = -6;       // a click on the desktop outside the window: go back to the desktop
constexpr int SWALLOW = -5;             // a click on content cut off by a small window: ignored
constexpr int RESIZE = -100;            // RESIZE - edges: a grab of the window's edge or corner
inline bool popup_open = false;          // a pop-up menu is open: clicks belong to it
inline int click_px = 0, click_py = 0;   // where the last click handled below happened
inline int click_action(int px, int py) {
    click_px = px;
    click_py = py;
    if (cur < 0) return NO_ACTION;
    const Frame& f = slots[cur].frame;
    if (py >= screen_h - BOTTOM_BAR_H) {          // the bottom bar is always on top of a window
        const int target = dock_hit(px, py);
        if (target >= 0) return target == cur ? MINIMISE : target;
        return NO_ACTION;
    }
    if (!slots[cur].maximised) {
        const int edges = resize_edges(f, px, py);
        if (edges != 0) return RESIZE - edges;
    }
    if (minimise_hit(f, px, py)) return MINIMISE;
    if (maximise_hit(f, px, py)) return MAXIMISE;
    const int target = dock_hit(px, py);
    if (target >= 0) return target == cur ? MINIMISE : target;
    if (title_drag_hit(f, px, py)) return DRAG;
    // The apps are laid out for 640 by 440. In a smaller window what hangs out
    // is cut off, so clicks there must not reach it.
    if (!inside(px, py, f.x, f.y, f.w, f.h) && inside(px, py, f.x, f.y, 640, 440) &&
        py >= TOP_BAR_H && py < screen_h - BOTTOM_BAR_H)
        return SWALLOW;
    // A click on the desktop itself (outside the window, between the two bars)
    // leaves the window and shows the desktop; apps_gui.cpp then opens the icon
    // that was clicked, if there is one.
    // (The window's shadow and resize grip, SHADOW pixels around it, still count as the window.)
    constexpr int SHADOW = 10;
    if (!popup_open && !inside(px, py, f.x - SHADOW, f.y - SHADOW, f.w + 2 * SHADOW, f.h + 2 * SHADOW) &&
        py >= TOP_BAR_H && py < screen_h - BOTTOM_BAR_H)
        return DESKTOP_CLICK;
    return NO_ACTION;
}

// -- switching --------------------------------------------------------------------
enum class Outcome { Minimised, Finished };

// Desktop side: runs `slot` until it is minimised or closed.
inline Outcome resume(int slot) {
    Slot& s = slots[slot];
    if (!s.started) prepare(slot);
    s.state = State::Active;
    cur = slot;
    next_request = -1;
    switch_stacks(&desk_sp, s.sp);
    cur = -1;
    if (s.finished) {
        release(slot);
        return Outcome::Finished;
    }
    return Outcome::Minimised;
}

// App side: hides the running window and returns to the desktop. `target` is a
// window to show next (or -1 for the bare desktop). Comes back when the window
// is shown again.
inline void minimise(int target) {
    const int i = cur;
    slots[i].state = State::Minimised;
    next_request = target;
    switch_stacks(&slots[i].sp, desk_sp);
}

// Desktop side: the window to show after one was minimised (-1 for none).
inline int take_request() {
    const int t = next_request;
    next_request = -1;
    return t;
}

} // namespace wm
} // namespace desktop_shell
