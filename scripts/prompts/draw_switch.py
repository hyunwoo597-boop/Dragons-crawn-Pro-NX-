#!/usr/bin/env python3
"""PS4NX: paint Nintendo Switch glyphs over the PlayStation ones in Dragon's Crown Pro's button atlas
(Interface_arranged000, 1024x512), in place, the same way draw_dcp.py paints Xbox ones: every sprite keeps its
rectangle, so the game's prompts change without touching anything else.

    draw_switch.py atlas.png out.png [--font Poppins-Bold.ttf]

The face buttons follow the runtime's default, positional mapping: Cross -> B (bottom), Circle -> A (right),
Square -> Y (left), Triangle -> X (top). START/OPTIONS become (+), SELECT/SHARE and the touchpad become (-), the PS
logo becomes HOME, L1/R1 read L/R and L2/R2 read LZ/RZ (the game draws the digit after the L/R body). Everything is
drawn in the Switch's own look: white keys with dark grey ink and a thin grey rim, round for A/B/X/Y, +/-, HOME and the
d-pad (four round keys with arrows, as on a Joy-Con), rounded squares for L and R.
Letters in Poppins Bold (SIL Open Font License). Writes out.png, out.changed.npy and switch_compare.png.
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import draw_dcp as base

# Xbox letter at each spot -> the Switch letter at the same spot
XBOX_TO_SWITCH = {'A': 'B', 'B': 'A', 'X': 'Y', 'Y': 'X'}
PLUS = {'MENU': '+', 'VIEW': '-'}
# The Switch's own look (its button-mapping screens): white keys, dark grey ink, a thin grey rim.
FACE = (244, 244, 244, 255)
DIM_FACE = (176, 176, 180, 255)
INK = (46, 46, 50, 255)
RIM = (128, 128, 134, 255)
SHADOW = (0, 0, 0, 150)
# L / R bodies (the 1 / 2 digits are drawn after them) and the L / R letters that sit in text
BUMPERS = {(407, 342, 510, 435): 'L', (2, 406, 105, 499): 'R'}
TEXT_LR = {(886, 68, 922, 112): 'R', (710, 464, 746, 508): 'L'}
# the d-pad: the cross with arrows, the plain cross, and the single arms drawn over an arm (one with its arrow)
DPAD_ARROWS = (328, 4, 442, 118)
DPAD_PLAIN = (204, 6, 318, 122)
DPAD_ARM_ARROW = (153, 208, 195, 264)
DPAD_ARM = (876, 344, 918, 398)
S = 4  # supersampling


def _canvas(size):
    w, h = size
    im = Image.new('RGBA', (w * S, h * S), (0, 0, 0, 0))
    return im, ImageDraw.Draw(im)


def _disc(d, cx, cy, r, face=FACE):
    """A key: a soft shadow, a grey rim, the white face."""
    d.ellipse((cx - r - S * 2, cy - r - S, cx + r + S * 2, cy + r + S * 3), fill=SHADOW)
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=RIM)
    k = max(S * 1.5, r * 0.07)
    d.ellipse((cx - r + k, cy - r + k, cx + r - k, cy + r - k), fill=face)


def _letter(d, cx, cy, text, font, px, fill=INK):
    f = ImageFont.truetype(font, max(8, int(px)))
    d.text((cx, cy), text, font=f, fill=fill, anchor='mm')


def _triangle(d, cx, cy, r, direction, fill=INK):
    pts = {'up': [(0, -1), (0.87, 0.5), (-0.87, 0.5)], 'down': [(0, 1), (0.87, -0.5), (-0.87, -0.5)],
           'left': [(-1, 0), (0.5, -0.87), (0.5, 0.87)], 'right': [(1, 0), (-0.5, -0.87), (-0.5, 0.87)]}[direction]
    d.polygon([(cx + x * r, cy + y * r) for x, y in pts], fill=fill)


def _done(im, size):
    return im.resize(size, Image.LANCZOS)


def key_layer(size, letter, font, frac=0.94):
    """A round key with a dark letter (A, B, X, Y)."""
    w, h = size
    im, d = _canvas(size)
    r = min(w, h) * S * frac / 2
    _disc(d, w * S / 2, h * S / 2, r)
    _letter(d, w * S / 2, h * S / 2 + r * 0.03, letter, font, r * 1.12)
    return _done(im, size)


def icon_layer(size, symbol):
    """A round key with a dark + or -."""
    w, h = size
    im, d = _canvas(size)
    cx, cy = w * S / 2, h * S / 2
    r = min(w, h) * S * 0.46
    _disc(d, cx, cy, r)
    t, arm = r * 0.17, r * 0.55
    d.rectangle((cx - arm, cy - t, cx + arm, cy + t), fill=INK)
    if symbol == '+':
        d.rectangle((cx - t, cy - arm, cx + t, cy + arm), fill=INK)
    return _done(im, size)


def home_layer(size):
    """A round key with a dark house (HOME)."""
    w, h = size
    im, d = _canvas(size)
    cx, cy = w * S / 2, h * S / 2
    r = min(w, h) * S * 0.46
    _disc(d, cx, cy, r)
    s = r * 1.1
    d.polygon([(cx, cy - s * 0.42), (cx - s * 0.42, cy - s * 0.02), (cx + s * 0.42, cy - s * 0.02)], fill=INK)
    d.rectangle((cx - s * 0.28, cy - s * 0.06, cx + s * 0.28, cy + s * 0.36), fill=INK)
    d.rectangle((cx - s * 0.09, cy + s * 0.1, cx + s * 0.09, cy + s * 0.36), fill=FACE)
    return _done(im, size)


def keycap_layer(size, letter, font, margin=0.06):
    """A rounded square key with a dark letter (L, R)."""
    w, h = size
    im, d = _canvas(size)
    m = min(w, h) * S * margin
    box = (m, m, w * S - m, h * S - m)
    rad = min(w, h) * S * 0.2
    d.rounded_rectangle((box[0] - S, box[1] + S, box[2] + S, box[3] + S * 3), rad, fill=SHADOW)
    d.rounded_rectangle(box, rad, fill=RIM)
    k = max(S * 1.5, min(w, h) * S * 0.05)
    d.rounded_rectangle((box[0] + k, box[1] + k, box[2] - k, box[3] - k), rad - k, fill=FACE)
    _letter(d, w * S / 2, h * S / 2 + S, letter, font, (box[3] - box[1]) * 0.62)
    return _done(im, size)


def dpad_layer(size, arrows, face):
    """The d-pad as the Joy-Con has it: four round keys, each with its arrow."""
    w, h = size
    im, d = _canvas(size)
    cx, cy = w * S / 2, h * S / 2
    off, r = min(w, h) * S * 0.33, min(w, h) * S * 0.165
    for direction, (dx, dy) in {'up': (0, -1), 'down': (0, 1), 'left': (-1, 0), 'right': (1, 0)}.items():
        _disc(d, cx + dx * off, cy + dy * off, r, face)
        if arrows:
            _triangle(d, cx + dx * off, cy + dy * off, r * 0.45, direction)
    return _done(im, size)


def arm_layer(size, arrow):
    """One d-pad key, drawn over an arm of the plain d-pad (pointing up, the game turns it)."""
    w, h = size
    im, d = _canvas(size)
    r = min(w, h) * S * 0.46
    cx, cy = w * S / 2, h * S / 2
    _disc(d, cx, cy, r)
    if arrow:
        _triangle(d, cx, cy, r * 0.45, 'up')
    return _done(im, size)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('atlas'); ap.add_argument('out')
    ap.add_argument('--font', default=base.FONT_BOLD)
    args = ap.parse_args()
    font = args.font
    if not Path(font).is_file():
        ap.error(f'font not found: {font}')
    src = Image.open(args.atlas).convert('RGBA')
    a = np.array(src)
    changed = np.zeros(a.shape[:2], bool)

    def mark(box):
        changed[box[1]:box[3], box[0]:box[2]] = True

    def put(box, layer):
        x0, y0, x1, y1 = box
        a[y0:y1, x0:x1] = 0
        base.paste(a, box, layer)
        mark(box)

    def size_of(box):
        return (box[2] - box[0], box[3] - box[1])

    # face buttons: white keys with dark letters
    for box, xbox in base.DISCS.items():
        put(box, key_layer(size_of(box), XBOX_TO_SWITCH[xbox], font))
    # PS logo -> HOME
    for box in base.GUIDE:
        put(box, home_layer(size_of(box)))
    # the small glyphs that sit in text -> small round keys
    for box, xbox in base.SMALL.items():
        put(box, key_layer(size_of(box), XBOX_TO_SWITCH[xbox], font, frac=1.0))
    # START/OPTIONS and SELECT/SHARE words and ovals -> (+) / (-) keys
    for box, word in list(base.LABELS.items()) + list(base.OVALS.items()):
        put(box, icon_layer(size_of(box), PLUS[word]))
    # the digits drawn after the L/R bodies: 1 -> nothing (L / R), 2 -> Z (ZL / ZR)
    for box, xbox in base.DIGITS.items():
        x0, y0, x1, y1 = box
        a[y0:y1, x0:x1] = 0
        if xbox == 'T':
            base.paste(a, box, base.text_layer(size_of(box), 'Z', font, base.fit_px(box, 0.95), (255, 255, 255, 255), stroke=2))
        mark(box)
    # L / R bodies and letters -> rounded square keys
    for box, letter in list(BUMPERS.items()) + list(TEXT_LR.items()):
        put(box, keycap_layer(size_of(box), letter, font))
    # d-pad -> four round keys
    put(DPAD_ARROWS, dpad_layer(size_of(DPAD_ARROWS), True, FACE))
    put(DPAD_PLAIN, dpad_layer(size_of(DPAD_PLAIN), True, DIM_FACE))
    put(DPAD_ARM_ARROW, arm_layer(size_of(DPAD_ARM_ARROW), True))
    put(DPAD_ARM, arm_layer(size_of(DPAD_ARM), False))
    # touchpad surface and word -> copies of the (-) key
    base.paint_touchpad(a, changed)

    out = Image.fromarray(a)
    out.save(args.out)
    np.save(Path(args.out).with_suffix('.changed.npy'), changed)
    sheet = Image.new('RGBA', (1024, 1024 + 8), (60, 60, 60, 255))
    for k, im in enumerate((src, out)):
        bg = Image.new('RGBA', im.size, (60, 60, 60, 255)); bg.alpha_composite(im); sheet.paste(bg, (0, k * 516))
    sheet.save(Path(args.out).with_name('switch_compare.png'))
    print(f'edited {changed.sum()} px -> {args.out}')


if __name__ == '__main__':
    main()
