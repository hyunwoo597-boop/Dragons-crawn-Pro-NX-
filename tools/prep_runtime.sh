#!/bin/bash
# 공개 저장소에서 런타임을 받아 스위치용으로 만든다. 게임 데이터는 쓰지 않는다.
set -e
H=$(cd "$(dirname "$0")/.." && pwd); mkdir -p "$H/deps"; cd "$H/deps"
[ -d ob64us ] || { git init -q ob64us; git -C ob64us fetch -q --depth 1 https://github.com/lfarroco/ogre-battle-64-recomp.git 0bf0c90f743805f729ec16120676c98305c52e00; git -C ob64us checkout -q FETCH_HEAD; }
[ -d dk64nx ] || { git init -q dk64nx; git -C dk64nx fetch -q --depth 1 https://github.com/Trinalord777/DK64Recomp-NX.git c8d12fe20ff1ab2f1136948b36f0a9a197feb3a9; git -C dk64nx checkout -q FETCH_HEAD; }
[ -d gliden64 ] || { git init -q gliden64; git -C gliden64 fetch -q --depth 1 https://github.com/gonetz/GLideN64.git 41c7ba273a6c9afb43c0574cf3cf5d139182d070; git -C gliden64 checkout -q FETCH_HEAD
  cp "$H/src/Revision.h" gliden64/src/; sed -i 's/defined(__unix__)/defined(__unix__) || defined(__SWITCH__)/' gliden64/src/Graphics/OpenGLContext/ThreadedOpenGl/atomicops.h; }
if [ ! -d runtime ]; then
  git clone -q https://github.com/N64Recomp/N64ModernRuntime.git runtime.tmp; git -C runtime.tmp checkout -q 589bbf0; git -C runtime.tmp submodule update -q --init --recursive
  git -C runtime.tmp apply ../ob64us/patches/n64modernruntime-ob64.patch; git -C runtime.tmp/N64Recomp apply ../../ob64us/patches/n64modernruntime-n64recomp.patch
  python3 "$H/tools/fixup.py" runtime.tmp addr
  (cd runtime.tmp && patch -p1 -s --no-backup-if-mismatch < ../dk64nx/switch/patches/n64modernruntime.patch || true)
  find runtime.tmp -name '*.rej' -o -name '*.orig' | xargs -r rm -f
  python3 "$H/tools/fixup.py" runtime.tmp nx; python3 "$H/tools/fixup_game.py" runtime.tmp; mv runtime.tmp runtime
fi
python3 "$H/tools/fixup_gl.py" gliden64/src
