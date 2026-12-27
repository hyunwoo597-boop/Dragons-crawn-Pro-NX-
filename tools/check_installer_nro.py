#!/usr/bin/env python3
"""Reads a built PS4NX_installer.nro back: icon, name and version, and both runtimes in its romfs byte for byte."""
import struct
import sys
from pathlib import Path

root = Path(__file__).resolve().parent.parent
nro = Path(sys.argv[1]).read_bytes()
aset = struct.unpack_from('<I', nro, 0x18)[0]
assert nro[aset:aset + 4] == b'ASET'
icon, nacp, romfs = (struct.unpack_from('<QQ', nro, aset + 8 + 16 * i) for i in range(3))
assert nro[aset + icon[0]:aset + sum(icon)] == (root / 'installer/icon.jpg').read_bytes(), 'icon'
name = nro[aset + nacp[0]:][:0x200].split(b'\0', 1)[0].decode()
version = nro[aset + nacp[0] + 0x3060:][:16].split(b'\0', 1)[0].decode()
want = [l.split(':=')[1].strip() for l in (root / 'installer/Makefile').read_text().splitlines() if l.startswith('APP_VERSION')][0]
assert (name, version) == ('PS4NX', want), (name, version)
r = nro[aset + romfs[0]:aset + sum(romfs)]
h = struct.unpack_from('<10Q', r)
assert h[0] == 0x50
files = {}


def walk(d, path):
    _, _, child, first = struct.unpack_from('<4I', r, h[3] + d)
    while first != 0xffffffff:
        _, sibling, off, size, _, n = struct.unpack_from('<IIQQII', r, h[7] + first)
        files[path + r[h[7] + first + 32:][:n].decode()] = r[h[9] + off:h[9] + off + size]
        first = sibling
    while child != 0xffffffff:
        _, sibling, _, _, _, n = struct.unpack_from('<6I', r, h[3] + child)
        walk(child, path + r[h[3] + child + 24:][:n].decode() + '/')
        child = sibling


walk(0, '')
src = root / 'installer/romfs'
have = {p.relative_to(src).as_posix(): p for p in src.rglob('*') if p.is_file()}
assert set(files) == set(have), set(files) ^ set(have)
assert all(files[k] == p.read_bytes() for k, p in have.items())
for d in ('runtime', 'runtime_other'):
    assert files[d + '/main'][:4] == b'NSO0' and files[d + '/main.npdm'][:4] == b'META', d
    print(d, len(files[d + '/main']), files[d + '/version.txt'].decode().strip())
print(f'{sys.argv[1]}: {name} {version}, {len(files)} files, {len(nro)} bytes: OK')
