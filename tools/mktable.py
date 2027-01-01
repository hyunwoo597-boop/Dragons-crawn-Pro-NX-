#!/usr/bin/env python3
"""게임 분석 결과(함수·점프표)로 games/<이름>/live_table.cpp를 만든다. 주소와 되돌릴 수 없는 지문만 들어가고 게임 코드는 들어가지 않는다"""
import sys
def write(path,rom,banks,sysf,entry,masks=(),fixed=1):
    """banks: [이름, rom, ram, 크기, 끝(ram), [(시작,끝)], [(jr,표,개수)]]  sysf: {주소: 이름}  entry: (rom, ram, 크기)  fixed: 한 번 올라오면 바뀌지 않는 앞쪽 구역 수"""
    r=bytearray(rom)
    for m in masks: r[m]=0
    def csum(at,n):
        h=2166136261
        for c in r[at:at+n]: h=((h^c)*16777619)&0xffffffff
        v=(h^h>>16)&0xffff; return v or 1
    o=['// 자동 생성: 함수와 점프표의 주소 목록. 게임 코드는 들어 있지 않다.','#include "live.hpp"'];t=[]
    B=[('entry',entry[0],entry[1],entry[2],entry[1]+entry[2],[(entry[1],entry[1]+entry[2])],[])]+banks; seen=set()
    for nm,a,v,z,e,fn,jt in B:
        L=[]
        for s,x in fn:
            if s in sysf and nm!='entry': L.append((s,0,0)); seen.add(s)
            else: L.append((s,x-s,csum(a+s-v,x-s)))
        o.append('static const LiveFn f_%s[]={%s};'%(nm,','.join('{0x%X,0x%X,%d}'%x for x in L)))
        o.append('static const LiveJt j_%s[]={%s};'%(nm,','.join('{0x%X,0x%X,%d}'%x for x in jt) or '{0,0,0}'))
        t.append('{"%s",0x%X,0x%X,0x%X,0x%X,f_%s,%d,j_%s,%d},'%(nm,a,v,z,e,nm,len(L),nm,len(jt)))
    assert seen==set(sysf),[hex(x) for x in set(sysf)-seen]
    o+=['const LiveBank live_banks[]={']+t+['};','const size_t live_bank_count=%d;'%len(t)]
    o.append('const size_t live_fixed=%d;'%fixed)
    o.append('const uint32_t live_patched[]={%s};\nconst size_t live_patched_count=%d;'%(','.join(map(str,masks)) or '0',len(masks)))
    o.append('const LiveSys live_sys[]={%s};\nconst size_t live_sys_count=%d;'%(','.join('{0x%X,"%s"}'%x for x in sorted(sysf.items())),len(sysf)))
    open(path,'w').write('\n'.join(o)+'\n'); print(path,len(t),'구역',sum(len(b[5]) for b in B),'함수',sum(len(b[6]) for b in B),'점프표',len(sysf),'시스템 함수')
