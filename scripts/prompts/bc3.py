#!/usr/bin/env python3
"""A small BC3 (DXT5) encoder (numpy): alpha as an 8-value ramp between the block's extremes, colour on the principal
axis of the block's visible pixels. encode_blocks(px) takes N x 16 x 4 uint8 RGBA and returns N * 16 bytes."""
import numpy as np


def _565(c):
    c = np.clip(np.rint(c), 0, 255).astype(np.int32)
    return (c[..., 0] >> 3) << 11 | (c[..., 1] >> 2) << 5 | (c[..., 2] >> 3)


def _unpack565(v):
    r = (v >> 11) & 31; g = (v >> 5) & 63; b = v & 31
    return np.stack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], -1).astype(np.float64)


def _alpha(a):
    a0, a1 = int(a.max()), int(a.min())
    out = bytearray(8)
    if a0 == a1:
        out[0] = out[1] = a0
        return bytes(out)
    out[0], out[1] = a0, a1
    ramp = np.array([a0, a1] + [((7 - i) * a0 + i * a1) / 7 for i in range(1, 7)])
    idx = np.abs(a[:, None].astype(np.float64) - ramp[None]).argmin(1)
    bits = 0
    for i, v in enumerate(idx):
        bits |= int(v) << (3 * i)
    out[2:8] = bits.to_bytes(6, 'little')
    return bytes(out)


def _colour(rgb, w):
    vis = rgb[w] if w.any() else rgb
    mean = vis.mean(0)
    if len(vis) > 1:
        cov = np.cov((vis - mean).T)
        axis = np.linalg.eigh(cov)[1][:, -1] if np.ptp(vis, 0).any() else np.array([1.0, 1.0, 1.0]) / np.sqrt(3)
    else:
        axis = np.array([1.0, 1.0, 1.0]) / np.sqrt(3)
    t = (vis - mean) @ axis
    e0, e1 = mean + axis * t.max(), mean + axis * t.min()
    c0, c1 = int(_565(e0)), int(_565(e1))
    if c0 < c1:
        c0, c1 = c1, c0
    if c0 == c1:
        idx = np.zeros(16, np.int64)
    else:
        p0, p1 = _unpack565(np.array(c0)), _unpack565(np.array(c1))
        pal = np.stack([p0, p1, (2 * p0 + p1) / 3, (p0 + 2 * p1) / 3])
        idx = ((rgb[:, None, :] - pal[None]) ** 2).sum(-1).argmin(1)
    bits = 0
    for i, v in enumerate(idx):
        bits |= int(v) << (2 * i)
    return c0.to_bytes(2, 'little') + c1.to_bytes(2, 'little') + bits.to_bytes(4, 'little')


def encode_blocks(px):
    out = bytearray()
    for blk in px:
        blk = blk.astype(np.float64)
        out += _alpha(blk[:, 3].astype(np.uint8))
        out += _colour(blk[:, :3], blk[:, 3] > 8)
    return bytes(out)
