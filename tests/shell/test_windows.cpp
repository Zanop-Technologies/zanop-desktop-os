// Host test for shell/src/windows.hpp: the window table, the bottom-bar
// layout, what a click means, and the real stack switching.
#include "../../shell/src/windows.hpp"
#include <cstdio>
#include <cstdlib>

using namespace desktop_shell::wm;

static int checks = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); std::exit(1); } } while (0)

static const char* NOTES = "notes";
static const char* CALC = "calc";
static const char* CLOCK = "clock";

// What the fake apps do, so the test can see the order things ran in.
static int log_[64];
static int log_n = 0;
static void note(int v) { log_[log_n++] = v; }

static void fake_app(const char* app) {
    int counter = 0;                    // lives on this app's own stack
    if (app == NOTES) {
        note(10);
        counter = 41;
        minimise(-1);                   // hide, back to the desktop
        note(11);                       // resumed here, counter intact
        note(counter + 1);              // 42
        minimise(slots[cur].app == NOTES ? 1 : -1);   // switch: ask for slot 1
        note(13);
    } else {
        note(20);
        char big[4000];                 // a real chunk of stack, like an app's locals
        int before = 0;
        for (int i = 0; i < 4000; ++i) { big[i] = static_cast<char>(i); before += big[i]; }
        minimise(-1);
        int sum = 0;
        for (int i = 0; i < 4000; ++i) sum += big[i];
        note(21);
        note(sum == before ? 0 : 1);    // untouched by the other app
    }
}

