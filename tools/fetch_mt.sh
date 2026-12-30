#!/usr/bin/env bash
# 번역 라이브러리(llama.cpp)를 빌드해 app/mt/jniLibs에 넣는다. 필요: ANDROID_NDK, cmake, ninja
set -euo pipefail
COMMIT=e5a20b0c0a5a891c64dcd2b03514d39d8821fbe6   # llama.cpp b13812
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/.engine-src/llama"
OUT="$ROOT/app/mt"
mkdir -p "$SRC"
[[ -d "$SRC/.git" ]] || { git init -q "$SRC"; git -C "$SRC" remote add origin https://github.com/ggml-org/llama.cpp.git; }
git -C "$SRC" fetch -q --depth 1 origin "$COMMIT"
git -C "$SRC" checkout -q --force FETCH_HEAD
rm -rf "$OUT"
one() {   # one <abi> <이름> [CMake 옵션]
    local abi="$1" name="$2" dir="$ROOT/.engine-src/mt-$1-$2"; shift 2
    cmake -S "$ROOT/app/src/main/cpp/mt" -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release -DMT_NAME="$name" -DLLAMA_SRC="$SRC" \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$abi" -DANDROID_PLATFORM=26 \
        -DANDROID_STL=c++_static "$@" > "$dir.log" 2>&1 || { tail -30 "$dir.log"; exit 1; }
    cmake --build "$dir" --target "$name" >> "$dir.log" 2>&1 || { tail -40 "$dir.log"; exit 1; }
    mkdir -p "$OUT/jniLibs/$abi"
    "$ANDROID_NDK"/toolchains/llvm/prebuilt/*/bin/llvm-strip --strip-unneeded -o "$OUT/jniLibs/$abi/lib$name.so" "$dir/lib$name.so"
}
one arm64-v8a vcmt
one arm64-v8a vcmt_dot -DGGML_CPU_ARM_ARCH=armv8.2-a+fp16+dotprod   # 2018년 이후 대부분의 폰
[[ "${ABIS:-}" != *x86_64* ]] || one x86_64 vcmt -DGGML_SSE42=ON -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_BMI2=ON
ls -la "$OUT"/jniLibs/*
