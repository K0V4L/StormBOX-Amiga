#!/usr/bin/env python3
"""Makes the hummingbird of assets/AmigaBOX.jpeg small enough for the Amiga: src/gen/logo.h for the
window and the Workbench icons in assets/icons. The generated files are committed. Needs Pillow."""
import pathlib
import re
import struct

from PIL import Image, ImageDraw, ImageEnhance

ROOT = pathlib.Path(__file__).resolve().parent.parent
BIRD = (570, 480, 1470, 1155)  # in the 2048 x 2048 original
COLORS = 31
W, H = 72, 54


# Outlines in the original: everything outside OUTLINE is dropped, inside it the dark gaps between
# the feathers are, and BODY is kept whole.
OUTLINE = [(578, 572), (700, 588), (772, 585), (785, 575), (820, 556), (880, 560), (935, 610), (955, 672), (996, 657),
           (1150, 494), (1174, 508), (1142, 624), (1410, 500), (1428, 518), (1418, 542), (1394, 592), (1390, 622),
           (1354, 640), (1354, 668), (1314, 690), (1308, 714), (1274, 742), (1236, 780), (1168, 818), (1112, 836),
           (1166, 856), (1274, 934), (1360, 996), (1370, 1060), (1375, 1112), (1326, 1142), (1240, 1120), (1144, 998),
           (1100, 960), (1006, 954), (910, 924), (856, 850), (824, 786), (814, 732), (778, 668), (748, 626), (680, 604)]
BODY = [(775, 590), (820, 560), (880, 564), (935, 614), (960, 680), (1060, 650), (1090, 720), (1060, 800), (1130, 860),
        (1180, 900), (1150, 960), (1010, 950), (915, 920), (860, 850), (828, 786), (818, 732), (782, 668), (752, 624)]


