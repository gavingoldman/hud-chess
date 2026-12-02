#!/usr/bin/env python3
"""Generate chess_assets.h: 12 piece sprites (32x32) and 16 coordinate glyphs.

Every image uses the SDK's LVGL 1.1 INDEXED_4BIT layout:
    64-byte palette (16 BGRA entries) + ceil(width/2) bytes per row,
    even x in the high nibble, odd x in the low nibble.
Palette index 0 is transparent. Pieces use index 1 = outline, 2 = body,
3 = detail lines, so White and Black share one pixel map with different
palettes.

You only need this script to change the artwork; the generated header is
committed. Requires Pillow:  py -m pip install pillow
    py tools/make_assets.py                 (writes ../chess_assets.h)
    py tools/make_assets.py --preview p.png (also writes an enlarged preview)
"""
from __future__ import annotations

import argparse
import pathlib

from PIL import Image, ImageDraw

HERE = pathlib.Path(__file__).resolve().parent
OUTPUT = HERE.parent / "chess_assets.h"

SIZE = 32
SCALE = 8  # supersampling factor for smooth shapes

# Brightness levels 0..15 (the glasses show 16 shades of green).
WHITE_PIECE = {"outline": 0, "body": 15, "detail": 0}   # solid and bright
BLACK_PIECE = {"outline": 11, "body": 5, "detail": 11}  # dim body, lit rim
GLYPH_LEVEL = 9                                          # board coordinates


def poly(draw, points, fill=255):
    draw.polygon([(x * SCALE, y * SCALE) for x, y in points], fill=fill)


def rect(draw, x0, y0, x1, y1, fill=255, radius=0.0):
    box = [x0 * SCALE, y0 * SCALE, x1 * SCALE - 1, y1 * SCALE - 1]
    if radius:
        draw.rounded_rectangle(box, radius=radius * SCALE, fill=fill)
    else:
        draw.rectangle(box, fill=fill)


def circle(draw, cx, cy, r, fill=255):
    draw.ellipse([(cx - r) * SCALE, (cy - r) * SCALE,
                  (cx + r) * SCALE - 1, (cy + r) * SCALE - 1], fill=fill)


def line(draw, points, width, fill=255):
    draw.line([(x * SCALE, y * SCALE) for x, y in points], fill=fill,
              width=max(1, round(width * SCALE)))


def base(draw, x0=7.0, x1=25.0):
    rect(draw, x0, 26, x1, 30.2, radius=1.0)


def draw_pawn(body, detail):
    circle(body, 16, 8.5, 4.6)
    rect(body, 11, 13.2, 21, 15.6, radius=1.0)
    poly(body, [(13.6, 15), (18.4, 15), (20.2, 22), (22.6, 26.2),
                (9.4, 26.2), (11.8, 22)])
    base(body, 8, 24)
    line(detail, [(11.2, 15.4), (20.8, 15.4)], 0.9)


def draw_rook(body, detail):
    base(body, 6, 26)
    rect(body, 8, 22.6, 24, 26.4)
    rect(body, 10, 11.5, 22, 23)
    rect(body, 8, 8.6, 24, 12)
    for x0, x1 in ((8, 12.2), (14.2, 17.8), (19.8, 24)):
        rect(body, x0, 3.6, x1, 9)
    line(detail, [(10.2, 12.2), (21.8, 12.2)], 0.9)
    line(detail, [(10.2, 22.6), (21.8, 22.6)], 0.9)


def draw_knight(body, detail):
    base(body, 7, 26)
    poly(body, [
        (24.5, 26.4), (25.6, 20), (25.8, 14), (24.4, 9), (21.6, 5.6),
        (18.6, 4.2), (17.4, 1.6), (15.6, 4.4), (12.6, 5.8), (9.2, 9.2),
        (6.2, 13.4), (4.8, 16.6), (5.6, 19.2), (8.6, 19.6), (12.2, 17.6),
        (14.6, 18.0), (11.6, 22.2), (9.8, 26.4)])
    circle(detail, 12.6, 9.8, 1.3)                 # eye
    circle(detail, 7.0, 16.6, 0.9)                 # nostril
    line(detail, [(20.8, 6.6), (23.6, 11), (24.4, 16), (23.8, 22)], 0.9)  # mane


def draw_bishop(body, detail):
    base(body, 7, 25)
    rect(body, 10, 22.2, 22, 26.4, radius=0.8)
    poly(body, [(16, 5.2), (19.6, 8.8), (21.6, 13.4), (21.0, 18.2),
                (19.2, 22.6), (12.8, 22.6), (11.0, 18.2), (10.4, 13.4),
                (12.4, 8.8)])
    circle(body, 16, 4.0, 2.3)
    line(detail, [(16.6, 10.0), (20.2, 14.6)], 1.5)  # mitre slit
    line(detail, [(10.6, 22.4), (21.4, 22.4)], 0.9)


