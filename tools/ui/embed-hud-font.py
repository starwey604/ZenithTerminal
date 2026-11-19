#!/usr/bin/env python3
"""Pack the HUD's Fusion Pixel BDF glyphs as horizontal on-pixel runs."""

import argparse
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("font", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("sources", nargs="+", type=Path)
    args = parser.parse_args()

    bdf = args.font.read_text(encoding="utf-8")
    if bdf.startswith("version https://git-lfs.github.com/"):
        parser.exit(1, "HUD font is a Git LFS pointer. Run: git lfs pull --include='assets/fonts/*'\n")

    # HUD strings are UTF-8 source literals; numbers and units can be dynamic.
    required = set(range(32, 127)) | {ord(c) for source in args.sources for c in source.read_text(encoding="utf-8") if not c.isascii()}
    ascent = int(bdf.split("\nFONT_ASCENT ", 1)[1].splitlines()[0])
    glyphs = {}
    for entry in bdf.split("\nSTARTCHAR ")[1:]:
        lines = entry.splitlines()
        i = next(i for i, line in enumerate(lines) if line.startswith("ENCODING "))
        code = int(lines[i].split()[1])
        if code not in required:
            continue
        advance = int(next(s for s in lines if s.startswith("DWIDTH ")).split()[1])
        box = next(s for s in lines if s.startswith("BBX "))
        w, h, left, bottom = map(int, box.split()[1:])
        top = ascent - h - bottom
        runs = []
        bitmap = lines.index("BITMAP") + 1
        for y, row in enumerate(lines[bitmap:bitmap + h], start=top):
            bits = f"{int(row, 16):0{4 * len(row)}b}"[:w]
            x = 0
            # Keep horizontal runs together for one SDL fill call per text line.
            for chunk in bits.split("0"):
                if chunk:
                    runs.append((left + x, y, len(chunk)))
                x += len(chunk) + 1
        glyphs[code] = (advance, runs)

    missing = required - glyphs.keys()
    if missing:
        names = " ".join(f"U+{code:04X} {chr(code)}" for code in sorted(missing))
        parser.exit(1, f"Missing Fusion Pixel HUD glyphs: {names}\n")

    glyph_index = []
    glyph_runs = []
    for code, (advance, runs) in sorted(glyphs.items()):
        glyph_index.append(f"    {{0x{code:04X}, {advance}, {len(glyph_runs)}, {len(runs)}}},")
        glyph_runs.extend("    {%d, %d, %d}," % run for run in runs)

    args.output.write_text("\n".join([
        "// Generated from Fusion Pixel, Copyright (c) 2022 TakWolf; SIL OFL 1.1.",
        "// Copyright and source licenses: assets/fonts/OFL.txt and assets/fonts/LICENSES/.",
        "#pragma once",
        "#include <cstdint>",
        "namespace zenith::ui::detail {",
        "struct PixelGlyph { std::uint32_t code; int advance, first_run, run_count; };",
        "struct PixelRun { std::int8_t x, y, width; };",
        "inline constexpr PixelGlyph pixel_glyphs[]{",
        *glyph_index,
        "};",
        "inline constexpr PixelRun pixel_runs[]{",
        *glyph_runs,
        "};",
        "} // namespace zenith::ui::detail",
        "",
    ]), encoding="utf-8")


if __name__ == "__main__":
    main()
