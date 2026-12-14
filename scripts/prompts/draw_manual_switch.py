#!/usr/bin/env python3
"""PS4NX: the in-game manual's "Basic operation" page (KR_manual_004, 3840x2160) for Nintendo Switch.

    draw_manual_switch.py page.png out.png [--font NotoSansCJK-Bold.ttc]

The DUALSHOCK 4 diagram and its labels are taken out (inpainted from the background around them) and a Joy-Con
grip drawn here, with Switch button names, takes their place. On the rest of the page only the PlayStation glyphs
change: the square of "Other controls" becomes Y, the circle of the title menu line becomes A (the runtime maps the
face buttons by position: Cross -> B, Circle -> A, Square -> Y, Triangle -> X; OPTIONS -> +, the touchpad button
-> -, the touchpad -> the touch screen). Writes out.png, out.changed.npy and a half-size preview out.preview.jpg.
"""
import argparse
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy import ndimage

FONT = '/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc'
FONT_REGULAR = '/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc'
ORANGE = (252, 181, 22)
WHITE = (255, 255, 255)
REGION = (60, 430, 1880, 1700)          # the diagram, taken out and drawn again
SS = 3                                  # supersampling of the drawing


def font(size, path=FONT):
    return ImageFont.truetype(path, size * SS, index=1)   # Noto Sans CJK KR


