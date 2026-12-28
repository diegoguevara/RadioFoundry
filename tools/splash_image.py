#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Copyright (c) 2026 Diego Guevara
"""Turn a PNG into the boot screen image header (core/ui/splash_image.h draws it).

    splash_image.py [IN.png] [-o OUT.h] [--max 160x128] [--colors 12] [--dither] [--preview PREVIEW.png]

Defaults: config/splash/boot.png in, config/splash/splash_image_data.h out. The image is scaled down (never up) to fit
--max, keeping its aspect ratio, and reduced to --colors colors. Pixels with alpha under 128 are transparent: the boot
screen's background shows through. The header is committed, so a build needs no Pillow; run this again after changing
the PNG. Delete the header to go back to the stock boot screen.

A 4 bpp panel shows 16 colors at a time, and the boot screen's background, text and footer take three of them, so
--colors is at most 13. --dither (Floyd-Steinberg) suits photos; flat artwork looks cleaner without it. --preview
writes the result as the radio will show it (RGB565 colors), to check before building.
"""
import argparse
import os
import sys

try:
    from PIL import Image
except ImportError:
    sys.exit("splash_image: needs Pillow (python3 -m pip install Pillow)")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TRANSPARENT = 15		# a clear pixel in convert's rows
MAX_COLORS = 13


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def rgb565_to_rgb(c):
    r, g, b = (c >> 11) & 0x1F, (c >> 5) & 0x3F, c & 0x1F
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def size_arg(s):
    try:
        w, h = (int(v) for v in s.lower().split("x"))
    except ValueError:
        raise argparse.ArgumentTypeError("expected WxH, such as 160x128")
    if not (1 <= w <= 480 and 1 <= h <= 480):
        raise argparse.ArgumentTypeError("WxH out of range")
    return w, h


def color_arg(s):
    """#RRGGBB or RRGGBB, comma separated, as a list of (r, g, b)."""
    out = []
    for c in s.split(","):
        c = c.strip().lstrip("#")
        if len(c) != 6:
            raise argparse.ArgumentTypeError("expected #RRGGBB colors, comma separated")
        try:
            out.append(tuple(int(c[i:i + 2], 16) for i in (0, 2, 4)))
        except ValueError:
            raise argparse.ArgumentTypeError("expected #RRGGBB colors, comma separated")
    return out


