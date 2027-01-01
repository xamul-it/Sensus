#!/usr/bin/env python3
"""Writes src/letters.h: the letters and the turn signs for the line on the driver display (src/strip.c), as shades of 0 to 15, two to a
byte. The unit's own fonts are out of reach there.  python tools/make-letters.py <Roboto-Medium.ttf>. Needs pillow.
The font has to be the whole one (src/hinted of github.com/googlefonts/roboto-2): those that web pages use lack most letters with accents,
and would give boxes. So a letter that the font lacks ends this."""
import os
import sys
from PIL import Image, ImageDraw, ImageFont
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SIGN = 60
LATIN, GREEK, CYRILLIC = [(0x20, 0x7E), (0xA0, 0x17F)], [(0x386, 0x386), (0x388, 0x38A), (0x38C, 0x38C), (0x38E, 0x3A1), (0x3A3, 0x3CE)], [(0x400, 0x45F), (0x490, 0x491)]
MORE = [(0x18F, 0x18F), (0x192, 0x192), (0x1A0, 0x1A1), (0x1AF, 0x1B0), (0x1CD, 0x1CE), (0x1E6, 0x1E7), (0x1FA, 0x1FF), (0x218, 0x21B), (0x259, 0x259), (0x492, 0x4F9), (0x1E80, 0x1E85), (0x1EA0, 0x1EF9),
        (0x2010, 0x2015), (0x2018, 0x201E), (0x2022, 0x2022), (0x2030, 0x2030), (0x2032, 0x2033), (0x2039, 0x203A), (0x20AC, 0x20AC), (0x2116, 0x2116), (0x2122, 0x2122)]
LINES = [("small", 25, 32, 24, LATIN + GREEK + CYRILLIC + MORE + [(0x2026, 0x2026)]),      # name, size, height, where the letters stand
         ("large", 36, 40, 32, LATIN + GREEK + CYRILLIC + [(0x2026, 0x2026)])]


def shades(im):
    v = [(p + 8) // 17 for p in im.tobytes()]
    if len(v) % 2: v.append(0)
    return [v[i] | v[i + 1] << 4 for i in range(0, len(v), 2)]


def main(path):
    signs = []
    for i in range(1, 17):
        signs += shades(Image.open(os.path.join(HERE, "qml", "icons", "sign%d.png" % i)).convert("RGBA").getchannel("A").resize((SIGN, SIGN), Image.LANCZOS))
    with open(os.path.join(HERE, "src", "letters.h"), "w", newline="\n") as f:
        def write(name, d):
            f.write("static const unsigned char %s[%d] = {\n" % (name, len(d)))
            for i in range(0, len(d), 64): f.write("".join("%d," % b for b in d[i:i + 64]) + "\n")
            f.write("};\n")
        f.write("/* letters.h - made by tools/make-letters.py from Roboto Medium and Material Symbols, both of Google, Apache 2.0 */\n")
        f.write("typedef struct { unsigned short code, step; unsigned at; } letter;\nenum { SIGN_SIDE = %d };\n" % SIGN)
        write("sign_shade", signs)
        for name, size, high, base, codes in LINES:
            font = ImageFont.truetype(path, size)
            data, table = [], []
            box = font.getmask(chr(0xFFFF)); box = (box.size, bytes(box))
            codes = sorted({c for a, b in codes for c in range(a, b + 1)})      # strip.c looks them up by halves
            lacks = [c for c in codes if (font.getmask(chr(c)).size, bytes(font.getmask(chr(c)))) == box]
            if [c for c in lacks if not 0x492 <= c <= 0x4F9]: sys.exit("not the whole font, it lacks: " + " ".join("%04X" % c for c in lacks))
            codes = [c for c in codes if c not in lacks]      # of the rare Cyrillic ones a few are in no Roboto
            for c in codes:
                w = max(1, round(font.getlength(chr(c)))) + 2    # a point on each side for what sticks out
                im = Image.new("L", (w, high), 0)
                ImageDraw.Draw(im).text((1, base), chr(c), 255, font, "ls")
                table.append((c, w - 2, len(data)))
                data += shades(im)
            f.write("enum { %s_H = %d, %s_N = %d };\nstatic const letter %s[%s_N] = {\n" % (name.upper(), high, name.upper(), len(table), name, name.upper()))
            for i in range(0, len(table), 8): f.write("  " + " ".join("{ %d, %d, %d }," % t for t in table[i:i + 8]) + "\n")
            f.write("};\n")
            write(name + "_shade", data)
            print(name, len(table), "letters,", len(data), "bytes")


main(sys.argv[1])
