"""Builds a synthetic fake PKG (fPKG) for testing the PKG readers. Test-only."""
import hashlib, hmac, os, struct, sys, zlib
sys.path.insert(0, '/home/claude/porter/scripts')
import pkg_keys
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

def rsa_enc(m, n):
    k = 256
    ps = bytes((b % 255) + 1 for b in os.urandom(k - 3 - len(m)))
    em = b'\0\2' + ps + b'\0' + m
    return pow(int.from_bytes(em, 'big'), 65537, n).to_bytes(k, 'big')

BS = 0x10000
def build(files, out):
    # inner PFS: block0 header, block1 inodes, then dirs/files
    blocks = [None]  # placeholder for header
    inodes = []
    def add_inode(mode, size, data_blocks):
        loc = len(blocks); blocks.extend(data_blocks)
        inodes.append(dict(mode=mode, size=size, blocks=len(data_blocks), loc=loc)); return len(inodes) - 1
    blocks.append(None)  # inode block (index 1)
    inodes.append(dict(mode=0, size=0, blocks=0, loc=0))  # ino 0 unused (d_ino 0 terminates dirents)
    def dirent(ino, typ, name):
        nb = name.encode(); es = (16 + len(nb) + 1 + 7) & ~7
        return struct.pack('<iiii', ino, typ, len(nb), es) + nb + b'\0' * (es - 16 - len(nb))
    tree = {}
    for rel, data in files.items():
        parts = rel.split('/'); t = tree
        for p in parts[:-1]: t = t.setdefault(p, {})
        t[parts[-1]] = data
    def make_dir(t):
        ents = []
        for name in sorted(t):
            v = t[name]
            if isinstance(v, dict):
                ino = make_dir(v); ents.append(dirent(ino, 3, name))
            else:
                chunks = [v[i:i + BS].ljust(BS, b'\0') for i in range(0, len(v), BS)] or [b'\0' * BS]
                ino = add_inode(0x8000, len(v), chunks); ents.append(dirent(ino, 2, name))
        body = dirent(0, 4, '.')[:0] + b''.join(ents)
        body = body.ljust(BS, b'\0')
        return add_inode(0x4000, BS, [body])
    uroot = make_dir(tree)
    sr = add_inode(0x4000, BS, [dirent(uroot, 3, 'uroot').ljust(BS, b'\0')])
    ib = bytearray(BS)
    for i, n in enumerate(inodes):
        if i == 0: continue
        p = (i - 1) * 0xA8
        struct.pack_into('<HHIq', ib, p, n['mode'] or 1, 1, 0, n['size'])
        struct.pack_into('<II', ib, p + 0x60, n['blocks'], n['loc'])
    # the reader indexes inodes from 0, so shift: store inode i at slot i (slot 0 = dummy with mode 1)
    ib = bytearray(BS)
    for i, n in enumerate(inodes):
        p = i * 0xA8
        struct.pack_into('<HHIq', ib, p, n['mode'] or 1, 1, 0, n['size'])
        struct.pack_into('<II', ib, p + 0x60, n['blocks'], n['loc'])
    blocks[1] = bytes(ib)
    hdr = bytearray(BS)
    struct.pack_into('<H', hdr, 0x1C, 0); struct.pack_into('<i', hdr, 0x20, BS)
    struct.pack_into('<q', hdr, 0x30, len(inodes)); struct.pack_into('<q', hdr, 0x40, 1); struct.pack_into('<q', hdr, 0x48, sr)
    blocks[0] = bytes(hdr)
    # PFSC
    comp = []
    for i, b in enumerate(blocks):
        z = zlib.compress(b, 6)
        comp.append(b if (len(z) >= BS or i % 7 == 3) else z)
    nb = len(blocks); off_tab = 0x30; data0 = (off_tab + (nb + 1) * 8 + 15) & ~15
    smap = [data0]; body = bytearray()
    for c in comp: body += c; smap.append(data0 + len(body))
    pfsc = bytearray(b'PFSC' + struct.pack('<iiiqqQq', 0, 0, 0, BS, off_tab, data0, nb * BS))
    pfsc += b'\0' * (off_tab - len(pfsc)) + struct.pack('<%dQ' % (nb + 1), *smap)
    pfsc += b'\0' * (data0 - len(pfsc)) + body
    pfsc_off = 0x30000
    image = bytearray(pfsc_off) + pfsc
    image += b'\0' * ((-len(image)) % 0x1000)
    seed = os.urandom(16); image[0x370:0x380] = seed
    ekpfs = os.urandom(32); dk3 = os.urandom(32)
    d = hmac.new(ekpfs, struct.pack('<I', 1) + seed, hashlib.sha256).digest()
    tweak, data_key = d[:16], d[16:32]
    for s in range(0x20000 // 0x1000, len(image) // 0x1000):
        e = Cipher(algorithms.AES(data_key + tweak), modes.XTS(s.to_bytes(16, 'little'))).encryptor()
        image[s * 0x1000:(s + 1) * 0x1000] = e.update(bytes(image[s * 0x1000:(s + 1) * 0x1000]))
    # entries
    sfo = files_sfo
    ents = [(0x10, None, 0), (0x20, None, 3 << 12), (0x1000, sfo, 0)]
    table_off = 0x2000; count = len(ents)
    data_off = table_off + count * 32
    data_off = (data_off + 15) & ~15
    raw_entries = []; blobs = []
    cur = data_off
    sizes = {0x10: 2048, 0x20: 256, 0x1000: len(sfo)}
    for eid, _, f2 in ents:
        raw_entries.append([eid, 0, 0, f2, cur, sizes[eid]]); cur = (cur + sizes[eid] + 15) & ~15
    def raw(e): return struct.pack('>IIIIII', *e) + b'\0' * 8
    ek = bytearray(2048); ek[1024:1280] = rsa_enc(dk3, pkg_keys.PKGDERIVEDKEY3KEYSET_N)
    ik_entry = raw(raw_entries[1]); ivkey = hashlib.sha256(ik_entry + dk3).digest()
    enc = Cipher(algorithms.AES(ivkey[16:32]), modes.CBC(ivkey[:16])).encryptor()
    imgkey = enc.update(rsa_enc(ekpfs, pkg_keys.FAKEKEYSET_N)) + enc.finalize()
    payload = {0x10: bytes(ek), 0x20: imgkey, 0x1000: sfo}
    pfs_offset = (cur + 0xFFFF) & ~0xFFFF
    h = bytearray(0x1000)
    struct.pack_into('>I', h, 0, 0x7F434E54); struct.pack_into('>I', h, 0x10, count); struct.pack_into('>I', h, 0x18, table_off)
    h[0x40:0x64] = b'UP0000-CUSA99999_00-PS4NXTESTGAME000'[:0x24]
    struct.pack_into('>QQ', h, 0x410, pfs_offset, len(image))
    out_b = bytearray(pfs_offset + len(image)); out_b[:0x1000] = h
    for i, e in enumerate(raw_entries):
        out_b[table_off + i * 32:table_off + (i + 1) * 32] = raw(e)
        out_b[e[4]:e[4] + e[5]] = payload[e[0]]
    out_b[pfs_offset:] = image
    open(out, 'wb').write(out_b)

def sfo_bytes(kv):
    keys = b''; vals = b''; idx = b''
    for k, v in kv:
        if isinstance(v, int): fmt, raw = 0x404, struct.pack('<I', v)
        else: fmt, raw = 0x204, v.encode() + b'\0'
        raw_al = raw.ljust((len(raw) + 3) & ~3, b'\0')
        idx += struct.pack('<HHIII', len(keys), fmt, len(raw), len(raw_al), len(vals))
        keys += k.encode() + b'\0'; vals += raw_al
    kt = 20 + len(idx); keys = keys.ljust((len(keys) + 3) & ~3, b'\0'); vt = kt + len(keys)
    return b'\0PSF' + struct.pack('<IIII', 0x101, kt, vt, len(kv)) + idx + keys + vals

g = '/tmp/g'
files = {}
for rel in ('eboot.bin', 'sce_module/libc.prx', 'sce_module/libSceFios2.prx', 'sce_module/libSceNpToolkit2.prx', 'sce_sys/icon0.dds', 'sce_sys/param.sfo'):
    files[rel] = open(os.path.join(g, rel), 'rb').read()
files['data/random.bin'] = os.urandom(200000) + b'A' * 300000
files['data/sub/empty.txt'] = b''
files_sfo = sfo_bytes([('TITLE', 'PS4NX Test'), ('TITLE_ID', 'CUSA99999'), ('APP_VER', '01.00'), ('CATEGORY', 'gd'), ('VERSION', '01.00')])
files['sce_sys/param.sfo'] = files_sfo
build(files, sys.argv[1])
import json; json.dump({k: hashlib.sha256(v).hexdigest() for k, v in files.items()}, open(sys.argv[1] + '.json', 'w'))
print('ok')
