#!/usr/bin/env python3
"""Embeds the 52-card solitaire deck + card back as C++ RGB bitmaps.

Sources: assets/cards/*.svg (drawn from scratch in this repo, CC0 -- no
third-party card art is used, so the whole deck stays license-clean).

Emits shell/src/embedded_cards.hpp with:
    CARD_W, CARD_H            -- pixel size of one card bitmap
    CARD_BACK_RGB             -- the shared card back
    CARD_EMPTY_RGB            -- empty stock/waste/foundation slot
    CARD_FACE_RGB[52]         -- faces indexed by solitaire's deck order:
                                 index = suit * 13 + (rank - 1),
                                 suit 0 spades, 1 hearts, 2 clubs, 3 diamonds.
                                 Suit/rank glyphs are BAKED IN, so the game
                                 just blits the right card.
    CARD_GLYPH_SUIT[52], CARD_GLYPH_RANK[52] -- tiny top-left-corner glyph
                                 bitmaps (rank over suit) for the corner pip.

Run:  python3 assets/cards/build_cards.py
"""
from io import BytesIO
from pathlib import Path

import cairosvg
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
CARD_DIR = ROOT / "assets" / "cards"
OUTPUT = ROOT / "shell" / "src" / "embedded_cards.hpp"

CARD_W, CARD_H = 56, 78        # must match the game layout in apps_gui.cpp
GLYPH_W, GLYPH_H = 14, 26      # top-left corner pip (rank line + suit line)

SUITS = ("spades", "hearts", "clubs", "diamonds")
RANKS = ("ace", "2", "3", "4", "5", "6", "7", "8", "9", "10", "jack",
         "queen", "king")


def render(name: str, width: int, height: int) -> bytes:
    png = cairosvg.svg2png(
        url=str(CARD_DIR / f"{name}.svg"),
        output_width=width,
        output_height=height,
    )
    image = Image.open(BytesIO(png)).convert("RGBA")
    # Cards are drawn on the felt; keep them opaque by compositing onto the
    # table colour so blitting needs no per-pixel alpha.
    background = Image.new("RGBA", image.size, (12, 24, 36, 255))
    background.alpha_composite(image)
    return background.convert("RGB").tobytes()


def format_array(name: str, pixels: bytes, declared: str) -> str:
    lines = []
    for offset in range(0, len(pixels), 18):
        chunk = pixels[offset:offset + 18]
        last = offset + 18 >= len(pixels)
        lines.append("    " + ", ".join(f"0x{value:02x}" for value in chunk)
                     + ("" if last else ","))
    body = "\n".join(lines)
    return f"inline constexpr unsigned char {name}{declared} = {{\n{body}\n}};"


def main() -> None:
    parts = [
        "#pragma once",
        "",
        "// GENERATED FILE -- do not edit by hand.",
        "// Source: assets/cards/*.svg, rasterised by assets/cards/build_cards.py.",
        "// Card faces carry baked-in suit/rank artwork; the solitaire game blits",
        "// them directly. Index order matches SolState: suit*13 + (rank - 1).",
        "namespace cards {",
        "",
        f"inline constexpr unsigned int CARD_W = {CARD_W};",
        f"inline constexpr unsigned int CARD_H = {CARD_H};",
        f"inline constexpr unsigned int CARD_GLYPH_W = {GLYPH_W};",
        f"inline constexpr unsigned int CARD_GLYPH_H = {GLYPH_H};",
        "",
        format_array("CARD_BACK_RGB", render("back", CARD_W, CARD_H),
                     f"[{CARD_W * CARD_H * 3}]"),
        format_array("CARD_EMPTY_RGB", render("empty", CARD_W, CARD_H),
                     f"[{CARD_W * CARD_H * 3}]"),
    ]
    faces = []
    glyphs = []
    for suit_index, suit in enumerate(SUITS):
        for rank_index, rank in enumerate(RANKS):
            index = suit_index * 13 + rank_index
            faces.append(format_array(
                f"CARD_FACE_RGB_{index}",
                render(f"{rank}-of-{suit}", CARD_W, CARD_H),
                f"[{CARD_W * CARD_H * 3}]"))
            glyphs.append(format_array(
                f"CARD_GLYPH_{index}",
                render(f"{rank}-of-{suit}-glyph", GLYPH_W, GLYPH_H),
                f"[{GLYPH_W * GLYPH_H * 3}]"))
    # The arrays must be defined before the tables that point at them.
    parts += faces + glyphs
    parts += ["// One flat array of pointers keeps the game loop simple."]
    parts.append(
        "inline constexpr const unsigned char* const CARD_FACE_RGB[52] = {\n    "
        + ",\n    ".join(f"CARD_FACE_RGB_{i}" for i in range(52)) + "\n};")
    parts.append(
        "inline constexpr const unsigned char* const CARD_GLYPH_RGB[52] = {\n    "
        + ",\n    ".join(f"CARD_GLYPH_{i}" for i in range(52)) + "\n};")
    parts += ["", "} // namespace cards"]
    OUTPUT.write_text("\n".join(parts) + "\n", encoding="ascii")
    print(f"wrote {OUTPUT}: 52 faces + back + empty + 52 corner glyphs")


if __name__ == "__main__":
    main()
