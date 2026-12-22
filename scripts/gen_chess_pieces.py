#!/usr/bin/env python3
"""Writes src/images/ChessPieces.h: the chess pieces as 1-bit images in panel pixels.

The shapes are the chess symbols of the Noto Sans Symbols 2 font (SIL Open Font
License 1.1; the committed header was made from version 2.008), drawn with
ImageMagick. The notice is in licenses/fonts.txt: update it when the font
changes. Each piece gets two images of SIZE x SIZE: the ink, and a mask that
covers the piece with a thin border around it. The firmware paints the mask
white and the ink black, so a piece reads on a light and on a dark square.

Needs ImageMagick (magick) on the PATH and the font file:

    python3 scripts/gen_chess_pieces.py [path/to/NotoSansSymbols2-Regular.ttf]
"""

import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "src/images/ChessPieces.h"
DEFAULT_FONT = "/usr/share/fonts/noto/NotoSansSymbols2-Regular.ttf"

SIZE = 68  # the images are SIZE x SIZE
INK_HEIGHT = 60  # rows from the highest ink of any piece to the lowest
BORDER = 2  # white border around a piece, in pixels
# White then black, each in the order of chess::PieceType: pawn, knight, bishop, rook, queen, king.
SYMBOLS = "\u2659\u2658\u2657\u2656\u2655\u2654\u265f\u265e\u265d\u265c\u265b\u265a"


def render(symbol, font, pointsize):
    """The symbol as rows of booleans (True = ink)."""
    data = subprocess.run(
        ["magick", "-background", "white", "-fill", "black", "-font", font, "-pointsize", str(pointsize),
         f"label:{symbol}", "-colorspace", "Gray", "-threshold", "50%", "pbm:-"],
        check=True, capture_output=True,
    ).stdout
    # P4 header: magic, width, height, each followed by whitespace; no comments from magick.
    fields = data.split(maxsplit=3)
    assert fields[0] == b"P4", fields[0]
    width, height = int(fields[1]), int(fields[2])
    row_bytes = (width + 7) // 8
    bits = data[len(data) - row_bytes * height:]
    return [[bool(bits[y * row_bytes + (x >> 3)] & (0x80 >> (x & 7))) for x in range(width)] for y in range(height)]


def ink_rows(image):
    rows = [y for y, row in enumerate(image) if any(row)]
    return rows[0], rows[-1]


def ink_columns(image):
    columns = [x for row in image for x, on in enumerate(row) if on]
    return min(columns), max(columns)


def render_all(font):
    """All symbols at the largest point size where their ink spans at most INK_HEIGHT rows."""
    best = None
    for pointsize in range(40, 121):
        images = [render(symbol, font, pointsize) for symbol in SYMBOLS]
        top = min(ink_rows(image)[0] for image in images)
        bottom = max(ink_rows(image)[1] for image in images)
        if bottom - top + 1 > INK_HEIGHT:
            break
        best = (images, top, bottom)
    assert best, "no point size fits"
    return best


def place(image, top, bottom):
    """The symbol in a SIZE x SIZE cell: centered across, all pieces on one base line."""
    left, right = ink_columns(image)
    x0 = (SIZE - (right - left + 1)) // 2
    y0 = (SIZE - (bottom - top + 1)) // 2
    cell = [[False] * SIZE for _ in range(SIZE)]
    for y in range(top, bottom + 1):
        for x in range(left, right + 1):
            if image[y][x]:
                cell[y0 + y - top][x0 + x - left] = True
    return cell


def mask_of(cell):
    """The ink, the areas it encloses, and BORDER pixels around them."""
    outside = [[False] * SIZE for _ in range(SIZE)]
    pending = [(x, y) for x in range(SIZE) for y in (0, SIZE - 1)] + [(x, y) for y in range(SIZE) for x in (0, SIZE - 1)]
    while pending:
        x, y = pending.pop()
        if not (0 <= x < SIZE and 0 <= y < SIZE) or outside[y][x] or cell[y][x]:
            continue
        outside[y][x] = True
        pending += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    mask = [[not outside[y][x] for x in range(SIZE)] for y in range(SIZE)]
    for _ in range(BORDER):
        grown = [row[:] for row in mask]
        for y in range(SIZE):
            for x in range(SIZE):
                if mask[y][x]:
                    continue
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    if 0 <= x + dx < SIZE and 0 <= y + dy < SIZE and mask[y + dy][x + dx]:
                        grown[y][x] = True
                        break
        mask = grown
    return mask


def pack(cell):
    packed = []
    for row in cell:
        for start in range(0, SIZE, 8):
            byte = 0
            for bit, on in enumerate(row[start:start + 8]):
                if on:
                    byte |= 0x80 >> bit
            packed.append(byte)
    return packed


def table(name, cells):
    row_bytes = (SIZE + 7) // 8
    lines = [f"static const uint8_t {name}[12][{row_bytes * SIZE}] = {{"]
    for cell in cells:
        data = pack(cell)
        lines.append("    {")
        for offset in range(0, len(data), 16):
            lines.append("        " + ", ".join(f"0x{byte:02X}" for byte in data[offset:offset + 16]) + ",")
        lines.append("    },")
    lines.append("};")
    return lines


def main():
    font = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_FONT
    if not pathlib.Path(font).is_file():
        sys.exit(f"font not found: {font}")
    images, top, bottom = render_all(font)
    cells = [place(image, top, bottom) for image in images]
    lines = [
        "#pragma once",
        "#include <cstdint>",
        "",
        "// The chess pieces in panel pixels. Generated by scripts/gen_chess_pieces.py from the",
        "// chess symbols of Noto Sans Symbols 2 (SIL Open Font License 1.1); do not edit.",
        "// Font license and copyright notice: licenses/fonts.txt.",
        "// Twelve images of ChessPieceSize x ChessPieceSize: White's pawn, knight, bishop, rook,",
        "// queen and king, then Black's. Row-major, most significant bit first, rows padded to",
        "// a byte. Ink: 1 = black. Mask: 1 = the piece and a thin border; painted white first.",
        "",
        f"constexpr int ChessPieceSize = {SIZE};",
        "",
    ]
    # The tables keep this script's layout, so a new run changes only what it must.
    lines.append("// clang-format off")
    lines += table("ChessPieceInk", cells)
    lines.append("")
    lines += table("ChessPieceMask", [mask_of(cell) for cell in cells])
    lines.append("// clang-format on")
    OUT.write_text("\n".join(lines) + "\n")
    print(f"wrote {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
