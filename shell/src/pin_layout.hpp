#pragma once
// Pure logic behind the pinned desktop icons: where the n-th visible icon sits
// and how the pin set is stored. No kernel dependencies, so it is unit tested
// on the host (tests/shell/test_pin_layout.cpp).

namespace pin_layout {

// No standard headers: the kernel build is freestanding.
using size_type = decltype(sizeof(0));
using byte = unsigned char;

constexpr size_type ROWS = 4;           // icons per column
constexpr size_type FIRST_X = 32;
constexpr size_type FIRST_Y = 86;
constexpr size_type COLUMN_STEP = 100;
constexpr size_type ROW_STEP = 88;

// Icons fill a column top to bottom, then the next column. Visible icons are
// packed in order, so unpinning one moves the rest up and leaves no gap.
constexpr size_type slot_x(size_type index) { return FIRST_X + (index / ROWS) * COLUMN_STEP; }
constexpr size_type slot_y(size_type index) { return FIRST_Y + (index % ROWS) * ROW_STEP; }

// Saved form: 'P','I','N','1', mask, mask ^ all (the last byte catches damage).
constexpr size_type FILE_SIZE = 6;

inline void encode(unsigned mask, unsigned all, byte out[FILE_SIZE]) {
    out[0] = 'P'; out[1] = 'I'; out[2] = 'N'; out[3] = '1';
    out[4] = static_cast<byte>(mask);
    out[5] = static_cast<byte>(mask ^ all);
}

// Returns false (and leaves mask alone) for a missing, short or damaged file.
inline bool decode(const byte* data, size_type size, unsigned all, unsigned& mask) {
    if (!data || size != FILE_SIZE) return false;
    if (data[0] != 'P' || data[1] != 'I' || data[2] != 'N' || data[3] != '1') return false;
    if ((static_cast<unsigned>(data[4]) ^ data[5]) != all) return false;
    mask = data[4];
    return true;
}

} // namespace pin_layout