class Canvas:
    """Draws at SS times the page size; `result()` gives the page-size RGBA layer."""

    def __init__(self, w, h):
        self.img = Image.new('RGBA', (w * SS, h * SS), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.img)

    def text(self, x, y, s, size, color=WHITE, path=FONT):
        f = font(size, path)
        self.d.text((x * SS, y * SS), s, font=f, fill=color + (255,))
        return x + f.getlength(s) / SS

    def width(self, s, size, path=FONT):
        return font(size, path).getlength(s) / SS

    def bullet(self, x, y, color=WHITE):
        """The page's ▶: 31 x 34, its top at y."""
        self.d.polygon([(x * SS, y * SS), ((x + 29) * SS, (y + 17) * SS), (x * SS, (y + 34) * SS)], fill=color + (255,))

    def line(self, pts, w=3, color=WHITE):
        self.d.line([(x * SS, y * SS) for x, y in pts], fill=color + (255,), width=w * SS, joint='curve')

    def dot(self, x, y, r=7, color=WHITE):
        self.d.ellipse(((x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS), fill=color + (255,))

    def chip(self, x, y, label):
        """Orange rounded chip with a white letter, like the page's L1 / R1 chips (68 x 40)."""
        self.d.rounded_rectangle((x * SS, y * SS, (x + 68) * SS, (y + 40) * SS), radius=6 * SS, fill=ORANGE + (255,))
        f = font(26)
        tw = f.getlength(label) / SS
        self.d.text(((x + 34 - tw / 2) * SS, (y + 1) * SS), label, font=f, fill=WHITE + (255,))
        return x + 68

    def letter_disc(self, x, y, letter, size, color, stroke=4, text_color=None):
        """Outline circle with a letter inside (the Switch face-button mark) in a size x size box at (x, y)."""
        r = size / 2
        cx, cy = x + r, y + r
        self.d.ellipse(((cx - r + stroke / 2) * SS, (cy - r + stroke / 2) * SS, (cx + r - stroke / 2) * SS,
                        (cy + r - stroke / 2) * SS), outline=color + (255,), width=int(stroke * SS))
        f = font(int(size * 0.72))
        bb = f.getbbox(letter)
        tw, th = (bb[2] - bb[0]) / SS, (bb[3] - bb[1]) / SS
        self.d.text(((cx - tw / 2) * SS - bb[0], (cy - th / 2) * SS - bb[1]), letter, font=f,
                    fill=(text_color or color) + (255,))
        return x + size

    def result(self):
        return self.img.resize((self.img.width // SS, self.img.height // SS), Image.LANCZOS)


# ---- the Joy-Con grip ---------------------------------------------------------------------------------------------
GRIP_UNIT = 2.08                     # page pixels per drawing unit
GRIP_ORIGIN = (535, 780)             # top-left of the 380 x 290 unit drawing


def gp(x, y):
    return GRIP_ORIGIN[0] + x * GRIP_UNIT, GRIP_ORIGIN[1] + y * GRIP_UNIT


def draw_grip(page_w, page_h):
    """The grip layer (RGBA) and the page points the labels point at."""
    k = GRIP_UNIT * SS
    img = Image.new('RGBA', (page_w * SS, page_h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    def P(x, y):
        X, Y = gp(x, y)
        return X * SS, Y * SS

    def box(x0, y0, x1, y1):
        return (*P(x0, y0), *P(x1, y1))

    body = (24, 24, 26, 255)
    body_edge = (70, 70, 74, 255)
    joycon = (120, 122, 126, 255)
    joycon_dark = (92, 94, 98, 255)
    part = (58, 58, 62, 255)
    part_light = (150, 150, 155, 255)
    mark = (225, 225, 228, 255)

    # handles: the grip's black body under and beside the Joy-Con
    def capsule(a, b, r, fill):
        d.line([P(*a), P(*b)], fill=fill, width=int(2 * r * k))
        for cx, cy in (a, b):
            d.ellipse(box(cx - r, cy - r, cx + r, cy + r), fill=fill)

    # handles: the grip's black body runs from behind each Joy-Con down and out
    for (a, b) in (((92, 120), (62, 236)), ((288, 120), (318, 236))):
        capsule(a, b, 62, body_edge)
        capsule(a, b, 60, body)
    d.rounded_rectangle(box(118, 10, 262, 236), radius=int(16 * k), fill=body_edge)
    d.rounded_rectangle(box(120, 12, 260, 234), radius=int(14 * k), fill=body)
    # shoulder buttons (ZL/L, R/ZR) on top
    for x0 in (44, 252):
        d.rounded_rectangle(box(x0, -8, x0 + 84, 14), radius=int(10 * k), fill=part_light)
        d.rounded_rectangle(box(x0 + 2, -6, x0 + 82, 12), radius=int(9 * k), fill=joycon_dark)
    # Joy-Con
    for x0, outer_left in ((34, True), (250, False)):
        x1 = x0 + 96
        r = int(46 * k)
        d.rounded_rectangle(box(x0 - 1, -1, x1 + 1, 241), radius=r, fill=part_light)
        d.rounded_rectangle(box(x0, 0, x1, 240), radius=r, fill=joycon)
        # square the inner side (rails meet the grip)
        if outer_left:
            d.rectangle(box(x1 - 48, 0, x1, 240), fill=joycon)
            d.line([P(x1, 0), P(x1, 240)], fill=part_light, width=int(1.2 * k))
        else:
            d.rectangle(box(x0, 0, x0 + 48, 240), fill=joycon)
            d.line([P(x0, 0), P(x0, 240)], fill=part_light, width=int(1.2 * k))

    def stick(cx, cy):
        d.ellipse(box(cx - 30, cy - 30, cx + 30, cy + 30), fill=joycon_dark)
        d.ellipse(box(cx - 25, cy - 25, cx + 25, cy + 25), fill=part)
        d.ellipse(box(cx - 19, cy - 19, cx + 19, cy + 19), fill=(46, 46, 50, 255))
        d.ellipse(box(cx - 19, cy - 19, cx + 19, cy + 19), outline=(84, 84, 90, 255), width=int(1.5 * k))

    def round_button(cx, cy, r=11.5, label=None):
        d.ellipse(box(cx - r, cy - r, cx + r, cy + r), fill=part)
        if label:
            f = ImageFont.truetype(FONT, int(r * 1.25 * k), index=1)
            bb = f.getbbox(label)
            X, Y = P(cx, cy)
            d.text((X - (bb[2] - bb[0]) / 2 - bb[0], Y - (bb[3] - bb[1]) / 2 - bb[1]), label, font=f, fill=mark)

    def arrow(cx, cy, direction):
        s = 4.2
        pts = {'up': [(0, -s), (s, s * 0.6), (-s, s * 0.6)], 'down': [(0, s), (s, -s * 0.6), (-s, -s * 0.6)],
               'left': [(-s, 0), (s * 0.6, -s), (s * 0.6, s)], 'right': [(s, 0), (-s * 0.6, -s), (-s * 0.6, s)]}
        d.polygon([P(cx + x, cy + y) for x, y in pts[direction]], fill=mark)

    # left Joy-Con: stick over the direction buttons, (-) and capture
    stick(82, 56)
    for dx, dy, a in ((0, -24, 'up'), (0, 24, 'down'), (-24, 0, 'left'), (24, 0, 'right')):
        round_button(82 + dx, 146 + dy, 11)
        arrow(82 + dx, 146 + dy, a)
    d.rectangle(box(108, 14, 122, 18), fill=mark)                                   # (-)
    d.rounded_rectangle(box(96, 196, 112, 212), radius=int(3 * k), fill=part)       # capture
    d.ellipse(box(99, 199, 109, 209), fill=(40, 40, 44, 255))
    # right Joy-Con: face buttons over the stick, (+) and HOME
    for dx, dy, letter in ((0, -24, 'X'), (24, 0, 'A'), (0, 24, 'B'), (-24, 0, 'Y')):
        round_button(298 + dx, 56 + dy, 11.5, letter)
    stick(298, 146)
    d.rectangle(box(256, 14, 270, 18), fill=mark)                                   # (+)
    d.rectangle(box(261, 9, 265, 23), fill=mark)
    d.ellipse(box(272, 190, 292, 210), fill=part)                                   # HOME
    d.ellipse(box(272, 190, 292, 210), outline=(110, 110, 116, 255), width=int(1.2 * k))

    layer = img.resize((page_w, page_h), Image.LANCZOS)
    # the soft light edge the DUALSHOCK 4 drawing has
    alpha = np.asarray(layer)[..., 3].astype(np.float32) / 255
    glow = ndimage.gaussian_filter(ndimage.binary_dilation(alpha > 0.5, iterations=6).astype(np.float32), 9)
    targets = {
        'L': gp(86, -8), 'R': gp(294, -8), 'plus': gp(263, 16), 'minus': gp(115, 16),
        'A': gp(309.5, 56), 'dpad': gp(58 - 11, 146), 'lstick': gp(82, 86), 'rstick': gp(298, 176),
    }
    return layer, glow, targets


def inpaint_region(rgb, mask):
    out = cv2.inpaint(np.ascontiguousarray(rgb[..., ::-1]), mask.astype(np.uint8) * 255, 9, cv2.INPAINT_TELEA)
    return out[..., ::-1]


def glyph_boxes(a, zone, min_side=22, max_side=40):
    """Bright components in zone (x0, y0, x1, y1) shaped like one glyph (square-ish, min..max side)."""
    x0, y0, x1, y1 = zone
    sub = a[y0:y1, x0:x1].astype(int)
    m = sub.min(axis=2) > 190
    lab, _ = ndimage.label(ndimage.binary_closing(m, iterations=1))
    out = []
    for sl in ndimage.find_objects(lab):
        ys, xs = sl
        h, w = ys.stop - ys.start, xs.stop - xs.start
        if not (min_side <= h <= max_side and min_side <= w <= max_side and abs(h - w) <= 6):
            continue
        comp = lab[sl] == lab[sl][h // 2, 0] if lab[sl][h // 2, 0] else lab[sl] > 0
        fill = comp.mean()
        hollow = not comp[h // 3:h - h // 3, w // 3:w - w // 3].any()
        if hollow and 0.2 < fill < 0.6:            # an outline glyph (square, circle), not a letter or a +
            out.append((x0 + xs.start, y0 + ys.start, x0 + xs.stop, y0 + ys.stop))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('page'); ap.add_argument('out')
    ap.add_argument('--font', default=FONT)
    a = ap.parse_args()
    page = Image.open(a.page).convert('RGBA')
    W, H = page.size
    assert (W, H) == (3840, 2160), page.size
    rgba = np.asarray(page).copy()
    rgb = rgba[..., :3].copy()

    # ---- take out the diagram: its bright text and lines, and the controller with its light edge
    x0, y0, x1, y1 = REGION
    v = rgb.astype(int)
    bright = (v.min(axis=2) > 150) | ((v[..., 0] > 190) & (v[..., 1] > 110) & (v[..., 2] < 110))
    mask = np.zeros((H, W), bool)
    mask[y0:y1, x0:x1] = bright[y0:y1, x0:x1]
    mask = ndimage.binary_dilation(mask, iterations=5)
    ctrl = np.zeros((H, W), np.uint8)
    cv2.ellipse(ctrl, (930, 1030), (470, 310), 0, 0, 360, 1, -1)       # DUALSHOCK 4 body, grips and halo
    cv2.rectangle(ctrl, (470, 760), (1390, 1140), 1, -1)
    for cx in (650, 1210):
        cv2.ellipse(ctrl, (cx, 1190), (175, 170), 0, 0, 360, 1, -1)
    ctrl = ctrl.astype(bool)
    mask |= ctrl
    # bottom line's squares (Other controls) and the title menu line's circle
    squares = glyph_boxes(rgb, (900, 1850, 1300, 1960))
    circles = glyph_boxes(rgb, (2200, 290, 2320, 360), 24, 40)
    for bx0, by0, bx1, by1 in squares + circles:
        mask[by0 - 3:by1 + 3, bx0 - 3:bx1 + 3] = True
    print('squares', squares, 'circles', circles)
    clean = inpaint_region(rgb, mask)
    # the controller's wide area: filled at an eighth of the size, so it is a soft wash rather than streaks
    small = cv2.resize(rgb, (W // 8, H // 8), interpolation=cv2.INTER_AREA)
    small_mask = cv2.resize(ctrl.astype(np.uint8), (W // 8, H // 8), interpolation=cv2.INTER_NEAREST)
    small_mask = cv2.dilate(small_mask, np.ones((3, 3), np.uint8))
    wash = cv2.inpaint(np.ascontiguousarray(small[..., ::-1]), small_mask * 255, 6, cv2.INPAINT_TELEA)[..., ::-1]
    wash = cv2.GaussianBlur(cv2.resize(wash, (W, H), interpolation=cv2.INTER_CUBIC), (0, 0), 6)
    soft = ndimage.gaussian_filter(ctrl.astype(np.float32), 6)[..., None]
    clean = (clean * (1 - soft) + wash * soft).astype(np.uint8)

    # ---- the grip, then the labels
    grip, glow, t = draw_grip(W, H)
    base = clean.astype(np.float32)
    halo = (glow * 0.55)[..., None]
    base = base * (1 - halo) + np.array([214, 196, 150], np.float32) * halo * 0.55 + base * halo * 0.45
    out = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8)).convert('RGBA')
    out.alpha_composite(grip)

    c = Canvas(W, H)
    hs, bs, lh = 42, 38, 44                # header size, body size, body line height

    def block(x, y, header, lines, head_chip=None, head_disc=None):
        """Header at (x, y) and its ▶ lines; the header's right end and middle."""
        hx = x
        if head_chip:
            hx = c.chip(x, y + 8, head_chip) + 8
        if head_disc:
            hx = c.letter_disc(x, y + 2, head_disc, 44, ORANGE, stroke=4.5) + 8
        end = c.text(hx, y - 10, header, hs, ORANGE)
        for i, s in enumerate(lines):
            ly = y + 50 + i * lh
            c.bullet(x + 5, ly + 2)
            c.text(x + 48, ly - 10, s, bs)
        return end, y + 22

    title = 'Nintendo Switch 컨트롤러 (Joy-Con 그립)'
    c.text(911 - c.width(title, 36, path=FONT_REGULAR) / 2, 432, title, 36, path=FONT_REGULAR)

    # L button (left shoulder)
    end, mid = block(304, 549, '버튼', ['손가락 커서로 선택', '메뉴 결정', '로니 열기 지시'], head_chip='L')
    c.line([(end + 12, mid), (t['L'][0], mid), (t['L'][0], t['L'][1])]); c.dot(*t['L'])
    # (-) button: the touchpad button's click
    end, mid = block(745, 612, '버튼', ['손가락 커서로 선택'], head_disc='−')
    c.line([(t['minus'][0], 712), (t['minus'][0], t['minus'][1])]); c.dot(*t['minus'])
    # (+) button: OPTIONS
    end, mid = block(1170, 560, '버튼', ['스타트 메뉴'], head_disc='+')
    c.line([(1158, mid), (t['plus'][0], mid), (t['plus'][0], t['plus'][1])]); c.dot(*t['plus'])
    # R button (right shoulder)
    end, mid = block(1440, 680, '버튼', ['회피'], head_chip='R')
    c.line([(1428, mid), (t['R'][0], mid), (t['R'][0], t['R'][1])]); c.dot(*t['R'])
    # face buttons, bracketed like the page's own
    fy = 860
    for letter, lines in (('X', ['아이템 줍기, 버리기', '라이드에 타기, 내리기']), ('A', ['결정, 각종 공격']),
                          ('B', ['취소, 점프']), ('Y', ['각종 공격'])):
        block(1424, fy, '버튼', lines, head_disc=letter)
        fy += 50 + len(lines) * lh + 14
    c.line([(1425, 880), (1405, 880), (1405, fy - 40), (1425, fy - 40)])
    c.line([(1405, t['A'][1]), (t['A'][0], t['A'][1])]); c.dot(*t['A'])
    # direction buttons
    c.text(217, 1306, '방향 버튼', hs, ORANGE)
    c.bullet(222, 1371); c.text(270, 1356, '◀▶', bs); c.text(270 + c.width('◀▶', bs) + 10, 1356, ': 아이템 슬롯 선택', bs)
    c.bullet(222, 1415); c.text(270 + c.width('◀', bs) / 2, 1400, '▼', bs)
    c.text(270 + c.width('◀▶', bs) + 10, 1400, ': 선택 중인 아이템 사용', bs)
    c.line([(290, 1300), (290, t['dpad'][1]), (t['dpad'][0], t['dpad'][1])]); c.dot(*t['dpad'])
    # sticks
    block(1258, 1346, '오른쪽 스틱', ['손가락 커서 이동', '메뉴 선택'])
    c.line([(1246, 1368), (t['rstick'][0], 1368), (t['rstick'][0], t['rstick'][1])]); c.dot(*t['rstick'])
    end, mid = block(430, 1540, '왼쪽 스틱', ['걸어서 이동', '메뉴 선택'])
    c.line([(end + 12, mid), (t['lstick'][0], mid), (t['lstick'][0], t['lstick'][1])]); c.dot(*t['lstick'])
    # the touch screen does what the touchpad did (handheld mode)
    block(900, 1480, '터치스크린 (휴대 모드)', ['손가락 커서 이동, 탭하면 선택'])
    # Y and A where the page had the square and the circle
    for bx0, by0, bx1, by1 in squares:
        s = max(bx1 - bx0, by1 - by0) + 6
        c.letter_disc(bx0 - 3, by0 - 3, 'Y', s, WHITE, stroke=3.5)
    for bx0, by0, bx1, by1 in circles:
        s = max(bx1 - bx0, by1 - by0) + 2
        c.letter_disc(bx0 - 1, by0 - 1, 'A', s, WHITE, stroke=3.5)

    out.alpha_composite(c.result())
    result = np.asarray(out).copy()
    result[..., 3] = rgba[..., 3]
    changed = np.any(result != rgba, axis=2)
    Image.fromarray(result).save(a.out)
    np.save(Path(a.out).with_suffix('.changed.npy'), changed)
    Image.fromarray(result[..., :3]).resize((1920, 1080), Image.LANCZOS).save(Path(a.out).with_suffix('.preview.jpg'),
                                                                               quality=88)
    print(f'{a.out}: {changed.sum()} pixels changed')


if __name__ == '__main__':
    main()
