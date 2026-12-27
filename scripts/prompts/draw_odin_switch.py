#!/usr/bin/env python3
"""PS4NX: Nintendo Switch glyphs over the PlayStation ones in Odin Sphere Leifthrasir's button atlas
(HD_Interface_arranged021, 512x256, in Interface.ftx / GUI/HD_Interface.ftx), in place: every sprite keeps its
rectangle and the game's own glossy button, only what is drawn on it changes.

    draw_odin_switch.py atlas.png out.png [--font Poppins-Bold.ttf]

Face buttons follow the runtime's positional mapping: Cross -> B, Circle -> A, Square -> Y, Triangle -> X.
OPTIONS / START read +, SELECT / SHARE / TOUCHPAD read -, the PS logo reads HOME. Writes out.png, out.changed.npy and
odin_switch_compare.png.
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

S = 4
EMPTY = (420, 119, 462, 161)                     # the plain round button
BUTTONS = {                                      # round buttons with the symbol baked in: letter
    (336, 1, 382, 47): 'Y', (384, 1, 430, 47): 'Y',
    (280, 55, 326, 101): 'A', (328, 55, 374, 101): 'A',
    (324, 119, 370, 165): 'B', (372, 119, 418, 165): 'B',
    (226, 171, 272, 217): 'X', (274, 171, 320, 217): 'X',
    (324, 167, 370, 213): 'HOME',
}
SYMBOLS = {                                      # bare white symbols
    (475, 1, 503, 31): 'B', (412, 57, 446, 85): 'X', (412, 87, 434, 109): 'Y', (64, 110, 92, 138): 'A',
    (296, 143, 322, 169): 'Y', (420, 164, 450, 191): 'X', (329, 220, 353, 245): 'B', (372, 211, 398, 237): 'A',
}
WORDS = {                                        # outlined white words: the Switch key they become
    (1, 68, 92, 92): '+', (251, 2, 334, 26): '-', (225, 144, 293, 168): '+', (173, 220, 246, 244): '-',
    (223, 118, 323, 142): '-',
}
PILLS = {(102, 2, 190, 47): '-', (99, 167, 170, 211): '+', (98, 120, 170, 165): 'HOME'}


def font(path, px):
    return ImageFont.truetype(path, px)


def text_layer(size, text, fpath, height, fill, stroke=0, stroke_fill=(0, 0, 0, 255)):
    """The text centred in a transparent size-sized layer, its ink about `height` pixels tall."""
    w, h = size
    big = Image.new('RGBA', (w * S, h * S), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    if text in '+-':
        # Drawn bars: the font's + and - are too thin to read at this size.
        cx, cy, arm, bar = w * S / 2, h * S / 2, height * S * .42, max(S * 2.2, height * S * .2)
        def bars(grow, col):
            d.rounded_rectangle([cx - arm - grow, cy - bar / 2 - grow, cx + arm + grow, cy + bar / 2 + grow], bar / 2 + grow, fill=col)
            if text == '+':
                d.rounded_rectangle([cx - bar / 2 - grow, cy - arm - grow, cx + bar / 2 + grow, cy + arm + grow], bar / 2 + grow, fill=col)
        if stroke:
            bars(stroke * S, stroke_fill)
        bars(0, fill)
    else:
        px = int(height * S * (1.38 if len(text) == 1 else 1.0))
        f = font(fpath, px)
        box = d.textbbox((0, 0), text, font=f, stroke_width=stroke * S)
        tw, th = box[2] - box[0], box[3] - box[1]
        limit = w * S * .9
        if tw > limit:
            f = font(fpath, int(px * limit / tw))
            box = d.textbbox((0, 0), text, font=f, stroke_width=stroke * S)
            tw, th = box[2] - box[0], box[3] - box[1]
        d.text(((w * S - tw) / 2 - box[0], (h * S - th) / 2 - box[1]), text, font=f, fill=fill,
               stroke_width=stroke * S, stroke_fill=stroke_fill)
    return big.resize((w, h), Image.LANCZOS)


def symbol_colour(sprite):
    """The colour the symbol is drawn in: the brightest pixels of the sprite's middle."""
    a = np.array(sprite).astype(np.float64)
    h, w = a.shape[:2]
    mid = a[h // 4:h * 3 // 4, w // 4:w * 3 // 4].reshape(-1, 4)
    mid = mid[mid[:, 3] > 200]
    lum = mid[:, :3].max(1)
    top = mid[lum >= np.percentile(lum, 92)]
    c = top[:, :3].mean(0)
    return tuple(int(v) for v in c) + (255,)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('atlas'); ap.add_argument('out')
    ap.add_argument('--font', default='/usr/share/fonts/truetype/google-fonts/Poppins-Bold.ttf')
    a = ap.parse_args()
    src = Image.open(a.atlas).convert('RGBA')
    out = src.copy()
    empty = src.crop(EMPTY)

    for box, letter in BUTTONS.items():
        x0, y0, x1, y1 = box
        sprite = src.crop(box)
        w, h = sprite.size
        colour = (255, 255, 255, 255) if letter == 'HOME' else symbol_colour(sprite)
        # The plain button's face, scaled to this one, over its middle disc (the rim is kept).
        face = empty.resize((w, h), Image.LANCZOS)
        mask = Image.new('L', (w * S, h * S), 0)
        r = w * S * .40
        ImageDraw.Draw(mask).ellipse([w * S / 2 - r, h * S / 2 - r, w * S / 2 + r, h * S / 2 + r], fill=255)
        mask = mask.resize((w, h), Image.LANCZOS)
        base = Image.composite(face, sprite, mask)
        if letter == 'HOME':
            lay = Image.new('RGBA', (w * S, h * S), (0, 0, 0, 0))
            d = ImageDraw.Draw(lay)
            cx, cy, s = w * S / 2, h * S / 2, w * S * .24
            d.polygon([(cx - s, cy - s * .05), (cx, cy - s * .95), (cx + s, cy - s * .05)], fill=colour)
            d.rectangle([cx - s * .68, cy - s * .1, cx + s * .68, cy + s * .8], fill=colour)
            d.rectangle([cx - s * .2, cy + s * .25, cx + s * .2, cy + s * .8], fill=(30, 30, 34, 255))
            lay = lay.resize((w, h), Image.LANCZOS)
        else:
            lay = text_layer((w, h), letter, a.font, h * .42, colour)
        base.alpha_composite(lay)
        out.paste(base, (x0, y0))

    for box, letter in SYMBOLS.items():
        x0, y0, x1, y1 = box
        w, h = x1 - x0, y1 - y0
        out.paste(Image.new('RGBA', (w, h), (0, 0, 0, 0)), (x0, y0))
        out.alpha_composite(text_layer((w, h), letter, a.font, min(w, h) * .72, (255, 255, 255, 255)), (x0, y0))

    for box, key in WORDS.items():
        x0, y0, x1, y1 = box
        w, h = x1 - x0, y1 - y0
        out.paste(Image.new('RGBA', (w, h), (0, 0, 0, 0)), (x0, y0))
        out.alpha_composite(text_layer((w, h), key, a.font, h * .8, (255, 255, 255, 255), stroke=2), (x0, y0))

    for box, key in PILLS.items():
        x0, y0, x1, y1 = box
        sprite = src.crop(box)
        w, h = sprite.size
        arr = np.array(sprite)
        dark = arr[(arr[..., 3] > 200) & (arr[..., :3].max(-1) < 70)][:, :3]
        fill = tuple(int(v) for v in np.median(dark, 0)) + (255,)
        # The pill's inside without its word: the alpha shape shrunk, filled with its dark colour.
        # The word only: its bright pixels away from the pill's light rim, grown a little for their dark edging.
        ink = (arr[..., :3].max(-1) > 90) & (arr[..., 3] > 200)
        rim = np.zeros_like(ink)
        rim[int(h * .2):int(h * .8), int(w * .07):int(w * .93)] = True
        word = Image.fromarray(((ink & rim) * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(5))
        base = sprite.copy()
        base.paste(Image.new('RGBA', (w, h), fill), (0, 0), word.filter(ImageFilter.GaussianBlur(.8)))
        base.alpha_composite(text_layer((w, h), key, a.font, h * (.5 if key == 'HOME' else .55), (255, 255, 255, 255)))
        out.paste(base, (x0, y0))

    out.save(a.out)
    changed = (np.array(out) != np.array(src)).any(-1)
    np.save(Path(a.out).with_suffix('.changed.npy'), changed)
    cmp = Image.new('RGBA', (src.width, src.height * 2), (60, 60, 90, 255))
    cmp.alpha_composite(src, (0, 0)); cmp.alpha_composite(out, (0, src.height))
    cmp.convert('RGB').save(Path(a.out).parent / 'odin_switch_compare.png')
    print(f'{a.out}: {int(changed.sum())} pixels changed')


if __name__ == '__main__':
    main()
