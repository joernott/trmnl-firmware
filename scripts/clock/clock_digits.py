#!/usr/bin/env python3
"""Digit graphics for the clock firmware (CLOCK_MODE).

The clock draws the time from pre-rendered graphics: one image per character
("0"-"9" and ":") for each layout size, in two themes the device switches
between: dark and light. The images live as 1-bit PNG files in
assets/clock/<theme>/<size>/ so they can be replaced with any artwork, and are
embedded into the firmware as src/clock/clock_digits_data.h.

  render   draws the PNGs from a TrueType font, plain or as flip clock cards
  embed    turns the PNGs into the C header
  preview  shows a set of PNGs as the panel would, full screen and in the quadrant

    python scripts/clock/clock_digits.py render --font InterDisplay-Bold.ttf --style flip-3d        # dark
    python scripts/clock/clock_digits.py render --font InterDisplay-Bold.ttf --style flip-3d-light  # light
    python scripts/clock/clock_digits.py render --font DejaVuSansCondensed-Bold.ttf --out /tmp/plain
    python scripts/clock/clock_digits.py preview --dir /tmp/plain
    python scripts/clock/clock_digits.py embed

Rules for hand-made PNGs: all ten digits of a size must have the same width
and height; the colon must have the same height. Dark pixels (luminance < 128)
are drawn black, everything else stays white.
"""

import argparse
import io
import os
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ASSETS = os.path.join(ROOT, "assets", "clock")
HEADER = os.path.join(ROOT, "src", "clock", "clock_digits_data.h")

CHARS = "0123456789:"
NAMES = [c for c in "0123456789"] + ["colon"]

# Largest "HH:MM" block per layout, in pixels (TRMNL X: 1872 x 1404, quadrant 936 x 702)
SIZES = {
    "full": (1760, 1240),
    "quad": (880, 620),
}
GAP_RATIO = 0.04  # space between characters, relative to the digit width
STYLES = ("plain", "flip-dark", "flip-light", "flip-3d", "flip-3d-light")
# The digit sets the firmware switches between (left tap on the full screen clock)
THEMES = ("dark", "light")

