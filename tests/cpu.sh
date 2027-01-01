#!/bin/bash
# 공개 CPU 시험 롬(PeterLemon/N64)을 돌려 화면의 PASS(초록)·FAIL(빨강 글 상자) 칸을 센다. cpu.sh 실행파일 롬폴더 [이름조각]
# 결과 한 줄: 롬 초록점 빨강점 화면값
B=$(realpath $1); R=$(realpath $2); W=$(mktemp -d); cd $W; export OB_W=640 OB_H=480
one() { n=$(basename $1 .N64); mkdir -p $W/$n/{save,cache,shots}; cd $W/$n; printf 'w %d\nc s\nq\n' ${MS:-2500} > ctl; printf 'res=480\n%s\n' "$X" > config.txt; ROM=$1 OB_CTL=ctl timeout 40 $B > log.txt 2>&1; e=$?; [ $e = 0 ] || tail -n 2 log.txt | sed "s/^/# $n: /" >&2
  python3 - $n $e <<'P'
import sys,zlib
n,e=sys.argv[1:3]
try:
    d=open('shots/s.ppm','rb').read(); p=d[d.index(b'255\n')+4:]; g=r=0
    for i in range(0,len(p),12): a,b,c=p[i],p[i+1],p[i+2]; g+=b>100 and a<60 and c<60; r+=a>200 and b<60 and c<60
    print(n,g,r,'%08x'%zlib.crc32(p))
except Exception as x: print(n,'실패',e,x)
P
}
export -f one; export B W X MS; find $R -name "*.N64" | grep -E "${3:-.}" | sort | xargs -P ${JOBS:-$(nproc)} -I{} bash -c 'one {}' | sort
