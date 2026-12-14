#!/usr/bin/env python3
"""Extracts the RomFS of a Switch homebrew NRO (ASET section) into a folder.
Used by CI to take the runtime (main NSO, npdm, nx.ini, button patches) from the latest Switch installer release."""
import os, struct, sys

def main(nro_path, out_dir):
    d = open(nro_path, 'rb').read()
    assert d[0x10:0x14] == b'NRO0', 'not an NRO'
    nro_size = struct.unpack_from('<I', d, 0x18)[0]
    a = nro_size
    assert d[a:a + 4] == b'ASET', 'no asset section'
    romfs_off, romfs_size = struct.unpack_from('<QQ', d, a + 0x28)
    r = d[a + romfs_off:a + romfs_off + romfs_size]
    hdr = struct.unpack_from('<10Q', r, 0)
    dir_tab, file_tab, data_off = hdr[3], hdr[7], hdr[9]
    dir_meta = r[dir_tab:dir_tab + hdr[4]]
    file_meta = r[file_tab:file_tab + hdr[8]]
    count = 0

    def walk_files(off, path):
        nonlocal count
        while off != 0xFFFFFFFF:
            parent, sib, doff, dsize, _h, nlen = struct.unpack_from('<IIQQII', file_meta, off)
            name = file_meta[off + 0x20:off + 0x20 + nlen].decode()
            p = os.path.join(path, name)
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, 'wb') as f:
                f.write(r[data_off + doff:data_off + doff + dsize])
            count += 1
            off = sib

    def walk_dir(off, path):
        parent, sib, child, first_file, _h, nlen = struct.unpack_from('<IIIIII', dir_meta, off)
        name = dir_meta[off + 0x18:off + 0x18 + nlen].decode()
        here = os.path.join(path, name) if name else path
        os.makedirs(here, exist_ok=True)
        walk_files(first_file, here)
        c = child
        while c != 0xFFFFFFFF:
            walk_dir(c, here)
            c = struct.unpack_from('<I', dir_meta, c + 4)[0]

    walk_dir(0, out_dir)
    print(f'{count} files -> {out_dir}')

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
