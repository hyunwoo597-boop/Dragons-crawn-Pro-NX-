#!/usr/bin/env bash
# CosyVoice 3(cosyvoice.cpp)를 이 컴퓨터용으로 빌드하고 모델을 받는다
set -euo pipefail
git init -q c; git -C c fetch -q --depth 1 https://github.com/Lourdle/cosyvoice.cpp.git 5da64a2bddc0112e8d7c7e59f561f84f873a7856; git -C c checkout -q FETCH_HEAD; git -C c submodule update -q --init --depth 1
git init -q c/vendor/ggml; git -C c/vendor/ggml fetch -q --depth 1 https://github.com/ggml-org/ggml.git f60c9ab38a8d62bbc237960727709361c9bbb0fe; git -C c/vendor/ggml checkout -q FETCH_HEAD
cmake -S c -B "${D:-cb}" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCOSYVOICE_NO_ICU=ON -DCOSYVOICE_ORT_VERSION=1.32.0 -DGGML_LLAMAFILE=ON "$@" > cc.log 2>&1 || { tail -30 cc.log; exit 1; }
cmake --build "${D:-cb}" --target cosyvoice-cli > cbb.log 2>&1 || { tail -40 cbb.log; exit 1; }
H=https://huggingface.co/Lourdle/Fun-CosyVoice3-0.5B-2512-GGUF/resolve/main
[ -f cv.gguf ] || curl -fsSL --retry 3 -o cv.gguf $H/CosyVoice3-2512_Q8_0.gguf
[ -f st.onnx ] || curl -fsSL --retry 3 -o st.onnx $H/frontend-onnx/speech_tokenizer_v3.int8.onnx
[ -f cp.onnx ] || curl -fsSL --retry 3 -o cp.onnx $H/frontend-onnx/campplus.onnx
sha256sum cv.gguf st.onnx cp.onnx | sed 's/^/OUT /'; stat -c 'OUT %n %s' cv.gguf st.onnx cp.onnx; curl -sI $H/CosyVoice3-2512_Q8_0.gguf | grep -i x-repo-commit | sed 's/^/OUT /'
