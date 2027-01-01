#!/bin/bash
# 리눅스 시험용 빌드: build_linux.sh 결과폴더 [코어 make 인자...]
set -e; cd "$(dirname "$0")/.."; O=$1; shift; mkdir -p $O; O=$(realpath $O)
make -C core -f ../tools/core.mk -j$(nproc) nx OUT=$O/libn64core.a platform=unix HAVE_PARALLEL_RDP=0 HAVE_PARALLEL_RSP=0 HAVE_THR_AL=0 LLE=0 "$@" > $O/core.log 2>&1 || { grep -m8 -i error $O/core.log; exit 1; }
cmake -S . -B $O/b -DCORE_LIB=$O/libn64core.a -DCMAKE_BUILD_TYPE=Release > /dev/null && cmake --build $O/b -j$(nproc) 2>&1 | grep -E "error|undefined" || true; cp $O/b/n64nsp $O/
