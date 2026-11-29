#pragma once
// Scrollbar geometry for lists that show a window of rows. Pure arithmetic, so
// it can be tested on the host. Header-only: the kernel Makefile lists source
// files explicitly.
namespace std { using size_t = decltype(sizeof(0)); }

namespace desktop_shell {
namespace scrollbar {

constexpr std::size_t MIN_THUMB = 16;

// Largest first-visible row for `total` rows with `visible` shown at a time.
constexpr std::size_t max_first(std::size_t total, std::size_t visible) {
    return total > visible ? total - visible : 0;
}

// Height of the thumb inside a track `track_h` pixels tall.
constexpr std::size_t thumb_height(std::size_t track_h, std::size_t total, std::size_t visible) {
    if (total <= visible || total == 0) return track_h;
    std::size_t h = track_h * visible / total;
    if (h < MIN_THUMB) h = MIN_THUMB;
    return h > track_h ? track_h : h;
}

// Top of the thumb (offset from the top of the track) for row `first`.
constexpr std::size_t thumb_offset(std::size_t track_h, std::size_t total,
                                   std::size_t visible, std::size_t first) {
    const std::size_t range = max_first(total, visible);
    if (range == 0) return 0;
    if (first > range) first = range;
    return (track_h - thumb_height(track_h, total, visible)) * first / range;
}

// First visible row for a click `offset` pixels below the top of the track:
// the thumb is centred on the click.
constexpr std::size_t first_for_click(std::size_t track_h, std::size_t total,
                                      std::size_t visible, std::size_t offset) {
    const std::size_t range = max_first(total, visible);
    const std::size_t thumb = thumb_height(track_h, total, visible);
    if (range == 0 || track_h <= thumb) return 0;
    const std::size_t half = thumb / 2;
    const std::size_t top = offset > half ? offset - half : 0;
    std::size_t first = top * range / (track_h - thumb);
    return first > range ? range : first;
}

} // namespace scrollbar
} // namespace desktop_shell