def convert(src, max_wh, colors, dither, keep=()):
    """The image as (width, height, palette of RGB565, rows of palette indices, TRANSPARENT where clear). keep: colors
    the palette always has (small accents the reduction would drop, such as a flag); the rest go to the image's own."""
    im = Image.open(src).convert("RGBA")
    scale = min(max_wh[0] / im.width, max_wh[1] / im.height, 1.0)
    if scale < 1.0:
        im = im.resize((max(1, round(im.width * scale)), max(1, round(im.height * scale))), Image.LANCZOS)
    w, h = im.size
    alpha = im.getchannel("A").load()
    # Clear pixels take a neighbor-free gray so they don't spend a palette entry on their (unseen) color
    rgb = Image.new("RGB", im.size, (128, 128, 128))
    rgb.paste(im.convert("RGB"), mask=im.getchannel("A").point(lambda a: 255 if a >= 128 else 0))
    dith = Image.Dither.FLOYDSTEINBERG if dither else Image.Dither.NONE
    if keep:
        # The image's own colors, then the kept ones; every pixel takes the nearest of them all
        base = rgb.quantize(colors=colors - len(keep), method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
        flat = base.getpalette()[:3 * (colors - len(keep))] + [v for c in keep for v in c]
        pimg = Image.new("P", (1, 1))
        pimg.putpalette(flat + flat[:3] * (256 - colors))
        q = rgb.quantize(palette=pimg, dither=dith)
    else:
        q = rgb.quantize(colors=colors, method=Image.Quantize.MEDIANCUT, dither=dith)
    pal = q.getpalette()[:3 * colors]
    px = q.load()
    # Palette entries that end up the same in RGB565 merge; unused ones drop out
    used, index, palette = {}, {}, []
    for y in range(h):
        for x in range(w):
            if alpha[x, y] >= 128:
                used[px[x, y]] = True
    for i in sorted(used):
        c = rgb565(*pal[3 * i:3 * i + 3])
        if c not in palette:
            palette.append(c)
        index[i] = palette.index(c)
    rows = [[index[px[x, y]] if alpha[x, y] >= 128 else TRANSPARENT for x in range(w)] for y in range(h)]
    return w, h, palette, rows


def pack(rows, colors):
    """The pixels, row after row, as 4-bit codes, the first in a byte's high half: 0 to colors - 1 is a pixel of that
    color, colors a clear one. The codes above repeat the last pixel: the first of them once, the next twice, and so
    on up to code 14 (short codes in all). After code 15 a nibble n under 15 repeats it short + 1 + n times, and 15
    then a byte b short + 16 + b times."""
    short = 14 - colors
    px = [colors if i == TRANSPARENT else i for row in rows for i in row]
    out, at = [], 0
    while at < len(px):
        end = at + 1
        while end < len(px) and px[end] == px[at]:
            end += 1
        out.append(px[at])
        left, at = end - at - 1, end
        while left > 0:
            n = min(left, short + 16 + 255)
            if n <= short:
                out.append(colors + n)
            elif n <= short + 15:
                out += [15, n - short - 1]
            else:
                b = n - short - 16
                out += [15, 15, b >> 4, b & 15]
            left -= n
    out += [0] * (len(out) & 1)
    return [out[i] << 4 | out[i + 1] for i in range(0, len(out), 2)]


def header(src, w, h, palette, rows):
    data = pack(rows, len(palette))
    out = ["// SPDX-License-Identifier: MIT",
           "// Generated by tools/splash_image.py from %s: run it again after changing the PNG, don't edit this file" %
           os.path.relpath(src, ROOT),
           "// The boot screen image: %dx%d, %d colors, runs packed (pack in tools/splash_image.py)" % (w, h, len(palette)),
           "#define SPLASH_IMAGE_W\t\t%du" % w,
           "#define SPLASH_IMAGE_H\t\t%du" % h,
           "#define SPLASH_IMAGE_COLORS\t%du" % len(palette),
           "static const uint16_t splash_image_palette[%d] = {" % max(1, len(palette)),
           "\t" + ", ".join("0x%04X" % c for c in palette or [0]),
           "};",
           "static const uint8_t splash_image_pixels[%d] = {" % len(data)]
    for i in range(0, len(data), 16):
        out.append("\t" + ", ".join("0x%02X" % b for b in data[i:i + 16]) + ",")
    out.append("};")
    return "\n".join(out) + "\n"


def preview(path, w, h, palette, rows):
    im = Image.new("RGB", (w, h), (0, 0, 0))
    px = im.load()
    for y, row in enumerate(rows):
        for x, i in enumerate(row):
            if i != TRANSPARENT:
                px[x, y] = rgb565_to_rgb(palette[i])
    im.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("src", nargs="?", default=os.path.join(ROOT, "config", "splash", "boot.png"))
    ap.add_argument("-o", "--out", default=os.path.join(ROOT, "config", "splash", "splash_image_data.h"))
    ap.add_argument("--max", type=size_arg, default=(160, 128), help="largest size, WxH (default 160x128)")
    ap.add_argument("--colors", type=int, default=12, help="colors, 2 to %d (default 12)" % MAX_COLORS)
    ap.add_argument("--dither", action="store_true", help="Floyd-Steinberg dithering, for photos")
    ap.add_argument("--keep", type=color_arg, default=[],
                    help="colors always in the palette, #RRGGBB comma separated (small accents)")
    ap.add_argument("--preview", help="also write the result as a PNG")
    a = ap.parse_args()
    if not 2 <= a.colors <= MAX_COLORS:
        sys.exit("splash_image: --colors is 2 to %d" % MAX_COLORS)
    if len(a.keep) >= a.colors:
        sys.exit("splash_image: --keep takes fewer colors than --colors")
    w, h, palette, rows = convert(a.src, a.max, a.colors, a.dither, a.keep)
    with open(a.out, "w", encoding="utf-8") as f:
        f.write(header(a.src, w, h, palette, rows))
    if a.preview:
        preview(a.preview, w, h, palette, rows)
    print("splash_image: %dx%d, %d colors, %d bytes -> %s" % (w, h, len(palette), len(pack(rows, len(palette))),
                                                               os.path.relpath(a.out)))


# Tests: python3 -m pytest tools/splash_image.py


def _sample(path, w=60, h=40):
    """Four flat color blocks, a clear top-left corner."""
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    cols = [(230, 40, 40, 255), (40, 200, 60, 255), (40, 80, 230, 255), (250, 220, 30, 255)]
    for y in range(h):
        for x in range(w):
            if x >= 10 or y >= 10:
                im.putpixel((x, y), cols[(x * 2 // w) + 2 * (y * 2 // h)])
    im.save(path)


def test_convert(tmp_path):
    src = str(tmp_path / "s.png")
    _sample(src, 320, 80)
    w, h, palette, rows = convert(src, (160, 128), 6, False)
    assert (w, h) == (160, 40)		# scaled to fit the width, aspect kept
    assert 2 <= len(palette) <= 6
    assert rows[0][0] == TRANSPARENT and rows[h - 1][w - 1] != TRANSPARENT
    text = header(src, w, h, palette, rows)
    assert "#define SPLASH_IMAGE_W\t\t160u" in text and "splash_image_pixels[%d]" % len(pack(rows, len(palette))) in text


def _unpack(data, colors, count):
    codes = [n for b in data for n in (b >> 4, b & 15)]
    short, out, at = 14 - colors, [], 0
    while len(out) < count:
        c = codes[at]
        at += 1
        if c <= colors:
            out.append(TRANSPARENT if c == colors else c)
            continue
        n = c - colors
        if c == 15:
            n = short + 1 + codes[at]
            at += 1
            if n == short + 16:
                n += codes[at] << 4 | codes[at + 1]
                at += 2
        out += [out[-1]] * n
    assert len(codes) - at <= 1 and len(out) == count
    return out


def test_pack():
    """Every run length around the codes' limits comes back, with few colors and with the most."""
    for colors in (1, 2, 10, MAX_COLORS):
        short = 14 - colors
        lengths = {1, 2, short + 1, short + 2, short + 15, short + 16, short + 17, short + 271, short + 272, short + 273, 900}
        for n in lengths:
            row = [0] * n + [TRANSPARENT] * n + [colors - 1]
            assert _unpack(pack([row], colors), colors, len(row)) == row


def test_small_not_scaled_up(tmp_path):
    src = str(tmp_path / "s.png")
    _sample(src, 31, 9)
    w, h, _, rows = convert(src, (160, 128), 4, False)
    assert (w, h) == (31, 9) and all(len(r) == 31 for r in rows)
    assert len(header(src, w, h, [0x1234], rows).split("splash_image_pixels[")[1].split("]")[0]) > 0


def test_keep_colors(tmp_path):
    """A small accent the reduction would drop stays when kept."""
    src = str(tmp_path / "k.png")
    im = Image.new("RGB", (100, 100), (0, 0, 0))
    for y in range(100):
        for x in range(100):
            im.putpixel((x, y), (x * 2, x * 2, x * 2))		# a gray ramp
    for y in range(3):
        for x in range(3):
            im.putpixel((x, y), (240, 120, 10))		# a 3x3 orange dot
    im.save(src)
    orange = rgb565(240, 120, 10)
    assert orange not in convert(src, (160, 128), 4, False)[2]
    _, _, palette, rows = convert(src, (160, 128), 4, False, [(240, 120, 10)])
    assert orange in palette and palette[rows[1][1]] == orange


def test_boot_screen_renders(tmp_path):
    """The host simulator, built with a sample data header, draws the image on the boot screen."""
    import shutil
    import subprocess
    if shutil.which("cc") is None or shutil.which("make") is None:
        import pytest
        pytest.skip("needs cc and make")
    src, hdr = str(tmp_path / "s.png"), str(tmp_path / "d.h")
    _sample(src)
    w, h, palette, rows = convert(src, (160, 128), 4, False)
    with open(hdr, "w") as f:
        f.write(header(src, w, h, palette, rows))
    host = os.path.join(ROOT, "tests", "host")
    flag = "UI_LANG_FLAG='-DSPLASH_IMAGE_DATA=\"%s\"'" % hdr
    cmd = subprocess.run(["make", "-s", "-n", "-B", "uiSim", flag], cwd=host, capture_output=True, text=True,
                         check=True).stdout.strip().splitlines()[-1]
    sim = str(tmp_path / "uiSim")
    assert " -o uiSim " in cmd
    subprocess.run(cmd.replace(" -o uiSim ", " -o %s " % sim), shell=True, cwd=host, check=True)
    out = str(tmp_path / "boot.png")
    subprocess.run([sim, "--geom", "160x128", "--script", "splash", "--out", out], cwd=host, check=True)
    shot = Image.open(out).convert("RGB")
    sx, sy = shot.width // 160, shot.height // 128
    found = {shot.getpixel((x * sx, y * sy)) for x in range(160) for y in range(128)}
    # The simulator widens RGB565 to 8 bits its own way: a color matches within a few steps
    for c in palette:
        want = rgb565_to_rgb(c)
        assert any(max(abs(a - b) for a, b in zip(want, got)) <= 8 for got in found), \
            "image color %s missing from the boot screen" % (want,)


if __name__ == "__main__":
    main()
