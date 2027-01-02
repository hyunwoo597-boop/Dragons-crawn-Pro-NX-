#!/usr/bin/env bash
# CosyVoice 3(cosyvoice.cpp)를 이 컴퓨터용으로 빌드하고 모델을 받는다
set -euo pipefail
git init -q c; git -C c fetch -q --depth 1 https://github.com/Lourdle/cosyvoice.cpp.git 5da64a2bddc0112e8d7c7e59f561f84f873a7856; git -C c checkout -q FETCH_HEAD; git -C c submodule update -q --init --depth 1
cmake -S c -B cb -G Ninja -DCMAKE_BUILD_TYPE=Release -DCOSYVOICE_NO_ICU=ON "$@" > cc.log 2>&1 || { tail -30 cc.log; exit 1; }
cmake --build cb --target cosyvoice-cli > cbb.log 2>&1 || { tail -40 cbb.log; exit 1; }
find cb -name 'cosyvoice-cli' -type f
H=https://huggingface.co
curl -fsSL --retry 3 -o cv.gguf $H/Lourdle/Fun-CosyVoice3-0.5B-2512-GGUF/resolve/main/CosyVoice3-2512_Q8_0.gguf
curl -fsSL --retry 3 -o st.onnx $H/FunAudioLLM/Fun-CosyVoice3-0.5B-2512/resolve/main/speech_tokenizer_v3.onnx
curl -fsSL --retry 3 -o cp.onnx $H/FunAudioLLM/Fun-CosyVoice3-0.5B-2512/resolve/main/campplus.onnx
sha256sum cv.gguf st.onnx cp.onnx | sed 's/^/OUT /'
