#pragma once

// Named time zones for the Clock app. Each zone is a fixed offset from UTC in
// minutes (standard time, no daylight saving): the clock reads the hardware
// clock as UTC and adds the zone's offset. The offset is what gets saved, so
// the save file stays the one the manual +/- offset already uses.
namespace desktop_shell::timezones {

struct Zone {
    int minutes;
    const char* name;
};

inline constexpr Zone ZONES[] = {
    {-720, "DATE LINE WEST"},
    {-660, "PAGO PAGO"},
    {-600, "HONOLULU"},
    {-540, "ANCHORAGE"},
    {-480, "LOS ANGELES"},
    {-420, "DENVER"},
    {-360, "CHICAGO"},
    {-300, "NEW YORK"},
    {-240, "HALIFAX"},
    {-210, "ST JOHNS"},
    {-180, "SAO PAULO"},
    {-120, "SOUTH GEORGIA"},
    {-60,  "AZORES"},
    {0,    "UTC / ACCRA / LONDON"},
    {60,   "PARIS / BERLIN / LAGOS"},
    {120,  "CAIRO / ATHENS"},
    {180,  "MOSCOW / NAIROBI"},
    {210,  "TEHRAN"},
    {240,  "DUBAI"},
    {270,  "KABUL"},
    {300,  "KARACHI"},
    {330,  "DELHI"},
    {345,  "KATHMANDU"},
    {360,  "DHAKA"},
    {390,  "YANGON"},
    {420,  "BANGKOK"},
    {480,  "BEIJING / SINGAPORE"},
    {540,  "TOKYO / SEOUL"},
    {570,  "ADELAIDE"},
    {600,  "SYDNEY"},
    {660,  "NOUMEA"},
    {720,  "AUCKLAND"},
    {765,  "CHATHAM"},
    {780,  "TONGA"},
    {840,  "KIRITIMATI"},
};

inline constexpr unsigned COUNT = sizeof(ZONES) / sizeof(ZONES[0]);

// Every offset appears once, so the zone found for an offset is the zone shown.
// The first zone with this offset, or -1 when the offset is a custom one.
inline int find(int minutes) {
    for (unsigned i = 0; i < COUNT; ++i)
        if (ZONES[i].minutes == minutes) return static_cast<int>(i);
    return -1;
}

// "UTC+05:45" into `out` (10 bytes).
inline void format_offset(int minutes, char (&out)[10]) {
    const unsigned magnitude = static_cast<unsigned>(minutes < 0 ? -minutes : minutes);
    out[0] = 'U'; out[1] = 'T'; out[2] = 'C';
    out[3] = minutes < 0 ? '-' : '+';
    out[4] = static_cast<char>('0' + magnitude / 60 / 10);
    out[5] = static_cast<char>('0' + magnitude / 60 % 10);
    out[6] = ':';
    out[7] = static_cast<char>('0' + magnitude % 60 / 10);
    out[8] = static_cast<char>('0' + magnitude % 60 % 10);
    out[9] = '\0';
}

}  // namespace desktop_shell::timezones
