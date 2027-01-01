#!/bin/bash
# 변환기 시험 만들기 (x86-64, ARM64 리눅스). 게임 데이터는 쓰지 않는다
cd "$(dirname "$0")/.."; T=deps/runtime; R=$T/N64Recomp; O=${1:-/tmp/live_test}; [ "$(uname -m)" = x86_64 ] && M=-msse4.1
X=; Y=; [ "$2" = dual ] && X="-DSLJIT_HAVE_CONFIG_PRE=1 -Iswitch/sljit" && Y="-DTEST_DUAL tests/dual_alloc.cpp"     # dual: 쓰는 주소와 실행 주소를 따로 둔 메모리로
gcc -O2 -w -c $X -DSLJIT_CONFIG_AUTO=1 -I$R/lib/sljit/sljit_src $R/lib/sljit/sljit_src/sljitLir.c -o $O.sljit.o || exit 1
F="-std=c++20 -O2 -w $M $X -ffp-contract=off -fno-strict-aliasing -DLIVE_TEST -Isrc -I$R/include -I$R/lib/sljit/sljit_src -I$T/librecomp/include -I$T/ultramodern/include -I$T/thirdparty -I$T/thirdparty/sse2neon"
g++ $F tests/live_test.cpp $Y src/live.cpp games/eva/live_table.cpp tests/stub.cpp $O.sljit.o -lpthread -o $O && g++ $F tests/rsp_test.cpp $Y src/rsp_live.cpp tests/stub.cpp $O.sljit.o -o $O.rsp
