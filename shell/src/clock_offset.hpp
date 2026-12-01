#pragma once

namespace desktop_shell::clock_offset {
constexpr int MIN = -720;
constexpr int MAX = 840;
constexpr int STEP = 15;
constexpr unsigned SIZE = 6;

inline bool encode(int minutes, unsigned char (&data)[SIZE]) {
    if (minutes < MIN || minutes > MAX || minutes % STEP != 0) return false;
    const auto value = static_cast<unsigned char>((minutes - MIN) / STEP);
    data[0] = 'C'; data[1] = 'L'; data[2] = 'K'; data[3] = '1';
    data[4] = value;
    data[5] = static_cast<unsigned char>(value ^ 0xffu);
    return true;
}

inline bool decode(const unsigned char (&data)[SIZE], int& minutes) {
    if (data[0] != 'C' || data[1] != 'L' || data[2] != 'K' || data[3] != '1' ||
        data[4] > (MAX - MIN) / STEP || (data[4] ^ data[5]) != 0xffu) return false;
    minutes = MIN + data[4] * STEP;
    return true;
}
}