def draw_queen(body, detail):
    base(body, 6, 26)
    rect(body, 8, 21.6, 24, 26.4, radius=0.6)
    poly(body, [(8.6, 22), (6.4, 9.6), (11.0, 15.6), (11.2, 7.0),
                (14.0, 15.0), (16, 5.6), (18.0, 15.0), (20.8, 7.0),
                (21.0, 15.6), (25.6, 9.6), (23.4, 22)])
    for x, y in ((6.4, 8.6), (11.2, 6.2), (16, 4.6), (20.8, 6.2), (25.6, 8.6)):
        circle(body, x, y, 1.9)
    line(detail, [(8.4, 22), (23.6, 22)], 0.9)


def draw_king(body, detail):
    base(body, 6, 26)
    rect(body, 8, 21.6, 24, 26.4, radius=0.6)
    circle(body, 11.6, 15.6, 4.8)
    circle(body, 20.4, 15.6, 4.8)
    rect(body, 13, 10.6, 19, 22)
    poly(body, [(7.6, 16), (24.4, 16), (23.0, 22.2), (9.0, 22.2)])
    rect(body, 15, 1.4, 17, 10.8)     # cross
    rect(body, 12.4, 3.6, 19.6, 5.8)
    line(detail, [(8.4, 22), (23.6, 22)], 0.9)
    line(detail, [(16, 12.4), (16, 20.6)], 0.9)


PIECES = [("pawn", draw_pawn), ("knight", draw_knight), ("bishop", draw_bishop),
          ("rook", draw_rook), ("queen", draw_queen), ("king", draw_king)]


def downsample(layer: Image.Image, threshold: float) -> list[list[bool]]:
    pixels = layer.load()
    grid = []
    for y in range(SIZE):
        row = []
        for x in range(SIZE):
            total = 0
            for sy in range(SCALE):
                for sx in range(SCALE):
                    total += pixels[x * SCALE + sx, y * SCALE + sy]
            row.append(total / (SCALE * SCALE * 255) >= threshold)
        grid.append(row)
    return grid


def piece_indexes(drawer) -> list[list[int]]:
    body_layer = Image.new("L", (SIZE * SCALE, SIZE * SCALE), 0)
    detail_layer = Image.new("L", (SIZE * SCALE, SIZE * SCALE), 0)
    drawer(ImageDraw.Draw(body_layer), ImageDraw.Draw(detail_layer))
    body = downsample(body_layer, 0.5)
    detail = downsample(detail_layer, 0.4)
    indexes = [[0] * SIZE for _ in range(SIZE)]
    for y in range(SIZE):
        for x in range(SIZE):
            if body[y][x]:
                indexes[y][x] = 3 if detail[y][x] else 2
                continue
            near = any(body[ny][nx]
                       for ny in range(max(0, y - 1), min(SIZE, y + 2))
                       for nx in range(max(0, x - 1), min(SIZE, x + 2)))
            if near:
                indexes[y][x] = 1
    # The outline must stay inside the 32x32 image.
    for y in range(SIZE):
        for x in range(SIZE):
            if body[y][x] and (x in (0, SIZE - 1) or y in (0, SIZE - 1)):
                raise SystemExit(f"{drawer.__name__}: body touches the image edge")
    return indexes


def palette(levels: dict[str, int]) -> bytes:
    entries = [(0, 0, 0, 0)]
    for key in ("outline", "body", "detail"):
        v = levels[key] * 17
        entries.append((v, v, v, 255))
    data = bytearray()
    for b, g, r, a in entries:
        data += bytes((b, g, r, a))
    return bytes(data) + bytes(64 - len(data))


def pack(indexes: list[list[int]], width: int, height: int) -> bytes:
    data = bytearray()
    for y in range(height):
        for x in range(0, width, 2):
            high = indexes[y][x]
            low = indexes[y][x + 1] if x + 1 < width else 0
            data.append((high << 4) | low)
    return bytes(data)


# 5x7 coordinate font, drawn into a 6x8 image (transparent padding).
GLYPHS = {
    "a": [".....", ".....", ".###.", "....#", ".####", "#...#", ".####"],
    "b": ["#....", "#....", "#.##.", "##..#", "#...#", "#...#", "####."],
    "c": [".....", ".....", ".###.", "#....", "#....", "#...#", ".###."],
    "d": ["....#", "....#", ".##.#", "#..##", "#...#", "#...#", ".####"],
    "e": [".....", ".....", ".###.", "#...#", "#####", "#....", ".###."],
    "f": ["..##.", ".#..#", ".#...", "###..", ".#...", ".#...", ".#..."],
    "g": [".....", ".####", "#...#", "#...#", ".####", "....#", ".###."],
    "h": ["#....", "#....", "#.##.", "##..#", "#...#", "#...#", "#...#"],
    "1": ["..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."],
    "2": [".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"],
    "3": ["#####", "...#.", "..#..", "...#.", "....#", "#...#", ".###."],
    "4": ["...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."],
    "5": ["#####", "#....", "####.", "....#", "....#", "#...#", ".###."],
    "6": ["..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###."],
    "7": ["#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."],
    "8": [".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."],
}
GLYPH_W, GLYPH_H = 6, 8


