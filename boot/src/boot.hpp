#pragma once
#include "../../../zanop-kernel/src/types.hpp"

// First-boot experience: a logo animation on every boot, and -- the very
// first time the OS boots -- a choice between trying the live desktop or
// jumping straight into Setup. boot::run() replaces the splash the kernel's
// main.cpp used to paint once a framebuffer is up (see main.cpp wiring).
namespace boot {

enum class FirstBootChoice : std::uint8_t {
    None,    // not a first boot / choice not needed
    TryIt,   // boot into the live desktop without installing
    Setup,   // go straight into the graphical installer
};

// Plays the boot animation. Call right after the framebuffer is available.
void play_animation();

// Shows the Try It Out / Setup menu. Only offered once: the answer is
// persisted to a marker file on the mounted volume, so later boots skip it.
FirstBootChoice run_first_boot_menu();

} // namespace boot
