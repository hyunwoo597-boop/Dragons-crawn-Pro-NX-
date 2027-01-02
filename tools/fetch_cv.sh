#!/usr/bin/env bash
# 감정 연기 라이브러리(CosyVoice 3, cosyvoice.cpp)를 빌드해 app/cv/jniLibs에 넣는다. 필요: ANDROID_NDK, cmake 3.28 이상, ninja, unzip
set -euo pipefail
COMMIT=5da64a2bddc0112e8d7c7e59f561f84f873a7856
GGML=f60c9ab38a8d62bbc237960727709361c9bbb0fe
ORT=1.32.0   # app/build.gradle과 같아야 한다. 앱에 이미 든 libonnxruntime.so를 함께 쓴다
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/.engine-src/cosyvoice"
OUT="$ROOT/app/cv"
get() {   # get <폴더> <주소> <커밋>
    mkdir -p "$1"
    [[ -d "$1/.git" ]] || { git init -q "$1"; git -C "$1" remote add origin "$2"; }
    git -C "$1" fetch -q --depth 1 origin "$3"
    git -C "$1" checkout -q --force FETCH_HEAD
}
get "$SRC" https://github.com/Lourdle/cosyvoice.cpp.git "$COMMIT"
git -C "$SRC" submodule update -q --init --force --depth 1
get "$SRC/vendor/ggml" https://github.com/ggml-org/ggml.git "$GGML"
git -C "$SRC" apply "$ROOT/tools/cosyvoice_phone.patch"
AAR="$ROOT/.engine-src/ort"
mkdir -p "$AAR"
[[ -d "$AAR/headers" ]] || { curl -fsSL --retry 3 -o "$AAR/o.aar" "https://repo1.maven.org/maven2/com/microsoft/onnxruntime/onnxruntime-android/$ORT/onnxruntime-android-$ORT.aar"; unzip -q -o "$AAR/o.aar" -d "$AAR"; }
rm -rf "$OUT"
one() {   # one <abi> <이름> [CMake 옵션]
    local abi="$1" name="$2" dir="$ROOT/.engine-src/cv-$1-$2"; shift 2
    mkdir -p "$AAR/$abi/lib"
    cp -r "$AAR/headers" "$AAR/$abi/include"
    cp "$AAR/jni/$abi/libonnxruntime.so" "$AAR/$abi/lib/"
    cmake -S "$ROOT/app/src/main/cpp/cv" -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCV_NAME="$name" -DCOSY_SRC="$SRC" -DORT_PREBUILT_DIR="$AAR/$abi" \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$abi" -DANDROID_PLATFORM=26 \
        -DANDROID_STL=c++_static "$@" > "$dir.log" 2>&1 || { tail -30 "$dir.log"; exit 1; }
    cmake --build "$dir" --target "$name" >> "$dir.log" 2>&1 || { tail -40 "$dir.log"; exit 1; }
    mkdir -p "$OUT/jniLibs/$abi"
    "$ANDROID_NDK"/toolchains/llvm/prebuilt/*/bin/llvm-strip --strip-unneeded -o "$OUT/jniLibs/$abi/lib$name.so" "$dir/lib$name.so"
}
one arm64-v8a vccv
one arm64-v8a vccv_dot -DGGML_CPU_ARM_ARCH=armv8.2-a+fp16+dotprod   # 2018년 이후 대부분의 폰
[[ "${ABIS:-}" != *x86_64* ]] || one x86_64 vccv -DGGML_SSE42=ON -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_BMI2=ON
ls -la "$OUT"/jniLibs/*
