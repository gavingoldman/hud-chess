#!/usr/bin/env python3
"""Render sim_host.c scene dumps to PNG previews of the 600x350 glasses screen.

Approximates LVGL drawing (boxes, rounded corners, borders, labels, indexed
images) and shows the GRAY_4 result in green like Studio. Fonts are a
stand-in (DejaVu Sans), so text width and placement are only approximate.

    python3 render_scene.py scene.json [more.json ...] [--scale 2]
"""
from __future__ import annotations

import argparse
import json
import pathlib

from PIL import Image, ImageDraw, ImageFont

FONT_PATHS = [
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "DejaVuSans.ttf",
    "C:/Windows/Fonts/segoeui.ttf",
]
LINE_HEIGHT = 34


def load_font(size: int):
    for path in FONT_PATHS:
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            continue
    return ImageFont.load_default()


FONT = load_font(17)


def intersect(a, b):
    x0, y0 = max(a[0], b[0]), max(a[1], b[1])
    x1, y1 = min(a[2], b[2]), min(a[3], b[3])
    return (x0, y0, x1, y1) if x0 < x1 and y0 < y1 else None


def blend(canvas: Image.Image, shape: Image.Image, origin, value: int,
          clip) -> None:
    """Composite a grayscale `value` through `shape` (L mask) at origin."""
    ox, oy = origin
    box = intersect((ox, oy, ox + shape.width, oy + shape.height), clip)
    if box is None:
        return
    mask = shape.crop((box[0] - ox, box[1] - oy, box[2] - ox, box[3] - oy))
    solid = Image.new("L", mask.size, value)
    canvas.paste(solid, box[:2], mask)


def draw_box(canvas, obj, clip):
    x, y, w, h = obj["x"], obj["y"], obj["w"], obj["h"]
    if w <= 0 or h <= 0:
        return
    radius = max(0, min(obj["radius"], min(w, h) // 2))
    if obj["bg_opa"] > 0:
        shape = Image.new("L", (w, h), 0)
        ImageDraw.Draw(shape).rounded_rectangle(
            (0, 0, w - 1, h - 1), radius=radius, fill=min(255, obj["bg_opa"]))
        blend(canvas, shape, (x, y), obj["bg"], clip)
    if obj["border"] > 0:
        shape = Image.new("L", (w, h), 0)
        ImageDraw.Draw(shape).rounded_rectangle(
            (0, 0, w - 1, h - 1), radius=radius, outline=255,
            width=obj["border"])
        blend(canvas, shape, (x, y), obj["border_color"], clip)


def draw_label(canvas, obj, clip):
    text = obj["text"]
    if not text:
        return
    x, y, w, h = obj["x"], obj["y"], obj["w"], obj["h"]
    measure = ImageDraw.Draw(Image.new("L", (1, 1)))
    if measure.textlength(text, font=FONT) > w:      # LVGL "DOT" long mode
        while text and measure.textlength(text + "...", font=FONT) > w:
            text = text[:-1]
        text += "..."
    shape = Image.new("L", (max(1, w), max(1, h)), 0)
    top = (min(h, LINE_HEIGHT) - 17) // 2
    ImageDraw.Draw(shape).text((0, top), text, fill=255, font=FONT)
    blend(canvas, shape, (x, y), obj["text_color"], clip)


def draw_image(canvas, obj, clip):
    data = bytes.fromhex(obj["image"])
    w, h = obj["image_w"], obj["image_h"]
    palette = [tuple(data[i * 4:i * 4 + 4]) for i in range(16)]  # B G R A
    row = (w + 1) // 2
    for py in range(h):
        for px in range(w):
            byte = data[64 + py * row + px // 2]
            index = byte >> 4 if px % 2 == 0 else byte & 15
            b, g, r, a = palette[index]
            if a == 0:
                continue
            X, Y = obj["x"] + px, obj["y"] + py
            if not (clip[0] <= X < clip[2] and clip[1] <= Y < clip[3]):
                continue
            gray = round(0.299 * r + 0.587 * g + 0.114 * b)
            old = canvas.getpixel((X, Y))
            canvas.putpixel((X, Y), round(old + (gray - old) * a / 255))


def render(scene: dict) -> Image.Image:
    width, height = scene["width"], scene["height"]
    objects = scene["objects"]
    children: dict[int, list[dict]] = {}
    for obj in objects:
        children.setdefault(obj["parent"], []).append(obj)
    canvas = Image.new("L", (width, height), 0)

    def visit(obj, clip):
        if obj["hidden"]:
            return
        area = (obj["x"], obj["y"], obj["x"] + obj["w"], obj["y"] + obj["h"])
        if obj["id"] != 0:
            if obj["kind"] == 0:
                draw_box(canvas, obj, clip)
            elif obj["kind"] == 1:
                draw_label(canvas, obj, clip)
            else:
                draw_image(canvas, obj, clip)
        inner = intersect(clip, area)
        if inner is None:
            return
        for child in children.get(obj["id"], []):
            visit(child, inner)

    visit(objects[0], (0, 0, width, height))
    # Quantize to the 16 GRAY_4 levels, then show them green like Studio.
    levels = canvas.point(lambda v: (v >> 4) * 17)
    black = Image.new("L", (width, height), 0)
    return Image.merge("RGB", (black, levels, black))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("scenes", nargs="+", type=pathlib.Path)
    parser.add_argument("--scale", type=int, default=2)
    args = parser.parse_args()
    for path in args.scenes:
        image = render(json.loads(path.read_text()))
        if args.scale > 1:
            image = image.resize((image.width * args.scale,
                                  image.height * args.scale), Image.NEAREST)
        out = path.with_suffix(".png")
        image.save(out)
        print(f"wrote {out}")


if __name__ == "__main__":
    main()
