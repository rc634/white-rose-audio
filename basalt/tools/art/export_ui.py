"""Writes source/ui/PixelData.h: the game's palette and its two pixel fonts, for
the plugin's panel to draw with.

  palette  : every ramp of palette.py, as 0xAARRGGBB
  big font : font_pixel.py's 5x7 capitals (the game's menus and banners)
  tiny font: the 3x5 TinyFont of game/scripts/ui/tiny_font.gd (the bestiary's)

Run:  python3 tools/art/export_ui.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
from palette import ORDER, RAMPS  # noqa: E402
from font_pixel import G as BIG  # noqa: E402

# tiny_font.gd's glyphs (3x5), "X" = ink
TINY = {
    "A": [".X.", "X.X", "XXX", "X.X", "X.X"], "B": ["XX.", "X.X", "XX.", "X.X", "XX."],
    "C": [".XX", "X..", "X..", "X..", ".XX"], "D": ["XX.", "X.X", "X.X", "X.X", "XX."],
    "E": ["XXX", "X..", "XX.", "X..", "XXX"], "F": ["XXX", "X..", "XX.", "X..", "X.."],
    "G": [".XX", "X..", "X.X", "X.X", ".XX"], "H": ["X.X", "X.X", "XXX", "X.X", "X.X"],
    "I": ["XXX", ".X.", ".X.", ".X.", "XXX"], "J": ["..X", "..X", "..X", "X.X", ".X."],
    "K": ["X.X", "X.X", "XX.", "X.X", "X.X"], "L": ["X..", "X..", "X..", "X..", "XXX"],
    "M": ["X.X", "XXX", "XXX", "X.X", "X.X"], "N": ["XX.", "X.X", "X.X", "X.X", "X.X"],
    "O": [".X.", "X.X", "X.X", "X.X", ".X."], "P": ["XX.", "X.X", "XX.", "X..", "X.."],
    "Q": [".X.", "X.X", "X.X", "XX.", ".XX"], "R": ["XX.", "X.X", "XX.", "X.X", "X.X"],
    "S": [".XX", "X..", ".X.", "..X", "XX."], "T": ["XXX", ".X.", ".X.", ".X.", ".X."],
    "U": ["X.X", "X.X", "X.X", "X.X", "XXX"], "V": ["X.X", "X.X", "X.X", "X.X", ".X."],
    "W": ["X.X", "X.X", "XXX", "XXX", "X.X"], "X": ["X.X", "X.X", ".X.", "X.X", "X.X"],
    "Y": ["X.X", "X.X", ".X.", ".X.", ".X."], "Z": ["XXX", "..X", ".X.", "X..", "XXX"],
    "0": ["XXX", "X.X", "X.X", "X.X", "XXX"], "1": [".X.", "XX.", ".X.", ".X.", "XXX"],
    "2": ["XX.", "..X", ".X.", "X..", "XXX"], "3": ["XX.", "..X", ".X.", "..X", "XX."],
    "4": ["X.X", "X.X", "XXX", "..X", "..X"], "5": ["XXX", "X..", "XX.", "..X", "XX."],
    "6": [".XX", "X..", "XXX", "X.X", "XXX"], "7": ["XXX", "..X", ".X.", ".X.", ".X."],
    "8": ["XXX", "X.X", "XXX", "X.X", "XXX"], "9": ["XXX", "X.X", "XXX", "..X", "XX."],
    ".": ["...", "...", "...", "...", ".X."], ",": ["...", "...", "...", ".X.", "X.."],
    "!": [".X.", ".X.", ".X.", "...", ".X."], "?": ["XX.", "..X", ".X.", "...", ".X."],
    "'": [".X.", ".X.", "...", "...", "..."], "-": ["...", "...", "XXX", "...", "..."],
    ":": ["...", ".X.", "...", ".X.", "..."], "/": ["..X", "..X", ".X.", "X..", "X.."],
    "(": [".X.", "X..", "X..", "X..", ".X."], ")": [".X.", "..X", "..X", "..X", ".X."],
    "+": ["...", ".X.", "XXX", ".X.", "..."], "%": ["X.X", "..X", ".X.", "X..", "X.X"],
}


def rows_to_bits(rows, on):
    """Each row as an int, leftmost pixel in the highest used bit; plus the width."""
    w = len(rows[0])
    return w, [sum(1 << (w - 1 - x) for x, ch in enumerate(r) if ch in on) for r in rows]


def main():
    out = ["// Made by tools/art/export_ui.py from the game's palette.py and pixel fonts - do not edit.",
           "#pragma once", "#include <cstdint>", "", "namespace tokki::ui {", "",
           "// ---- the palette (palette.py), dark to light in each ramp"]
    for name in ORDER:
        cols = ", ".join("0xff%02x%02x%02xu" % rgb for rgb in RAMPS[name])
        out.append(f"inline constexpr std::uint32_t {name}[{len(RAMPS[name])}] = {{{cols}}};")
    out += ["", "struct Glyph { char ch; std::uint8_t width; std::uint8_t rows[7]; };", "",
            "// ---- the big font (font_pixel.py): up to 5x7"]
    out.append("inline constexpr Glyph kBigFont[] = {")
    for ch, rows in BIG.items():
        w, bits = rows_to_bits(rows, "1")
        esc = "\\\\" if ch == "\\" else "\\'" if ch == "'" else ch
        out.append(f"    {{'{esc}', {w}, {{{', '.join(map(str, bits))}}}}},")
    out.append("};")
    out += ["", "// ---- the tiny font (tiny_font.gd): 3x5"]
    out.append("inline constexpr Glyph kTinyFont[] = {")
    for ch, rows in TINY.items():
        w, bits = rows_to_bits(rows, "X")
        esc = "\\'" if ch == "'" else ch
        out.append(f"    {{'{esc}', {w}, {{{', '.join(map(str, bits + [0, 0]))}}}}},")
    out += ["};", "", "}  // namespace tokki::ui", ""]
    path = os.path.join(os.path.dirname(__file__), "..", "..", "source", "ui", "PixelData.h")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write("\n".join(out))
    print("wrote", os.path.normpath(path))


if __name__ == "__main__":
    main()
