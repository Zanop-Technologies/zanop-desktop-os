#!/usr/bin/env python3
"""Embeds assets/bootloader-logo/bootloadlogo.png as a C++ byte array.

Emits embedded_logo.hpp (RGBA, row-major, top-left first) for the boot
animation in boot/. Run from anywhere:

    python3 assets/bootloader-logo/build_logo.py
"""
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "assets" / "bootloader-logo" / "bootloadlogo.png"
OUTPUT = ROOT / "assets" / "bootloader-logo" / "embedded_logo.hpp"
LOGO_SIZE = 256  # framebuffer screens are small; 256px keeps the header lean


def main() -> None:
    image = Image.open(SOURCE).convert("RGBA")
    if image.size != (LOGO_SIZE, LOGO_SIZE):
        image = image.resize((LOGO_SIZE, LOGO_SIZE), Image.LANCZOS)
    pixels = image.tobytes()

    lines = [
        "#pragma once",
        "",
        "// GENERATED FILE -- do not edit by hand.",
        f"// Source: assets/bootloader-logo/bootloadlogo.png, scaled to {LOGO_SIZE}x{LOGO_SIZE}.",
        "// Regenerate with: python3 assets/bootloader-logo/build_logo.py",
        "namespace boot_logo {",
        f"constexpr unsigned int LOGO_SIZE = {LOGO_SIZE};",
        "inline constexpr unsigned char RGBA[] = {",
    ]
    for offset in range(0, len(pixels), 18):
        chunk = pixels[offset:offset + 18]
        lines.append("    " + ", ".join(f"0x{value:02x}" for value in chunk) + ",")
    lines += ["};", "} // namespace boot_logo", ""]
    OUTPUT.write_text("\n".join(lines), encoding="ascii")
    print(f"wrote {OUTPUT} ({len(pixels)} pixel bytes)")


if __name__ == "__main__":
    main()
