# ares의 게임 목록(ISC)과 mupen64plus.ini에서 게임 번호별 세이브 종류·컨트롤러팩·속도 값을 뽑아 src/games.inc를 만든다.
# 한글 패치처럼 내용이 바뀐 롬은 mupen64plus.ini의 확인값으로 찾을 수 없어서 게임 번호로 찾는다.
import re,sys
ares=open(sys.argv[1]).read(); ini=open(sys.argv[2],errors='replace').read()
norm=lambda s: re.sub(r'[^a-z0-9]','',re.sub(r"\b(the|a)\b",' ',re.sub(r'\(.*?\)','',s).lower()))
opt={}
for b in re.split(r'\n(?=\[)',ini):
    e=dict(l.split('=',1) for l in b.split('\n')[1:] if '=' in l); n=e.get('GoodName')
    if not n: continue
    for k in ('CountPerOp','SiDmaDuration','DisableExtraMem'):
        if k in e: opt.setdefault(norm(n),{}).setdefault(k,e[k])
used=set(); out={}
for l in ares.split('\n'):
    m=re.match(r'\s*if\(id == "(\w{3})"\)\s*\{(.*?)\}\s*(?://(.*))?$',l)
    if not m: continue
    i,body,t=m[1],m[2],m[3] or ''; s=0
    e=re.search(r'eeprom = (\w+)',body); 
    if e: s=1 if e[1]=='512' else 2
    if 'sram' in body: s=3
    if 'flash =' in body: s=4
    f=('cpak' in body)|('rpak' in body)<<1|('tpak' in body)<<2
    names=[norm(x) for x in re.split(r'\[|\]|/',t) if norm(x)]; o={}
    for n in names:
        if n in opt: o=opt[n]; used.add(n); break
    if i in out and out[i][0]: continue
    out[i]=(s,f,int(o.get('CountPerOp',0)),int(o.get('SiDmaDuration',0)),int(o.get('DisableExtraMem',0)),t.strip())
for i,c in {'NMD':1,'NFL':1,'N2M':1,'N9M':1,'NTW':1,'NSI':1,'NUM':1,'NUT':1,'NYK':1}.items(): out[i]=out[i][:2]+(c,)+out[i][3:]   # ini와 이름이 달라 못 이은 것
print('// 자동 생성 (tools/mkgames.py). 세이브 종류: 0 없음, 1 EEPROM 4K, 2 EEPROM 16K, 3 SRAM, 4 플래시. 팩: 1 메모리, 2 진동, 4 트랜스퍼. 자료: ares (ISC), mupen64plus.ini')
for i,(s,f,c,d,x,t) in sorted(out.items()): print('{"%s",%d,%d,%d,%d,%d},   // %s'%(i,s,f,c,d,x,t))
print('남은 속도 값:',sorted(set(opt)-used),file=sys.stderr); print(len(out),file=sys.stderr)
