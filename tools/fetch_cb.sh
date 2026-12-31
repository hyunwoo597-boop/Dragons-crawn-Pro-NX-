#!/usr/bin/env bash
# 자연스러운 음성 라이브러리(Chatterbox, codec.cpp + llama.cpp)를 빌드해 app/cb/jniLibs에 넣는다. 필요: ANDROID_NDK, cmake, ninja
set -euo pipefail
COMMIT=c82abc2498bd5931289e6719548310032887c647
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/.engine-src/codec"
OUT="$ROOT/app/cb"
mkdir -p "$SRC"
[[ -d "$SRC/.git" ]] || { git init -q "$SRC"; git -C "$SRC" remote add origin https://github.com/mybigday/codec.cpp.git; }
git -C "$SRC" fetch -q --depth 1 origin "$COMMIT"
git -C "$SRC" checkout -q --force FETCH_HEAD
git -C "$SRC" submodule update -q --init --force --depth 1
git -C "$SRC" apply "$ROOT/tools/codec_phone.patch"
rm -rf "$OUT"
one() {   # one <abi> <이름> [CMake 옵션]
    local abi="$1" name="$2" dir="$ROOT/.engine-src/cb-$1-$2"; shift 2
    cmake -S "$ROOT/app/src/main/cpp/cb" -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCB_NAME="$name" -DCODEC_SRC="$SRC" \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$abi" -DANDROID_PLATFORM=26 \
        -DANDROID_STL=c++_static "$@" > "$dir.log" 2>&1 || { tail -30 "$dir.log"; exit 1; }
    cmake --build "$dir" --target "$name" >> "$dir.log" 2>&1 || { tail -40 "$dir.log"; exit 1; }
    mkdir -p "$OUT/jniLibs/$abi"
    for f in "$dir/lib$name.so" "$dir/ttsbackbone/lib${name}lm.so"; do
        "$ANDROID_NDK"/toolchains/llvm/prebuilt/*/bin/llvm-strip --strip-unneeded -o "$OUT/jniLibs/$abi/$(basename "$f")" "$f"
    done
}
one arm64-v8a vccb
one arm64-v8a vccb_dot -DGGML_CPU_ARM_ARCH=armv8.2-a+fp16+dotprod   # 2018년 이후 대부분의 폰
[[ "${ABIS:-}" != *x86_64* ]] || one x86_64 vccb -DGGML_AVX512=OFF -DGGML_SSE42=ON -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_BMI2=ON
ls -la "$OUT"/jniLibs/*