def cut_out():
    """The bird on a transparent background."""
    scale = 4
    size = (W * scale, H * scale)
    im = Image.open(ROOT / "assets/AmigaBOX.jpeg").convert("RGB").crop(BIRD).resize(size, Image.Resampling.BOX)
    im = ImageEnhance.Brightness(ImageEnhance.Color(im).enhance(1.25)).enhance(1.2)

    def mask(outline):
        m = Image.new("1", size)
        ImageDraw.Draw(m).polygon([((x - BIRD[0]) * size[0] / (BIRD[2] - BIRD[0]), (y - BIRD[1]) * size[1] / (BIRD[3] - BIRD[1])) for x, y in outline], fill=1)
        return m

    outline, body = mask(OUTLINE), mask(BODY)
    small = Image.new("RGBA", (W, H))
    for y in range(H):
        for x in range(W):
            spots = [(x * scale + i, y * scale + j) for i in range(scale) for j in range(scale)]
            solid = [im.getpixel(q) for q in spots if body.getpixel(q) or (outline.getpixel(q) and max(im.getpixel(q)) > 105)]
            if len(solid) >= 6:
                small.putpixel((x, y), tuple(sum(c[i] for c in solid) // len(solid) for i in range(3)) + (255,))
    return small


def indexed(im, colors):
    """Rows of palette indexes with 0 for transparent, and the palette (index 1 first)."""
    solid = [p[:3] for p in im.getdata() if p[3]]
    strip = Image.new("RGB", (len(solid), 1))
    strip.putdata(solid)
    q = strip.quantize(colors, Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    used = sorted(set(q.getdata()))
    flat = q.getpalette()
    it = iter(q.getdata())
    rows = [[used.index(next(it)) + 1 if im.getpixel((x, y))[3] else 0 for x in range(im.width)] for y in range(im.height)]
    return rows, [tuple(flat[c * 3:c * 3 + 3]) for c in used]


def chunk(name, data):
    return name + struct.pack(">I", len(data)) + data + b"\0" * (len(data) & 1)


def icon(path, kind, rows, palette, tool=None, stack=131072):
    """A Workbench icon: the classic 4-colour picture, then the colour one (AmigaOS 3.5+)."""
    w, h = len(rows[0]), len(rows)

    def planes():
        bright = [0] + [2 if sum(c) > 330 else 1 for c in palette]  # white or black
        out = b""
        for plane in range(2):
            for row in rows:
                bits = "".join(str(bright[c] >> plane & 1) for c in row).ljust((w + 15) // 16 * 16, "0")
                out += int(bits, 2).to_bytes(len(bits) // 8, "big")
        return out

    image = struct.pack(">hhhhhIBBI", 0, 0, w, h, 2, 1, 3, 0, 0) + planes()
    data = struct.pack(">HH", 0xE310, 1)
    data += struct.pack(">IhhhhHHHIIIiIHI", 0, 0, 0, w, h, 6, 3, 1, 1, 1, 0, 0, 0, 0, 1)
    data += struct.pack(">BBIIIIIII", {"drawer": 2, "tool": 3, "project": 4}[kind], 0, 1 if tool else 0, 0,
                        0x80000000, 0x80000000, 1 if kind == "drawer" else 0, 0, stack)
    assert len(data) == 78
    if kind == "drawer":
        data += struct.pack(">hhhhBBIIIIIIIhhHHH", 60, 40, 420, 200, 255, 255, 0, 0x0200107F, 0, 0, 0, 0, 0, 90, 40, 0xFFFF, 0xFFFF, 1)
        data += struct.pack(">ii", 0, 0)
        assert len(data) == 78 + 56
    data += image + image
    if tool:
        data += struct.pack(">I", len(tool) + 1) + tool.encode() + b"\0"
    if kind == "drawer":
        data += struct.pack(">IH", 1, 1)  # only files with icons, shown as icons
    pal = b"".join(bytes(c) for c in [(150, 150, 150)] + palette)
    depth = max(1, len(palette).bit_length())

    def imag(rgb):
        pixels = b"".join(bytes(r) for r in rows)
        return chunk(b"IMAG", struct.pack(">BBBBBBHH", 0, len(palette), 3, 0, 0, depth, len(pixels) - 1, len(rgb) - 1) + pixels + rgb)

    selected = bytes(min(255, c + 45) for c in pal)
    body = b"ICON" + chunk(b"FACE", struct.pack(">BBBBH", w - 1, h - 1, 0, 0x11, len(pal) - 1)) + imag(pal) + imag(selected)
    path.write_bytes(data + b"FORM" + struct.pack(">I", len(body)) + body)


def main():
    bird = cut_out()
    rows, palette = indexed(bird, COLORS)
    head = ["/* Generated by tools/make_logo.py. Do not edit. */", f"#define LOGO_W {W}", f"#define LOGO_H {H}", f"#define LOGO_COLORS {len(palette)}",
            "static const unsigned long logo_rgb[LOGO_COLORS] = {" + ",".join("0x%02x%02x%02x" % c for c in palette) + "};",
            "/* 0 is transparent, 1.. = logo_rgb */",
            "static const unsigned char logo_data[LOGO_H][LOGO_W] = {"]
    head += ["  {" + ",".join(map(str, r)) + "}," for r in rows] + ["};"]
    (ROOT / "src/gen/logo.h").write_text("\n".join(head) + "\n")

    icons = ROOT / "assets/icons"
    icons.mkdir(parents=True, exist_ok=True)
    icon(icons / "StormTest.info", "tool", rows, palette)
    icon(icons / "Drawer.info", "drawer", rows, palette)
    art = (ROOT / "src/gen/art.h").read_text()
    colors = [int(c, 16) for c in re.search(r"icon_rgb\[ICON_COLORS\] = \{([^}]*)\}", art)[1].split(", ")]
    page = re.search(r"/\* new \*/(.*?)\n  \},", art, re.S)[1]
    small = [[int(c) for c in m.split(",")] for m in re.findall(r"\{([\d,]+)\}", page)]
    big = [[c for c in r for _ in range(3)] for r in small for _ in range(3)]
    icon(icons / "Text.info", "project", big, [(c >> 16, c >> 8 & 255, c & 255) for c in colors], "SYS:Utilities/MultiView", 8192)
    preview = Image.new("RGB", (W * 3 * 8, H * 8), (26, 35, 71))
    for i, back in enumerate([(26, 35, 71), (150, 150, 150), (255, 255, 255)]):
        tile = Image.new("RGB", (W, H), back)
        for y in range(H):
            for x in range(W):
                if rows[y][x]:
                    tile.putpixel((x, y), palette[rows[y][x] - 1])
        preview.paste(tile.resize((W * 8, H * 8), 0), (i * W * 8, 0))
    (ROOT / "build").mkdir(exist_ok=True)
    preview.save(ROOT / "build/logo-preview.png")


main()