int main() {
    set_screen(800, 600);
    CHECK(capacity() == 7);
    set_screen(640, 480);
    CHECK(capacity() == 4);
    set_screen(200, 100);
    CHECK(capacity() == 1);
    set_screen(800, 600);

    // Opening: the same app twice is one window; the bar has a limit.
    const int a = open(NOTES);
    const int b = open(CALC);
    CHECK(a == 0 && b == 1 && open(NOTES) == a && open_count() == 2);
    CHECK(find(CALC) == b && find(CLOCK) == -1);
    CHECK(state_of(a) == State::Active);
    CHECK(app_of(b) == CALC);

    // Bottom-bar buttons are laid out in the order the windows were opened.
    Frame f0 = dock_button(0), f1 = dock_button(1);
    CHECK(f0.x == 256 && f1.x == 312);
    CHECK(f0.w == 52 && f0.h == 48 && f0.y == 600 - 56 + 4);
    CHECK(dock_hit(f0.x + 5, f0.y + 5) == a && dock_hit(f1.x + 5, f1.y + 5) == b);
    CHECK(dock_hit(f1.x + f1.w + 1, f1.y + 5) == -1);      // the gap/next position
    CHECK(dock_hit(10, 10) == -1);

    // Title bar and click meaning (only while a window is showing).
    CHECK(click_action(f0.x + 5, f0.y + 5) == NO_ACTION);  // desktop is running: not our business
    Frame win{80, 80, 640, 440};
    CHECK(minimise_hit(win, 80 + 640 - 85, 100) && !minimise_hit(win, 80 + 640 - 40, 100));
    CHECK(!minimise_hit(win, 80 + 640 - 110, 100) && !minimise_hit(win, 80 + 640 - 85, 60));
    CHECK(maximise_hit(win, 80 + 640 - 60, 100) && !maximise_hit(win, 80 + 640 - 85, 100));
    CHECK(!maximise_hit(win, 80 + 640 - 40, 100));              // that is the close square
    CHECK(title_drag_hit(win, 200, 90) && title_drag_hit(win, 80 + 640 - 100, 90));
    CHECK(!title_drag_hit(win, 80 + 640 - 90, 90));             // the buttons are not a drag handle
    CHECK(!title_drag_hit(win, 200, 80 + 58) && !title_drag_hit(win, 200, 70));
    CHECK(!minimise_hit(Frame{0, 0, 0, 0}, 5, 5) && !title_drag_hit(Frame{0, 0, 0, 0}, 5, 5));

    runner = fake_app;
    // Run the first window: it hides itself.
    CHECK(resume(a) == Outcome::Minimised);
    CHECK(log_n == 1 && log_[0] == 10);
    CHECK(state_of(a) == State::Minimised && cur == -1 && take_request() == -1);

    // While a window shows, clicks on it mean something.
    cur = a; set_frame(win);
    CHECK(click_action(80 + 640 - 85, 100) == MINIMISE);   // its minimise button
    CHECK(click_action(80 + 640 - 60, 100) == MAXIMISE);   // its maximise button
    CHECK(click_action(200, 100) == DRAG);                 // the title bar
    CHECK(click_action(f0.x + 5, f0.y + 5) == -1);         // its own dock button: minimise
    CHECK(click_action(f1.x + 5, f1.y + 5) == b);          // another one: switch
    CHECK(click_action(300, 200) == NO_ACTION);            // inside the window: its own business
    // Edges and corners resize.
    CHECK(click_action(80 + 2, 300) == RESIZE - EDGE_LEFT);
    CHECK(click_action(80 + 640 - 2, 300) == RESIZE - EDGE_RIGHT);
    CHECK(click_action(300, 80 + 2) == RESIZE - EDGE_TOP);
    CHECK(click_action(300, 80 + 440 - 2) == RESIZE - EDGE_BOTTOM);
    CHECK(click_action(80 + 2, 80 + 2) == RESIZE - (EDGE_LEFT | EDGE_TOP));
    CHECK(click_action(80 + 640 - 2, 80 + 440 - 2) == RESIZE - (EDGE_RIGHT | EDGE_BOTTOM));
    CHECK(click_action(80 + 640 - 2, 80 + 10) == RESIZE - (EDGE_RIGHT | EDGE_TOP));   // near a corner on the side
    CHECK(click_action(80 + 10, 80 + 440 - 2) == RESIZE - (EDGE_LEFT | EDGE_BOTTOM)); // near a corner on the bottom
    CHECK(click_action(80 - 3, 300) == RESIZE - EDGE_LEFT);                           // a little outside counts
    CHECK(click_action(80 - 8, 300) == NO_ACTION);                                    // shadow / grip band
    CHECK(click_action(80 - 12, 300) == DESKTOP_CLICK);                               // well outside: the desktop
    {   // a window that hangs over the bottom bar does not take clicks meant for it
        const Frame keep = slots[cur].frame;
        set_frame({100, 500, 400, 300});
        CHECK(click_action(480, 590) == NO_ACTION);
        set_frame(keep);
    }
    cur = -1;
    {   // a window smaller than 640 by 440 cuts the app off: clicks on the cut-off part are spent
        cur = a; set_frame({100, 100, 500, 350});
        CHECK(click_action(300, 100 + 400) == SWALLOW);          // below the window, inside the 640x440 area
        CHECK(click_action(100 + 560, 300) == SWALLOW);          // right of it
        CHECK(click_action(100 + 700, 300) == DESKTOP_CLICK);     // beyond the app's area: the desktop
        CHECK(click_action(300, 300) == NO_ACTION);              // inside the window
        set_frame({80, 80, 640, 440});
        CHECK(click_action(300, 80 + 445) == NO_ACTION);         // a full-size window cuts nothing off
        cur = -1;
    }
    {
        const Frame r0{100, 100, 500, 400};
        Frame r = resized(r0, EDGE_RIGHT, 50, 999);                 // wider only
        CHECK(r.x == 100 && r.y == 100 && r.w == 550 && r.h == 400);
        r = resized(r0, EDGE_LEFT, -40, 0);                         // grows to the left
        CHECK(r.x == 60 && r.w == 540);
        r = resized(r0, EDGE_LEFT, 450, 0);                         // cannot get narrower than MIN_W
        CHECK(r.w == MIN_W && r.x + r.w == 600);
        r = resized(r0, EDGE_LEFT, -150, 0);                        // may grow past the left edge
        CHECK(r.x == -50 && r.w == 650);
        r = resized(r0, EDGE_BOTTOM | EDGE_RIGHT, -999, -999);
        CHECK(r.w == MIN_W && r.h == MIN_H && r.x == 100 && r.y == 100);
        r = resized(r0, EDGE_TOP, 0, -999);                         // stops under the top bar
        CHECK(r.y == work_area().y && r.y + r.h == 500);
        r = resized(r0, EDGE_RIGHT | EDGE_BOTTOM, 300, 300);        // past the right and bottom too
        CHECK(r.w == 800 && r.h == 700);
    }

    // Where windows go.
    set_screen(800, 600);
    Frame df = default_frame();
    CHECK(df.x == 80 && df.y == 80 && df.w == 640 && df.h == 440);
    set_screen(400, 300);
    df = default_frame();
    CHECK(df.w == 352 && df.h == 188 && df.x == 24 && df.y == 56);   // small screens shrink it
    set_screen(800, 600);
    const Frame area = work_area();
    CHECK(area.x == 0 && area.y == 42 && area.w == 800 && area.h == 502);
    Frame cl = clamp_frame({-50, 0, 640, 440});                    // partly off the left is fine; not into the top bar
    CHECK(cl.x == -50 && cl.y == 42);
    cl = clamp_frame({-2000, 100, 640, 440});                      // far off the left: the buttons stay on screen
    CHECK(cl.x == -(640 - KEEP_LEFT));
    cl = clamp_frame({500, 700, 640, 440});                        // off the right and the bottom: title bar stays above the bottom bar
    CHECK(cl.x == 500 && cl.y == 42 + 502 - TITLE_H);
    cl = clamp_frame({5000, 100, 640, 440});                       // far off the right: some of the title bar stays
    CHECK(cl.x == 800 - KEEP_RIGHT);
    cl = clamp_frame({10, 100, 900, 700});                         // bigger than the screen
    CHECK(cl.x == 10 && cl.y == 100);

    // Moving, maximising and restoring.
    CHECK(frame_of(a).x == 80 && !slots[a].placed);               // centred until moved
    move_to(a, 200, 60);
    CHECK(slots[a].placed && frame_of(a).x == 200 && frame_of(a).y == 60 && frame_of(a).w == 640);
    toggle_maximise(a);
    CHECK(slots[a].maximised && frame_of(a).x == 0 && frame_of(a).y == 42 &&
          frame_of(a).w == 800 && frame_of(a).h == 502);
    move_to(a, 5, 5);                                             // ignored while maximised
    CHECK(frame_of(a).w == 800);
    toggle_maximise(a);                                           // restore: back where it was
    CHECK(!slots[a].maximised && frame_of(a).x == 200 && frame_of(a).y == 60 && frame_of(a).w == 640);
    toggle_maximise(b);                                           // never moved: restores to centre
    toggle_maximise(b);
    CHECK(frame_of(b).x == 80 && frame_of(b).y == 80 && frame_of(b).w == 640);
    cur = b;
    CHECK(current_frame().x == 80);
    cur = -1;
    CHECK(current_frame().x == 80 && current_frame().w == 640);   // the desktop uses the default
    slots[a].placed = false;                                      // back to as it was for the rest
    slots[b].placed = false;

    // Start the second window, then bring the first back: state is intact.
    CHECK(resume(b) == Outcome::Minimised);
    CHECK(log_n == 2 && log_[1] == 20);
    CHECK(resume(a) == Outcome::Minimised);
    CHECK(log_n == 4 && log_[2] == 11 && log_[3] == 42);
    CHECK(take_request() == 1);                            // it asked to switch to slot 1
    CHECK(resume(b) == Outcome::Finished);                 // b's stack kept its 4000 bytes
    CHECK(log_[4] == 21 && log_[5] == 0);
    CHECK(find(CALC) == -1 && open_count() == 1 && state_of(b) == State::Free);
    CHECK(resume(a) == Outcome::Finished);
    CHECK(log_[6] == 13 && open_count() == 0 && find(NOTES) == -1);

    // A freed slot is reused, and the bar order follows opening order.
    const int c = open(CLOCK), d = open(NOTES), e = open(CALC);
    CHECK(c == 0 && d == 1 && e == 2);
    release(c);
    CHECK(open_count() == 2 && dock[0] == 1 && dock[1] == 2);
    const int f = open(CLOCK);
    CHECK(f == 0 && dock[2] == 0 && dock_hit(dock_button(2).x + 1, dock_button(2).y + 1) == 0);

    // Capacity: with room for 7 buttons the 8th app is refused.
    reset();
    CHECK(open_count() == 0 && find(NOTES) == -1);
    const char* names[9] = {"a1", "a2", "a3", "a4", "a5", "a6", "a7", "a8", "a9"};
    int opened = 0;
    for (int i = 0; i < 9; ++i) if (open(names[i]) >= 0) ++opened;
    CHECK(opened == 7);

    // Clicking the desktop while a window shows goes back to the desktop.
    reset();
    set_screen(800, 600);
    const int w = open(NOTES);
    cur = w;
    slots[w].frame = {200, 100, 400, 300};
    CHECK(click_action(50, 200) == DESKTOP_CLICK);               // left of the window
    CHECK(click_px == 50 && click_py == 200);                    // and where it was
    CHECK(click_action(150, 500) == DESKTOP_CLICK);              // below it
    CHECK(click_action(603, 200) != DESKTOP_CLICK);                 // its shadow is still the window
    CHECK(click_action(300, 200) == NO_ACTION);                  // inside the window: the app's
    CHECK(click_action(50, 10) == NO_ACTION);                    // the top bar keeps its menus
    CHECK(click_action(50, 580) != DESKTOP_CLICK);               // the bottom bar is its own thing
    popup_open = true;
    CHECK(click_action(50, 200) == NO_ACTION);                   // a pop-up menu gets the click
    popup_open = false;
    cur = -1;
    CHECK(click_action(50, 200) == NO_ACTION);                   // on the desktop itself: nothing to do

    std::printf("%d checks, 0 failures\n", checks);
    return 0;
}
