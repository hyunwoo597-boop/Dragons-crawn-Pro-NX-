#!/usr/bin/env python3
"""N64 롬 분석 도구: 역어셈블, 함수·점프표 찾기, 아는 시스템 함수 모양으로 이름 붙이기"""
import struct,sys,re,os
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from mips import *
def jt(w): return 0x80000000|(w&0x3ffffff)<<2
def isbr(w): op=w>>26; return op in(1,4,5,6,7,20,21,22,23) or (op==17 and (w>>21&31)==8)
def mask(w):
    op=w>>26
    if op in(2,3): return w&0xfc000000
    if op==15: return w&0xffff0000
    if op in(9,13) or op>=32: return w&0xffff0000
    return w
class Bank:
    """text: [시작, 끝) 램 주소. data: 바이트 (롬에서 잘라낸 것이나 압축을 푼 것)"""
    def __init__(s,nm,rom,ram,data,text,bss=None):
        s.nm,s.rom,s.ram,s.data,s.size=nm,rom,ram,data,len(data)&~3; s.t0,s.tend=text if isinstance(text,tuple) else (ram,text); s.bss=bss or ram+s.size
        s.w=struct.unpack('>%dI'%(s.size//4),data[:s.size]); s.fn=[];s.jts=[];s.skip=[]   # skip: 코드 사이에 낀 데이터 [(시작, 끝)]
    def at(s,a): return s.w[(a-s.ram)>>2]
    def has(s,a): return s.ram<=a<s.ram+s.size
    def text(s,a): return s.t0<=a<s.tend
    def cstr(s,a): o=a-s.ram; return s.data[o:s.data.index(b'\0',o)]
    def callers(s,t): return [s.ram+4*i for i,w in enumerate(s.w) if w>>26 in(2,3) and jt(w)==t and s.text(s.ram+4*i)]
    def show(s,a,n):
        hi={}
        for i in range(n):
            x=a+4*i
            if not s.has(x): break
            w=s.at(x); op=w>>26; rs=w>>21&31; rt=w>>16&31; c=''
            if op==15: hi[rt]=(w&0xffff)<<16
            elif rs in hi and (op==9 or op>=32): c='   # %08x'%((hi[rs]+s16(w))&0xffffffff)
            elif op==13 and rs in hi: c='   # %08x'%(hi[rs]|w&0xffff)
            print('%08x  %s%s'%(x,dis(w,x),c))
            if op!=15 and op<48 and op not in(40,41,43) and rt in hi and op not in(0,1,2,3,4,5,6,7,20,21,22,23): hi.pop(rt)
def table(b,i0,jr):
    """jr 레지스터가 읽은 점프표 찾기 → (표 주소, 개수)"""
    r=b.at(jr)>>21&31; stage=0; lo=hi=cnt=None; breg=None; cand=()
    for k in range(1,60):
        a=jr-4*k
        if a<i0: break
        w=b.at(a); op=w>>26; rs=w>>21&31; rt=w>>16&31; rd=w>>11&31
        if stage==0 and op==35 and rt==r: lo=s16(w); breg=rs; stage=1
        elif stage==0 and op==0 and w&63 in(33,37) and rd==r and w: return None
        elif stage==1 and op==0 and w&63==33 and rd==breg: cand=(rs,rt); stage=2
        elif stage==2 and op==0 and w and w&63==0 and rd in cand: cand=tuple(x for x in cand if x!=rd) or (-1,)   # 번호 쪽
        elif stage==2 and op==15 and rt in cand: hi=(w&0xffff)<<16; stage=3
        elif stage==2 and op==9 and rt in cand and rs!=0 and rs!=29: lo+=s16(w)
        elif stage==3 and op in(10,11): cnt=w&0xffff; break
    if hi is None: return None
    if cnt is None:
        for k in range(1,60):
            a=jr-4*k
            if a<i0: break
            w=b.at(a)
            if w>>26 in(10,11): cnt=w&0xffff; break
    return (hi+lo)&0xffffffff,cnt
def konst(b,i0,a,r):
    """a 앞에서 r에 들어간 상수 주소 (lui + addiu). r를 4씩 늘리는 명령은 지나친다"""
    lo=0; got=False
    while a>i0:
        a-=4; w=b.at(a); op=w>>26; rs=w>>21&31; rt=w>>16&31; rd=w>>11&31
        if op==15 and rt==r: return ((w&0xffff)<<16)+lo&0xffffffff
        if op in(9,13) and rt==r:
            if rs==r and op==9 and -64<s16(w)<64: continue
            if rs in(0,29): return None
            lo+=s16(w) if op==9 else w&0xffff; r=rs; got=True
        elif op==0 and w and rd==r and w&63 not in(8,24,25,26,27):
            if w&63 in(33,37) and (rt==0 or rs==0): r=rs or rt; continue     # move
            return None
        elif (op in range(8,15) or 32<=op<40) and rt==r: return None
    return None
def table2(b,i0,jr):
    """반복문 안에서 표를 훑는 꼴: lw v,0(s) / lw v,0(i+s)의 밑주소가 함수 앞쪽에서 정해진다"""
    r=b.at(jr)>>21&31
    for k in range(1,12):
        w=b.at(jr-4*k); op=w>>26
        if op==35 and (w>>16&31)==r:
            a=jr-4*k; br=w>>21&31; lo=s16(w); x=konst(b,i0,a,br)
            if x is None:
                for j in range(1,8):
                    q=b.at(a-4*j)
                    if q>>26==0 and q&63==33 and (q>>11&31)==br: x=konst(b,i0,a-4*j,q>>21&31) or konst(b,i0,a-4*j,q>>16&31); break
            return None if x is None else ((x+lo)&0xffffffff,None)
    return None
def split(b,ptrs,find=None):
    """find(addr): 다른 구역에 있는 점프표를 읽을 때 그 구역을 돌려준다"""
    st=[];jts=[];weird=[]; a=b.t0
    def pad(a):
        while a<b.tend:
            k=next((y for x,y in b.skip if x<=a<y),None)
            if k: a=k
            elif b.at(a)==0: a+=4
            else: break
        return a
    a=pad(a)
    while a<b.tend:
        s=a; far=a; end=None; lim=min([x for x,_ in b.skip if x>a],default=b.tend)
        while a<b.tend:
            if a>=lim: end=a; break
            w=b.at(a); op=w>>26
            if a>s and a in ptrs and a>far: end=a; break
            if not valid(w): weird.append((a,w))
            if isbr(w):
                t=a+4+s16(w)*4
                if b.text(t) and t>far and t not in ptrs: far=t
                if op==4 and not w>>16&0x3ff and t<=a and a+4>=far: end=a+8; break
            elif op==2:
                t=jt(w)
                if s<=t<=a and a+4>=far: end=a+8; break
                if a<t<a+0x8000 and t<b.tend and t not in ptrs: far=max(far,t)
                elif a+4>=far: end=a+8; break
            elif op==0 and w&63==8:
                if w>>21&31!=31:
                    t=table(b,s,a) or table2(b,s,a); tg=[]; n=0; base=cnt=0
                    if t:
                        base,cnt=t; src=b if b.has(base) else (find(base) if find else None)
                        if src:
                            if cnt is None:      # 표의 끝에서 거꾸로 훑거나 첫 칸이 비어 있는 꼴: 이어진 칸을 앞뒤로 모은다
                                ok=lambda q: src.has(q) and b.text(src.at(q)) and not src.at(q)&3 and s<=src.at(q)<s+0x8000
                                if not ok(base) and ok(base-4): base-=4
                                while ok(base-4): base-=4
                            while (cnt is None or n<cnt) and src.has(base+4*n):
                                x=src.at(base+4*n)
                                if not b.text(x) or x&3: break
                                tg.append(x); n+=1
                    jts.append((a,base,n,cnt,s))
                    if tg: far=max(far,max(tg))
                    if not t and a+4>=far: end=a+8; break
                elif a+4>=far: end=a+8; break
            a+=4
        if end is None: end=b.tend
        st.append((s,min(end,b.tend))); a=pad(end)
    return st,jts,weird
def starts(b,x):
    """x 바로 앞에서 함수가 끝나는가 (다른 구역에서 부른 주소가 정말 이 구역의 함수인지 가린다)"""
    a=x-4
    while a>=b.t0 and b.at(a)==0: a-=4
    if a<b.t0: return True
    return any(b.t0<=q and b.at(q)==0x03e00008 for q in (a,a-4)) or any(x==hi for _,hi in b.skip)
def analyze(banks,groups=None):
    """groups(b): b의 함수를 부를 수 있는 구역들"""
    for b in banks: b.jal=set(jt(b.at(a)) for a in range(b.t0,b.tend,4) if b.at(a)>>26==3)
    for b in banks:
        src=groups(b) if groups else banks
        b.p=set(x for q in src for x in q.jal if b.text(x) and (q is b or starts(b,x)))
        b.fn,b.jts,b.weird=split(b,b.p)
        S=set(a for a,_ in b.fn); miss=[x for x in b.p if x not in S]; bad=[x for x in b.jts if not x[2]]; inc=[x for x in b.jts if x[2] and x[3] is not None and x[2]!=x[3]]
        print('%-6s rom %07x ram %08x text %08x-%08x 함수 %4d 점프표 %3d (실패 %d 개수다름 %d) 놓친 호출 %d 이상한 명령 %d'%(b.nm,b.rom,b.ram,b.t0,b.tend,len(b.fn),len(b.jts),len(bad),len(inc),len(miss),len(b.weird)))
        if bad: print('   실패',[(hex(x[0]),hex(x[4])) for x in bad][:12])
        if inc: print('   다름',[(hex(x[0]),hex(x[1]),x[2],x[3]) for x in inc][:12])
        if miss: print('   놓침',[hex(x) for x in sorted(miss)][:12])
        if b.weird: print('   이상',[(hex(a),hex(w)) for a,w in b.weird][:12])
    return banks
def known(table,rom,main='main'):
    """이미 만든 게임의 live_table.cpp와 롬에서 시스템 함수 모양을 꺼낸다 → [(이름, [가린 명령])]. 이름 없는 라이브러리 함수는 주소로 부른다"""
    t=open(table).read(); d=open(rom,'rb').read()
    fm=[(int(a,16),int(b,16)) for a,b in re.findall(r'\{0x(\w+),0x(\w+),\d+\}',re.search(r'f_%s\[\]=\{(.*?)\};'%main,t,re.S)[1])]
    m=re.search(r'\{"%s",0x(\w+),0x(\w+),0x(\w+)'%main,t); o,ram,size=[int(x,16) for x in m.groups()]
    sysn={int(a,16):n for a,n in re.findall(r'\{0x(\w+),"(\w+)"\}',t)}; A=sorted(a for a,_ in fm); R=[]; lo=min(a for a,n in sysn.items() if n=='osSetIntMask_recomp')-0x3000
    for k,a in enumerate(A):
        if a<lo: continue
        e=A[k+1] if k+1<len(A) else ram+size; w=list(words(d,o+a-ram,(e-a)//4))
        while w and w[-1]==0: w.pop()
        if len(w)>=4: R.append((sysn.get(a,'lib_%08x'%a),[mask(x) for x in w],w))
    return R
def name(b,libs):
    """b 안에서 아는 함수와 모양이 같은 곳 → {주소: [(이름, 길이, 비슷한 정도)]}"""
    MW=[mask(w) for w in b.w]; ix={}
    for i in range(len(MW)-3): ix.setdefault(tuple(MW[i:i+4]),[]).append(i)
    R={}
    for n,m,w in libs:
        for i in ix.get(tuple(m[:4]),[]):
            if MW[i:i+len(m)]==m: R.setdefault(b.ram+4*i,[]).append((n,len(m),round(sum(x==y for x,y in zip(b.w[i:i+len(m)],w))/len(m),2)))
    return R
