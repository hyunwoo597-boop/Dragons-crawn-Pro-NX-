#!/usr/bin/env bash
# NeuTTS 엔진을 정해진 판으로 받아 안드로이드용으로 빌드하고 app/engine/에 넣는다.
# 사용량 보고(텔레메트리)는 엔진의 공식 빌드 옵션으로 뺀다. 필요: ANDROID_NDK(r28 이상), ANDROID_HOME, JDK, cmake, ninja
set -euo pipefail
COMMIT=dfd1c3c88297c190f69ca6b7f7b3431373a211fa   # NeuTTS runtime 2.1.0
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/.engine-src"
OUT="$ROOT/app/engine"

if [[ ! -d "$SRC/.git" ]]; then git init -q "$SRC"; git -C "$SRC" remote add origin https://github.com/neuphonic/neutts.git; fi
git -C "$SRC" fetch -q --depth 1 origin "$COMMIT"
git -C "$SRC" checkout -q --force FETCH_HEAD
git -C "$SRC" apply "$ROOT/tools/neutts_voice_strength.patch"   # 목소리를 따르는 세기를 앱에서 정할 수 있게
git -C "$SRC" submodule update -q --init --depth 1 runtime/third_party/ggml

NEUTTS_TELEMETRY_DEFAULT=-1 NEUTTS_TELEMETRY_URL="" \
    "$SRC/runtime/scripts/build_android.sh" --abi "${ABIS:-arm64-v8a}" --out "$SRC/out"

rm -rf "$OUT"
mkdir -p "$OUT/include" "$OUT/assets/neutts-licenses"
cp "$SRC/out/include/neutts.h" "$OUT/include/"
for abi in $(tr ',' ' ' <<< "${ABIS:-arm64-v8a}"); do   # libneutts_telemetry.so는 넣지 않는다
    mkdir -p "$OUT/jniLibs/$abi"
    cp "$SRC/out/libs/$abi/libneutts.so" "$OUT/jniLibs/$abi/"
done
cp -R "$SRC/out/neutts-data" "$OUT/assets/neutts-data"
cp -R "$SRC/out/LICENSE" "$SRC/out/THIRD_PARTY_NOTICES.md" "$SRC/out/licenses" "$OUT/assets/neutts-licenses/"
du -sh "$OUT"
