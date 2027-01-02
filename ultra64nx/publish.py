# 온라인 업데이트 자리에 올릴 파일 만들기. 사용: publish.py 앱버전 바탕.nro 엔진폴더 출력폴더   (출력폴더를 ultra64nx-update 가지에 올린다)
# 엔진(GPL-3.0)과 주소 목록만 올린다. 롬, 한글 패치, 표지, 키는 올리지 않는다
import hashlib, os, re, struct, sys
import catalog
ver, base, eng, out = sys.argv[1:5]; os.makedirs(out + '/f', exist_ok=True); G, A = catalog.games(); rd = lambda p: open(p, 'rb').read(); keep = set()
def put(name, d): assert re.fullmatch(r'[A-Za-z0-9_][A-Za-z0-9._-]*', name); h = hashlib.sha256(d).hexdigest(); i = name.rfind('.'); n = f'{name[:i]}-{h[:8]}{name[i:]}'; open(f'{out}/f/{n}', 'wb').write(d); keep.add(n); return f'{n}|{len(d)}|{h}'       # 이름에 내용의 지문이 들어가서 전의 파일과 섞이지 않는다
n = rd(base); size = struct.unpack_from('<I', n, 0x18)[0]; no = struct.unpack_from('<Q', n, size + 0x18)[0]; assert n[16:20] == b'NRO0' and n[size + no + 0x3060:size + no + 0x3070].rstrip(b'\0').decode() == ver, '앱 버전이 바탕과 다릅니다'
T = ['format=1', 'app=' + ver, 'app.file=' + put(f'Ultra64NX-{ver}.nro', n)]
for k, g in G.items():
    e, v = g['engine'], g['version']; L = catalog.lines(k, g, A[k]); L[1:1] = ['needs=' + A[k]['needs']] if 'needs' in A[k] else []; T += L + [f'file.main=' + put(f'{e}-{v}.main', rd(f'{eng}/{e}/main')), 'file.npdm=' + put(f'{e}-{v}.npdm', rd(f'{eng}/{e}/main.npdm'))]
open(out + '/index.txt', 'wb').write(catalog.text(T))
for f in os.listdir(out + '/f'):
    if f not in keep: os.remove(out + '/f/' + f)
print(len(keep), '개', sum(os.path.getsize(out + '/f/' + f) for f in keep) >> 20, 'MB')
