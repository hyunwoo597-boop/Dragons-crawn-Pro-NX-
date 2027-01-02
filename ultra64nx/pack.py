# 바탕 NRO에 엔진과 게임 목록을 넣어 완성한다. 사용: pack.py 버전 바탕.nro|폴더 엔진폴더 출력 소스주소 [개인용.json]
# 게임, 패치, 키는 넣지 않는다. 개인용.json(본인이 가진 표지, 패치, 필터)은 저장소에 올리지 않고, 그것으로 만든 것도 나눠 주지 않는다
import base64, json, os, struct, sys
ver, base, eng, out, src = sys.argv[1:6]; here = os.path.dirname(os.path.abspath(__file__)); mine = json.load(open(sys.argv[6])) if len(sys.argv) > 6 else None
G = json.load(open(here + '/../nsptool/games.json')); A = json.load(open(here + '/alias.json')); F = {}; rd = lambda p: open(p, 'rb').read(); d64 = base64.b64decode
T = ['version=' + ver, 'source=' + src] + (['personal=1', 'filter=' + mine['fx'][0]] if mine else [])
if mine: F[mine['fx'][0]] = d64(mine['fx'][1])
for k, g in G.items():
    e = g['engine']; F[e + '.main'] = rd(f'{eng}/{e}/main'); F[e + '.npdm'] = rd(f'{eng}/{e}/main.npdm'); size = g['size'] if isinstance(g['size'], list) else [g['size']]
    T += [f'[{k}]', 'engine=' + e, 'title=' + g['title'], 'version=' + g['version'], 'tid=' + g['tid'], *(f'size={n}' for n in size), 'options=%d' % g['options'], 'alias=' + ','.join(A[k]['alias']), *('pad=' + '|'.join(p) for p in g['pad'])]
    tip = A[k].get('tip', g.get('tip')); T += ['tip=' + tip] if tip else []
    m = mine and mine['games'].get(k)
    if m and 'icon' in m: F[k + '.jpg'] = d64(m['icon']); T.append(f'cover={k}.jpg')
    if m and m.get('flags'): T.append('flags=%d' % m['flags'])
    if m and 'patch' in m:
        p = m['patch']; L = lambda v: v if isinstance(v, list) else [v]; T.append('patch.name=' + p['name'])
        for f in ('base', 'why'):
            if p.get(f): T.append(f'patch.{f}=' + p[f])
        for i, (d, to) in enumerate(zip(L(p['data']), L(p['to']))): F[f'{k}.p{i}'] = d64(d); T += [f'patch.file={k}.p{i}', f'patch.to={to}']
        if 'mark' in p: T.append('patch.mark=' + ','.join('%d:%d' % tuple(v) for v in p['mark']))
assert not any('\n' in l or '\r' in l for l in T); F['games.txt'] = ('\n'.join(T) + '\n').encode(); al = lambda v, a: (v + a - 1) // a * a
def romfs(files):      # 폴더 없이 뿌리에 파일만
    names = sorted(files); n = len(names); cnt = max(3, n)
    while n >= 3 and any(cnt % p == 0 for p in (2, 3, 5, 7, 11, 13, 17) if cnt > p): cnt += 1
    def h(s, par=0):
        v = par ^ 123456789
        for c in s: v = ((v >> 5 | v << 27) & 0xffffffff) ^ c
        return v
    data, at, ent, ep = bytearray(), {}, {}, 0
    for x in names: data += bytes(al(len(data), 16) - len(data)); at[x] = len(data); data += files[x]; ent[x] = ep; ep += 0x20 + al(len(x), 4)
    fh, ft = [0xffffffff] * cnt, bytearray()
    for i, x in enumerate(names): b = x.encode(); k = h(b) % cnt; ft += struct.pack('<IIQQII', 0, ent[names[i + 1]] if i + 1 < n else 0xffffffff, at[x], len(files[x]), fh[k], len(b)) + b.ljust(al(len(b), 4), b'\0'); fh[k] = ent[x]
    dh = [0xffffffff] * 3; dh[h(b'') % 3] = 0; dt = struct.pack('<6I', 0, 0xffffffff, 0xffffffff, ent[names[0]], 0xffffffff, 0); data += bytes(al(len(data), 4) - len(data)); tab = 0x200 + len(data)
    return struct.pack('<10Q', 0x50, tab, 12, tab + 12, 24, tab + 36, cnt * 4, tab + 36 + cnt * 4, len(ft), 0x200).ljust(0x200, b'\0') + data + struct.pack('<3I', *dh) + dt + struct.pack(f'<{cnt}I', *fh) + ft
if os.path.isdir(out):
    for k, v in F.items(): open(out + '/' + k, 'wb').write(v)
    print(len(F), '개', out); sys.exit()
n = rd(base); assert n[16:20] == b'NRO0'; size = struct.unpack_from('<I', n, 0x18)[0]; a = n[size:]; assert a[:4] == b'ASET'; io, il, no, nl = struct.unpack_from('<4Q', a, 8); icon, nacp = a[io:io + il], bytearray(a[no:no + nl]); assert il and nl == 0x4000
nacp[0x3060:0x3070] = ver.encode()[:15].ljust(16, b'\0'); R = romfs(F); ro = al(0x38 + il + nl, 16); head = struct.pack('<4sI6Q', b'ASET', 0, 0x38, il, 0x38 + il, nl, ro, len(R))
open(out, 'wb').write(n[:size] + (head + icon + bytes(nacp)).ljust(ro, b'\0') + R); print(os.path.basename(out), os.path.getsize(out) // 1024, 'KB')
