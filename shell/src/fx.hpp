#pragma once
// Small animations for everything the mouse can click: hover highlight, press
// feedback, and a timer for the slide/pop-in effects.
//
// Like the pointer itself, none of this is drawn into the persistent back
// buffer. Screens only *register* the rectangles that are clickable (add());
// the highlight is painted onto the display after each flip, from the present
// hook in pointer.hpp, so apps need no redraw logic for it.
//
// Header-only on purpose: the kernel's Makefile lists source files explicitly.
#include "../../compositor/src/surface.hpp"

namespace desktop_shell {
namespace fx {

// -- timing -----------------------------------------------------------------
// Zanop has no timer interrupt in the shell, so delays are measured with the
// CPU timestamp counter, calibrated once against the PC's 1.193 MHz timer chip
// (PIT channel 2, ~10 ms). If the chip does not answer, a conservative
// default is used so delays are still short rather than endless.
inline std::uint64_t ticks_per_ms = 0;

inline std::uint64_t rdtsc() {
    std::uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (static_cast<std::uint64_t>(hi) << 32) | lo;
}
inline void out8(std::uint16_t port, std::uint8_t value) {
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}
inline std::uint8_t in8(std::uint16_t port) {
    std::uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

inline void calibrate() {
    if (ticks_per_ms != 0) return;
    out8(0x61, static_cast<std::uint8_t>((in8(0x61) & 0xFC) | 0x01)); // gate on, speaker off
    out8(0x43, 0xB0);                                                 // ch 2, lo/hi, mode 0
    out8(0x42, 11932 & 0xFF);                                         // 11932 ticks = 10 ms
    out8(0x42, 11932 >> 8);
    const std::uint64_t start = rdtsc();
    unsigned guard = 0;
    while (!(in8(0x61) & 0x20) && ++guard < 20000000u) {}
    const std::uint64_t spent = rdtsc() - start;
    ticks_per_ms = (guard < 20000000u && spent > 10000) ? spent / 10 : 2000000;
}

inline void delay_ms(unsigned ms) {
    calibrate();
    const std::uint64_t until = rdtsc() + ticks_per_ms * ms;
    while (rdtsc() < until) __asm__ volatile("pause");
}

// -- clickable rectangles ---------------------------------------------------
struct Rect { std::size_t x, y, w, h; };
constexpr std::size_t MAX_HOT = 96;
inline Rect hot[MAX_HOT];
inline std::size_t hot_count = 0;

// Called whenever a screen starts a fresh frame.
inline void clear() { hot_count = 0; }

inline void add(std::size_t x, std::size_t y, std::size_t w, std::size_t h) {
    if (hot_count < MAX_HOT) hot[hot_count++] = {x, y, w, h};
}

// Topmost (last registered) rectangle containing the point, or -1.
inline int hot_at(int px, int py) {
    for (std::size_t i = hot_count; i-- > 0;) {
        const Rect& r = hot[i];
        if (px >= static_cast<int>(r.x) && px < static_cast<int>(r.x + r.w) &&
            py >= static_cast<int>(r.y) && py < static_cast<int>(r.y + r.h)) return static_cast<int>(i);
    }
    return -1;
}

// -- painting ---------------------------------------------------------------
constexpr std::size_t SAVE_PIXELS = 32768;
inline std::uint32_t saved[SAVE_PIXELS];

inline int cur = -1;            // rectangle currently highlighted
inline int level = 100;         // 0..100: how far the highlight has faded in
inline bool busy = false;       // painting; ignore the present hook
inline int px = 0, py = 0;      // pointer position (set by pointer.hpp)
inline bool pdown = false;      // left button held

// Mixes every colour byte of `pixel` toward 255 (amount > 0) or toward 0
// (amount < 0), by |amount|/256. Works for any 8-bit-per-channel layout.
inline std::uint32_t mix(std::uint32_t pixel, int amount) {
    std::uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        const int v = static_cast<int>((pixel >> shift) & 0xFF);
        const int target = amount > 0 ? 255 : 0;
        const int a = amount > 0 ? amount : -amount;
        const int n = v + (target - v) * a / 256;
        out |= static_cast<std::uint32_t>(n) << shift;
    }
    return out;
}

// Puts the highlight for rectangle `index` on the display only: tint it in the
// back buffer, flip just that rectangle, then put the back buffer back.
inline void paint(int index, int amount_level, bool pressed) {
    if (index < 0 || static_cast<std::size_t>(index) >= hot_count || !surface::graphics_available()) return;
    const Rect r = hot[index];
    if (r.w == 0 || r.h == 0 || r.w * r.h > SAVE_PIXELS) return;
    if (r.x + r.w > surface::pixel_width() || r.y + r.h > surface::pixel_height()) return;
    for (std::size_t row = 0; row < r.h; ++row)
        for (std::size_t col = 0; col < r.w; ++col)
            saved[row * r.w + col] = surface::read_pixel_raw(r.x + col, r.y + row);
    const int amount = (pressed ? -90 : 56) * amount_level / 100;
    for (std::size_t row = 0; row < r.h; ++row)
        for (std::size_t col = 0; col < r.w; ++col)
            surface::draw_pixel_raw(r.x + col, r.y + row, mix(saved[row * r.w + col], amount));
    if (amount_level >= 60) {
        const surface::Color edge{83, 220, 206};
        surface::fill_pixel_rect(r.x, r.y, r.w, 2, edge);
        surface::fill_pixel_rect(r.x, r.y + r.h - 2, r.w, 2, edge);
        surface::fill_pixel_rect(r.x, r.y, 2, r.h, edge);
        surface::fill_pixel_rect(r.x + r.w - 2, r.y, 2, r.h, edge);
    }
    busy = true;
    surface::present_rect(r.x, r.y, r.w, r.h);
    busy = false;
    for (std::size_t row = 0; row < r.h; ++row)
        for (std::size_t col = 0; col < r.w; ++col)
            surface::draw_pixel_raw(r.x + col, r.y + row, saved[row * r.w + col]);
}

// Runs after every flip (from the present hook): re-applies the highlight,
// since the flip just overwrote it with the plain back buffer.
inline void on_flip() {
    if (busy) return;
    const int idx = hot_at(px, py);
    if (idx != cur) { cur = idx; level = 100; }
    if (cur >= 0) paint(cur, level, pdown);
}

// The pointer moved: drop the old highlight and fade the new one in.
inline void on_move() {
    const int idx = hot_at(px, py);
    if (idx == cur) return;
    const int old = cur;
    cur = idx;
    if (old >= 0 && static_cast<std::size_t>(old) < hot_count) {
        busy = true;
        surface::present_rect(hot[old].x, hot[old].y, hot[old].w, hot[old].h);
        busy = false;
    }
    if (cur < 0) return;
    for (int step = 1; step <= 3; ++step) {            // ~24 ms fade-in
        level = step * 34 > 100 ? 100 : step * 34;
        paint(cur, level, pdown);
        delay_ms(8);
    }
    level = 100;
}

// A press on a highlighted rectangle: show it pushed in for a moment so the
// click is visible before the screen reacts to it.
inline void flash_pressed() {
    if (cur < 0) return;
    paint(cur, 100, true);
    delay_ms(70);
}

// Reveals the top-down part of the rectangle from the back buffer to the
// display in steps (menus sliding open). The caller draws the finished screen
// into the back buffer first and does NOT present it.
inline void slide_down(std::size_t x, std::size_t y, std::size_t w, std::size_t h) {
    const int steps = 6;
    for (int i = 1; i <= steps; ++i) {
        surface::present_rect(x, y, w, h * static_cast<std::size_t>(i) / steps);
        if (i < steps) delay_ms(12);
    }
}

} // namespace fx
} // namespace desktop_shell
