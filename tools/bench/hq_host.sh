#!/usr/bin/env bash
# 고품질 엔진을 이 컴퓨터용으로 빌드하고 모델을 받는다. hq_host.sh <talker 이름> [CMake 옵션]
set -euo pipefail
M=$1; shift
H=https://huggingface.co/Serveurperso/Qwen3-TTS-GGUF/resolve/main
curl -fsSL --retry 3 -o "$M.gguf" "$H/$M.gguf"; curl -fsSL --retry 3 -o tok.gguf "$H/qwen-tokenizer-12hz-Q8_0.gguf"
sha256sum ./*.gguf | sed 's/^/OUT /'; stat -c 'OUT %n %s' ./*.gguf
git init -q l; git -C l fetch -q --depth 1 https://github.com/ServeurpersoCom/qwentts.cpp.git f7e9ad57e01b2fb6a3f55785d683e09a19cc0153; git -C l checkout -q FETCH_HEAD; git -C l submodule update -q --init --depth 1 ggml
git -C l apply "$PWD/tools/qwentts_phone.patch"; git -C l/ggml apply "$PWD/tools/qwentts_ggml_phone.patch"
cmake -S app/src/main/cpp/hq -B h -G Ninja -DCMAKE_BUILD_TYPE=Release -DHQ_NAME=vchq -DQWEN_SRC="$PWD/l" "$@" > c.log 2>&1 || { tail c.log; exit 1; }
cmake --build h --target vchq > b.log 2>&1 || { tail -30 b.log; exit 1; }
mkdir -p o; javac -encoding UTF-8 -d o app/src/main/java/kr/voicecloneai/HqNative.java app/src/main/java/kr/voicecloneai/core/*.java tools/bench/EmoTool.java
