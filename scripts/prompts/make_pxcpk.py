#!/usr/bin/env python3
"""PS4NX: the installer's form of a CPK block patch (PXCPK1), so the Switch installer can apply Controller-prompt
patches while it streams the game into an NSP, without the archive ever being rewritten on the SD card.

    make_pxcpk.py out.pxcpk original.cpk patched.cpk patch.dcpx

`patched.cpk` is `original.cpk` after `patch_cpk.py apply` (one entry). Stored: the archive size, the 16-byte runs
that change in the header and the table of contents (with CRC32s of each region before and after), where the
original entry is, where the patched copy is appended, and the DCPX runs for the entry. No game data is stored.
All integers little-endian.
"""
import struct
import sys
import zlib
from pathlib import Path

import cpk as cpklib
from patch_cpk import read_dcpx


def runs_of(a, b):
    assert len(a) == len(b)
    out = []
    for i in range(0, len(a), 16):
        if a[i:i + 16] != b[i:i + 16]:
            chunk = b[i:i + 16]
            out.append((i, chunk + bytes(16 - len(chunk))))
    return out


def main():
    out, orig_p, new_p, dcpx_p = sys.argv[1:5]
    orig = cpklib.Cpk(orig_p)
    new = cpklib.Cpk(new_p)
    orig_size = Path(orig_p).stat().st_size if not Path(orig_p).with_name(Path(orig_p).name + '.undo').exists() else None
    targets = read_dcpx(dcpx_p)
    assert len(targets) == 1
    t = next(iter(targets.values()))
    e0 = next(x for x in orig.entries if x['path'].lower() == t['name'].lower())
    e1 = next(x for x in new.entries if x['path'].lower() == t['name'].lower())
    regions = []
    fo, fn = orig.f, new.f
    for pos, ln in ((16, len(orig.header.raw)), (orig.toc_offset + 16, len(orig.toc.raw))):
        fo.seek(pos); a = fo.read(ln)
        fn.seek(pos); b = fn.read(ln)
        regions.append((pos, ln, zlib.crc32(a), zlib.crc32(b), runs_of(a, b)))
    buf = bytearray(b'PXCPK1\0\0')
    name = Path(orig_p).name.encode()  # the archive's own spelling (a romfs is case-sensitive)
    buf += struct.pack('<H', len(name)) + name
    buf += struct.pack('<Q', int(sys.argv[5]) if len(sys.argv) > 5 else orig_size)
    buf += struct.pack('<I', len(regions))
    for pos, ln, c0, c1, runs in regions:
        buf += struct.pack('<QIIII', pos, ln, c0, c1, len(runs))
        for off, data in runs:
            buf += struct.pack('<I', off) + data
    buf += struct.pack('<QII', e0['offset'], e0['size'], e0['extract_size'])
    buf += struct.pack('<Q', e1['offset'])
    buf += struct.pack('<IIII', t['size'], t['sha_orig'], t['sha_new'], len(t['runs']))
    for off, data in t['runs']:
        buf += struct.pack('<I', off) + data
    Path(out).write_bytes(buf)
    print(f'{out}: {len(buf)} bytes; regions {[len(r[4]) for r in regions]} runs; entry at {e0["offset"]:#x} -> {e1["offset"]:#x}')


if __name__ == '__main__':
    main()
