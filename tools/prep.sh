#!/bin/bash
# 에뮬레이터 코어(mupen64plus-libretro-nx)를 정해 둔 판으로 받아 고친다
set -e; cd "$(dirname "$0")/.."; C=8623e490a8773fcb6c10f424cebbdb0ac44e88ea
[ -d core ] || { git init -q core; git -C core fetch -q --depth 1 https://github.com/libretro/mupen64plus-libretro-nx $C; git -C core checkout -q FETCH_HEAD; git -C core apply ../patches/core.patch; }