# 4x4 ordered dither: the panel's 1-bit updates have no gray, so grays become fine dot patterns
BAYER4 = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def dither(img):
    """A grayscale image as pure black and white, grays as an ordered dot pattern."""
    import numpy as np
    a = np.asarray(img, dtype=np.float32)
    h, w = a.shape
    m = (np.array(BAYER4, dtype=np.float32) + 0.5) * 16
    t = np.tile(m, (h // 4 + 1, w // 4 + 1))[:h, :w]
    return Image.fromarray(np.where(a >= t, 255, 0).astype(np.uint8), "L")


def glyph_box(font, ch):
    left, top, right, bottom = font.getbbox(ch)
    return left, top, right, bottom


class Geometry:
    """Cell sizes of a font in a style: every digit cell is digit_w x h, the colon cell colon_w x h."""

    def __init__(self, font, style):
        self.font, self.style = font, style
        boxes = {ch: glyph_box(font, ch) for ch in CHARS}
        self.glyph_w = max(boxes[d][2] - boxes[d][0] for d in "0123456789")
        colon_glyph_w = boxes[":"][2] - boxes[":"][0]
        if style == "plain":
            self.top = min(b[1] for b in boxes.values())
            glyph_h = max(b[3] for b in boxes.values()) - self.top
            gap = int(self.glyph_w * GAP_RATIO)
            self.digit_w, self.colon_w, self.h = self.glyph_w + gap, colon_glyph_w + 2 * gap, glyph_h
            self.card_w = self.card_h = 0
        elif style.startswith("flip-3d"):
            # tall black cards in a gray ring with a shadow, a two-tone seam bar, no colon
            self.top = min(boxes[d][1] for d in "0123456789")
            self.glyph_h = max(boxes[d][3] for d in "0123456789") - self.top
            self.card_h = int(self.glyph_h * 1.9)
            self.card_w = max(int(self.card_h * 0.6), int(self.glyph_w * 1.35))
            self.ring = max(3, int(self.card_w * 0.04))
            self.shadow = max(2, int(self.ring * 0.8))
            gap = max(2, int(self.card_w * 0.06))
            foot_w = self.card_w + 2 * self.ring + self.shadow
            self.h = self.card_h + 2 * self.ring + self.shadow
            self.digit_w, self.colon_w = foot_w + gap, gap
        else:
            # a card per digit, like the flaps of a flip clock: the digit centred on it, a seam across
            self.top = min(boxes[d][1] for d in "0123456789")
            glyph_h = max(boxes[d][3] for d in "0123456789") - self.top
            self.card_w = int(self.glyph_w * 1.36)
            self.card_h = int(glyph_h * 1.24)
            gap = max(2, int(self.card_w * 0.06))
            self.digit_w, self.colon_w, self.h = self.card_w + gap, colon_glyph_w + 4 * gap, self.card_h
            self.glyph_h = glyph_h

    def fits(self, max_w, max_h):
        return 4 * self.digit_w + self.colon_w <= max_w and self.h <= max_h

    def draw(self, ch):
        """The character's cell as a grayscale image, black on white."""
        w = self.colon_w if ch == ":" else self.digit_w
        img = Image.new("L", (w, self.h), 255)
        d = ImageDraw.Draw(img)
        left, _, right, _ = glyph_box(self.font, ch)
        x = (w - (right - left)) // 2 - left  # centred in its cell
        if self.style.startswith("flip-3d"):
            return self.draw_3d(ch, w)
        if self.style == "plain" or ch == ":":
            y = -self.top if self.style == "plain" else (self.h - self.glyph_h) // 2 - self.top
            d.text((x, y), ch, font=self.font, fill=0)
            return img
        cx = (w - self.card_w) // 2
        box = (cx, 0, cx + self.card_w - 1, self.card_h - 1)
        radius = int(self.card_w * 0.08)
        dark = self.style == "flip-dark"
        if dark:
            d.rounded_rectangle(box, radius, fill=0)
        else:
            d.rounded_rectangle(box, radius, fill=255, outline=0, width=max(3, int(self.card_w * 0.03)))
        y = (self.card_h - self.glyph_h) // 2 - self.top
        d.text((x, y), ch, font=self.font, fill=255 if dark else 0)
        seam = max(2, int(self.card_h * (0.018 if dark else 0.012)))
        mid = self.card_h // 2 - seam // 2
        d.rectangle((cx, mid, cx + self.card_w - 1, mid + seam - 1), fill=255 if dark else 0)
        return img

    def draw_3d(self, ch, w):
        img = Image.new("L", (w, self.h), 255)
        if ch == ":":
            return img  # the cards stand side by side without a colon
        d = ImageDraw.Draw(img)
        r, sh = self.ring, self.shadow
        ox = (w - (self.card_w + 2 * r + sh)) // 2
        ring = (ox, 0, ox + self.card_w + 2 * r - 1, self.card_h + 2 * r - 1)
        radius = int(self.card_w * 0.1)
        # the shadow, the ring above it, the card in the ring
        d.rounded_rectangle((ring[0] + sh, ring[1] + sh, ring[2] + sh, ring[3] + sh), radius + r, fill=90)
        d.rounded_rectangle(ring, radius + r, fill=175)
        card = (ox + r, r, ox + r + self.card_w - 1, r + self.card_h - 1)
        is_light = self.style == "flip-3d-light"
        d.rounded_rectangle(card, radius, fill=255 if is_light else 0)
        # the seam across the card but not its ring: a thin line over a gray bar
        light = max(2, int(self.card_h * 0.008))
        bar = max(3, int(self.card_h * 0.016))
        mid = r + self.card_h // 2 - (light + bar) // 2
        line_gray, bar_gray = (60, 170) if is_light else (235, 120)
        d.rectangle((card[0], mid, card[2], mid + light - 1), fill=line_gray)
        d.rectangle((card[0], mid + light, card[2], mid + light + bar - 1), fill=bar_gray)
        img = dither(img)
        # the digit on top, crisp (white on the dark card, black on the light one), the seam through it
        mask = Image.new("L", (w, self.h), 0)
        left, _, right, _ = glyph_box(self.font, ch)
        tx = card[0] + (self.card_w - (right - left)) // 2 - left
        ty = card[1] + (self.card_h - self.glyph_h) // 2 - self.top
        ImageDraw.Draw(mask).text((tx, ty), ch, font=self.font, fill=255)
        mask = mask.point(lambda v: 255 if v >= 128 else 0)
        ImageDraw.Draw(mask).rectangle((card[0], mid, card[2], mid + light + bar - 1), fill=0)
        img.paste(0 if is_light else 255, (0, 0), mask)
        return img


def fit_font(path, style, max_w, max_h):
    lo, hi = 8, 2000
    best = None
    while lo <= hi:
        mid = (lo + hi) // 2
        if Geometry(ImageFont.truetype(path, mid), style).fits(max_w, max_h):
            best = mid
            lo = mid + 1
        else:
            hi = mid - 1
    if best is None:
        sys.exit("font does not fit at any size")
    return Geometry(ImageFont.truetype(path, best), style)


def default_dir(style):
    """Where a style goes by default: its theme's folder."""
    return os.path.join(ASSETS, "light" if style.endswith("-light") else "dark")


def render(args):
    for size, (max_w, max_h) in SIZES.items():
        geo = fit_font(args.font, args.style, max_w, max_h)
        out_dir = os.path.join(args.out or default_dir(args.style), size)
        os.makedirs(out_dir, exist_ok=True)
        for ch, name in zip(CHARS, NAMES):
            geo.draw(ch).point(lambda v: 0 if v < 128 else 255).convert("1").save(
                os.path.join(out_dir, name + ".png"), optimize=True)
        print(f"{size}: {args.style}, font size {geo.font.size}, digit {geo.digit_w}x{geo.h}, "
              f"colon {geo.colon_w}x{geo.h} -> {out_dir}")


def preview(args):
    """Shows a set of digits as the panel would: full screen, and over an image in the quadrant."""
    screen_w, screen_h = 1872, 1404
    time = args.time
    shots = []
    for size in SIZES:
        glyphs = [Image.open(os.path.join(args.dir, size, ("colon" if c == ":" else c) + ".png")).convert("L")
                  for c in time]
        if size == "full":
            area = (0, 0, screen_w, screen_h)
            img = Image.new("L", (screen_w, screen_h), 255)
        else:
            area = (0, 0, screen_w // 2, screen_h // 2)
            img = Image.new("L", (screen_w, screen_h), 255)
            d = ImageDraw.Draw(img)  # a stand-in for the server's image around the clock
            for i in range(0, screen_w + screen_h, 48):
                d.line((i, 0, i - screen_h, screen_h), fill=170, width=14)
            d.rectangle(area, fill=255)
        total_w = sum(g.width for g in glyphs)
        x = area[0] + (area[2] - area[0] - total_w) // 2
        y = area[1] + (area[3] - area[1] - glyphs[0].height) // 2
        for g in glyphs:
            img.paste(g, (x, y))
            x += g.width
        out = os.path.join(args.preview_out, f"preview_{size}.png")
        img.save(out)
        shots.append(out)
    print("\n".join(shots))


def load_png(path):
    """The PNG as a minimal 1-bit file, which the device decodes fastest."""
    img = Image.open(path).convert("L").point(lambda v: 0 if v < 128 else 255).convert("1")
    buf = io.BytesIO()
    img.save(buf, format="PNG", optimize=True)
    return img.size, buf.getvalue()


def c_array(name, data):
    lines = []
    for i in range(0, len(data), 20):
        lines.append("  " + ", ".join(f"0x{b:02x}" for b in data[i:i + 20]) + ",")
    return f"static const uint8_t {name}[] = {{\n" + "\n".join(lines) + "\n};\n"


def embed(args):
    out = [
        "// Generated by scripts/clock/clock_digits.py embed from assets/clock/*/*/*.png - do not edit.",
        "#pragma once",
        "",
        "#include <stdint.h>",
        "",
        '#include "clock_render.h"',
        "",
    ]
    sets = []
    for theme, size in [(t, s) for t in THEMES for s in SIZES]:
        digit_size = None
        colon_size = None
        names = []
        for name in NAMES:
            path = os.path.join(ASSETS, theme, size, name + ".png")
            (w, h), data = load_png(path)
            if name == "colon":
                colon_size = (w, h)
            elif digit_size is None:
                digit_size = (w, h)
            elif digit_size != (w, h):
                sys.exit(f"{path}: {w}x{h}, but the other digits are {digit_size[0]}x{digit_size[1]}")
            ident = f"clock_png_{theme}_{size}_{name}"
            out.append(c_array(ident, data))
            names.append(ident)
        if colon_size[1] != digit_size[1]:
            sys.exit(f"{theme}/{size}: the colon is {colon_size[1]} px high, the digits {digit_size[1]} px")
        sets.append((f"{theme}_{size}", digit_size, colon_size[0], names))

    for set_name, (dw, h), cw, names in sets:
        out.append(f"static const ClockDigitSet clock_digits_{set_name} = {{")
        out.append(f"  {dw}, {cw}, {h},")
        out.append("  {" + ", ".join(names) + "},")
        out.append("  {" + ", ".join(f"sizeof({n})" for n in names) + "},")
        out.append("};")
        out.append("")
    # [ClockTheme][ClockLayoutMode]: dark, light x full, quad
    out.append("static const ClockDigitSet *const clock_digit_sets[2][2] = {")
    for theme in THEMES:
        out.append("  {" + ", ".join(f"&clock_digits_{theme}_{size}" for size in SIZES) + "},")
    out.append("};")
    out.append("")
    with open(HEADER, "w", newline="\n") as f:
        f.write("\n".join(out))
    print(f"wrote {HEADER}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("render", help="draw the PNGs from a TrueType font")
    r.add_argument("--font", required=True, help="path to a .ttf/.otf file")
    r.add_argument("--style", choices=STYLES, default="flip-3d",
                   help="plain digits, or each on a flip clock card: flip-3d (the default, white on black, "
                        "in a gray 3D border), flip-3d-light (black on white), flip-dark or flip-light (flat)")
    r.add_argument("--out", help="where to write <size>/*.png (default: assets/clock/light for the -light "
                                 "styles, else assets/clock/dark)")
    sub.add_parser("embed", help="write src/clock/clock_digits_data.h from the PNGs")
    p = sub.add_parser("preview", help="compose a digit set into full screen and quadrant screen images")
    p.add_argument("--dir", default=os.path.join(ASSETS, "dark"), help="the digit set (default: assets/clock/dark)")
    p.add_argument("--out", dest="preview_out", default=".", help="where to write the previews (default: here)")
    p.add_argument("--time", default="12:34", help="the time to show, HH:MM")
    args = parser.parse_args()
    {"render": render, "embed": embed, "preview": preview}[args.cmd](args)


if __name__ == "__main__":
    main()
