#!/bin/bash
# 변환기 시험 만들기 (x86-64, ARM64 리눅스). 게임 데이터는 쓰지 않는다
cd "$(dirname "$0")/.."; T=deps/runtime; R=$T/N64Recomp; O=${1:-/tmp/live_test}; [ "$(uname -m)" = x86_64 ] && M=-msse4.1
gcc -O2 -w -c -DSLJIT_CONFIG_AUTO=1 -I$R/lib/sljit/sljit_src $R/lib/sljit/sljit_src/sljitLir.c -o $O.sljit.o || exit 1
F="-std=c++20 -O2 -w $M -ffp-contract=off -fno-strict-aliasing -DLIVE_TEST -Isrc -I$R/include -I$R/lib/sljit/sljit_src -I$T/librecomp/include -I$T/ultramodern/include -I$T/thirdparty -I$T/thirdparty/sse2neon"
g++ $F tests/live_test.cpp src/live.cpp src/live_table.cpp $O.sljit.o -lpthread -o $O && g++ $F tests/rsp_test.cpp src/rsp_live.cpp $O.sljit.o -o $O.rsp
