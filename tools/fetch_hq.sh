#!/usr/bin/env bash
# 고품질 음성 라이브러리(qwentts.cpp)를 빌드해 app/hq/jniLibs에 넣는다. 필요: ANDROID_NDK, cmake, ninja
set -euo pipefail
COMMIT=f7e9ad57e01b2fb6a3f55785d683e09a19cc0153
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/.engine-src/qwentts"
OUT="$ROOT/app/hq"
mkdir -p "$SRC"
[[ -d "$SRC/.git" ]] || { git init -q "$SRC"; git -C "$SRC" remote add origin https://github.com/ServeurpersoCom/qwentts.cpp.git; }
git -C "$SRC" fetch -q --depth 1 origin "$COMMIT"
git -C "$SRC" checkout -q --force FETCH_HEAD
git -C "$SRC" submodule update -q --init --force --depth 1 ggml
# 휴대폰 CPU에서 빠르게, 메모리를 적게 쓰게 고친 부분
git -C "$SRC" apply "$ROOT/tools/qwentts_phone.patch"
git -C "$SRC/ggml" apply "$ROOT/tools/qwentts_ggml_phone.patch"
rm -rf "$OUT"
one() {   # one <abi> <이름> [CMake 옵션]
    local abi="$1" name="$2" dir="$ROOT/.engine-src/hq-$1-$2"; shift 2
    cmake -S "$ROOT/app/src/main/cpp/hq" -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release -DHQ_NAME="$name" -DQWEN_SRC="$SRC" \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$abi" -DANDROID_PLATFORM=26 \
        -DANDROID_STL=c++_static "$@" > "$dir.log" 2>&1 || { tail -30 "$dir.log"; exit 1; }
    cmake --build "$dir" --target "$name" >> "$dir.log" 2>&1 || { tail -40 "$dir.log"; exit 1; }
    mkdir -p "$OUT/jniLibs/$abi"
    "$ANDROID_NDK"/toolchains/llvm/prebuilt/*/bin/llvm-strip --strip-unneeded -o "$OUT/jniLibs/$abi/lib$name.so" "$dir/lib$name.so"
}
one arm64-v8a vchq
one arm64-v8a vchq_dot -DGGML_CPU_ARM_ARCH=armv8.2-a+fp16+dotprod   # 2018년 이후 대부분의 폰
[[ "${ABIS:-}" != *x86_64* ]] || one x86_64 vchq -DGGML_SSE42=ON -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_BMI2=ON
ls -la "$OUT"/jniLibs/*