def glyph_indexes(rows: list[str]) -> list[list[int]]:
    grid = [[0] * GLYPH_W for _ in range(GLYPH_H)]
    for y, row in enumerate(rows):
        for x, char in enumerate(row):
            grid[y][x] = 1 if char == "#" else 0
    return grid


def glyph_palette() -> bytes:
    v = GLYPH_LEVEL * 17
    return bytes((0, 0, 0, 0, v, v, v, 255)) + bytes(56)


def c_array(name: str, blobs: list[bytes], comment: list[str]) -> str:
    stride = len(blobs[0])
    assert stride % 4 == 0 and all(len(b) == stride for b in blobs)
    text = f"_Alignas(4) static const uint8_t {name}[{len(blobs)}][{stride}] = {{\n"
    for blob, note in zip(blobs, comment):
        text += f"    {{ /* {note} */\n"
        for offset in range(0, len(blob), 16):
            chunk = ", ".join(f"0x{v:02X}" for v in blob[offset:offset + 16])
            text += f"        {chunk},\n"
        text += "    },\n"
    return text + "};\n"


def build():
    maps = [piece_indexes(drawer) for _, drawer in PIECES]
    sprites, notes = [], []
    for color, levels in (("white", WHITE_PIECE), ("black", BLACK_PIECE)):
        for (name, _), indexes in zip(PIECES, maps):
            sprites.append(palette(levels) + pack(indexes, SIZE, SIZE))
            notes.append(f"{color} {name}")
    glyph_order = "abcdefgh12345678"
    glyphs = [glyph_palette() + pack(glyph_indexes(GLYPHS[c]), GLYPH_W, GLYPH_H)
              for c in glyph_order]
    return maps, sprites, notes, glyphs, list(glyph_order)


def write_header(sprites, notes, glyphs, glyph_names):
    text = (
        "/* Generated by tools/make_assets.py; do not edit by hand. */\n"
        "#ifndef CHESS_ASSETS_H\n#define CHESS_ASSETS_H\n\n#include <stdint.h>\n\n"
        "#define CHESS_SPRITE_SIZE 32U\n"
        f"#define CHESS_SPRITE_BYTES {len(sprites[0])}U\n"
        "/* Index = color * 6 + (piece type - 1): 0..5 white P N B R Q K,\n"
        " * 6..11 black. 64-byte BGRA palette + 4-bit pixels (LVGL 1.1). */\n"
        + c_array("chess_sprite_pixels", sprites, notes) +
        f"\n#define CHESS_GLYPH_WIDTH {GLYPH_W}U\n#define CHESS_GLYPH_HEIGHT {GLYPH_H}U\n"
        f"#define CHESS_GLYPH_BYTES {len(glyphs[0])}U\n"
        "/* Index 0..7 = files a..h, 8..15 = ranks 1..8. */\n"
        + c_array("chess_glyph_pixels", glyphs, [f"'{n}'" for n in glyph_names]) +
        "\n#endif\n")
    OUTPUT.write_text(text, encoding="utf-8")


def preview(maps, path: pathlib.Path):
    """Pieces on lit (level 3) and dark (level 0) squares, 6x enlarged."""
    zoom, cell = 6, 40
    image = Image.new("RGB", (cell * 6 * zoom, cell * 4 * zoom))
    for row in range(4):
        levels = WHITE_PIECE if row < 2 else BLACK_PIECE
        for col, indexes in enumerate(maps):
            square = 3 if (row + col) % 2 == 0 else 0
            shades = [None, levels["outline"], levels["body"], levels["detail"]]
            for y in range(cell):
                for x in range(cell):
                    level = square
                    px, py = x - 4, y - 4
                    if 0 <= px < SIZE and 0 <= py < SIZE and indexes[py][px]:
                        level = shades[indexes[py][px]]
                    colour = (0, level * 17, 0)
                    x0, y0 = (col * cell + x) * zoom, (row * cell + y) * zoom
                    image.paste(colour, (x0, y0, x0 + zoom, y0 + zoom))
    image.save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--preview", type=pathlib.Path,
                        help="also write an enlarged PNG preview")
    args = parser.parse_args()
    maps, sprites, notes, glyphs, names = build()
    write_header(sprites, notes, glyphs, names)
    print(f"wrote {OUTPUT} ({len(sprites)} sprites x {len(sprites[0])} B, "
          f"{len(glyphs)} glyphs x {len(glyphs[0])} B)")
    if args.preview:
        preview(maps, args.preview)
        print(f"wrote {args.preview}")


if __name__ == "__main__":
    main()
