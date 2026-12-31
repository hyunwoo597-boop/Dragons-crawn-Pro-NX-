#!/usr/bin/env bash
# 폰과 같은 ARM 칩에서 속도, 메모리, 어디서 느린지 잰다
set -e
Q=https://huggingface.co/BricksDisplay/Chatterbox-Multilingual-TTS-GGUF/resolve/main
for q in q8_0; do curl -fsSL -o cb-$q.gguf $Q/chatterbox-mtl-$q.gguf; curl -fsSL -o co-$q.gguf $Q/codec-$q.gguf; done
curl -fsSL -o jfk.wav https://github.com/ggml-org/whisper.cpp/raw/c331e9ca30b539cb5104150cabd654b6d6cd011c/samples/jfk.wav
git init -q l; git -C l fetch -q --depth 1 https://github.com/mybigday/codec.cpp.git c82abc2498bd5931289e6719548310032887c647; git -C l checkout -q FETCH_HEAD; git -C l submodule update -q --init --depth 1
git -C l apply "$PWD/tools/codec_phone.patch"
CC=clang CXX=clang++ cmake -S app/src/main/cpp/cb -B h -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGGML_NATIVE=OFF -DGGML_CPU_ARM_ARCH=$ARCH -DCODEC_SRC="$PWD/l" > c.log 2>&1 || { tail c.log; exit 1; }
cmake --build h --target vccb > b.log 2>&1 || { tail -30 b.log; exit 1; }
mkdir -p o; javac -encoding UTF-8 -d o app/src/main/java/kr/voicecloneai/CbNative.java app/src/main/java/kr/voicecloneai/core/*.java tools/bench/CbTool.java
sudo sysctl -q kernel.perf_event_paranoid=-1 kernel.kptr_restrict=0; sudo apt-get install -y -qq linux-tools-common linux-tools-$(uname -r) > /dev/null 2>&1 || true
T=$(python3 -c "import unicodedata;print('[ko]'+unicodedata.normalize('NFKD','어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.'))")
for z in '6 0' '4 0' '3 5'; do q=q8_0
  printf 'V\tjfk.wav\tv.gguf\nS\tv.gguf\t%s\t0.5\t0.5\t1\t300\to0.wav\nS\tv.gguf\t%s\t0.5\t0.5\t2\t300\to1.wav\nS\tv.gguf\t%s\t0\t0.5\t3\t300\to2.wav\n' "$T" "$T" "$T" > cmd
  HQ_LOG=1 java -Dstdout.encoding=UTF-8 -Dfile.encoding=UTF-8 -cp o CbTool "$PWD/h/libvccb.so" cb-$q.gguf co-$q.gguf 4 $z < cmd > out.txt 2> log.txt &
  P=$!; [ "$z" = '4 0' ] && { sleep 3; perf record -F 199 -g -o p.data -p $P -- sleep 60 > /dev/null 2>&1 || echo "OUT perf 없음"; }; wait $P || { tail -20 log.txt; exit 1; }
  sed "s/^/OUT $z /" out.txt; grep -aE "^CB|buffer size|KV" log.txt | sed "s/^/LOG $z /"; for i in 0 1 2; do stat -c "OUT %n %s" o$i.wav; done
done
perf report -i p.data --no-children --stdio -g none --percent-limit 0.7 2>/dev/null | grep -v '^#' | grep -v '^$' | head -30 | sed 's/^/PERF /' || true
