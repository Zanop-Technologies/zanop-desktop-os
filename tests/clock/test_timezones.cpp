#include "../../shell/src/timezones.hpp"
#include "../../shell/src/clock_offset.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>

int main() {
    using namespace desktop_shell;
    unsigned char data[clock_offset::SIZE]{};
    int decoded = 0;
    int checks = 0;
    for (unsigned i = 0; i < timezones::COUNT; ++i) {
        const auto& zone = timezones::ZONES[i];
        // Every zone must be savable in the clock save file.
        assert(clock_offset::encode(zone.minutes, data));
        assert(clock_offset::decode(data, decoded) && decoded == zone.minutes);
        assert(zone.name != nullptr && zone.name[0] != '\0' && std::strlen(zone.name) <= 24);
        // The list runs west to east.
        if (i > 0) assert(zone.minutes > timezones::ZONES[i - 1].minutes);   // west to east, each offset once
        // find() returns the first zone with that offset.
        const int found = timezones::find(zone.minutes);
        assert(found >= 0 && timezones::ZONES[found].minutes == zone.minutes && found == static_cast<int>(i));
        checks += 4;
    }
    assert(timezones::find(1) == -1);      // a custom 1-minute offset has no zone
    assert(timezones::find(15) == -1);
    char text[10];
    timezones::format_offset(0, text);    assert(!std::strcmp(text, "UTC+00:00"));
    timezones::format_offset(345, text);  assert(!std::strcmp(text, "UTC+05:45"));
    timezones::format_offset(-210, text); assert(!std::strcmp(text, "UTC-03:30"));
    timezones::format_offset(-720, text); assert(!std::strcmp(text, "UTC-12:00"));
    timezones::format_offset(840, text);  assert(!std::strcmp(text, "UTC+14:00"));
    std::printf("%u zones, %d checks, 7 lookup and format checks passed\n", timezones::COUNT, checks);
}
