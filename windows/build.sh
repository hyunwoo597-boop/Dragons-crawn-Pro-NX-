#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p windows/build
test -f installer/third_party/xxhash/xxhash.h || { mkdir -p installer/third_party; git clone --depth 1 --branch v0.8.3 https://github.com/Cyan4973/xxHash.git installer/third_party/xxhash; }
for f in convert prompts gamesrc pkg pipe bootimg ps4mod nsp icon log px_crypto_host cpkx texprep; do
  gcc -std=gnu11 -O2 -D_FILE_OFFSET_BITS=64 -D__USE_MINGW_ANSI_STDIO=1 -include windows/win_compat.h -Iinstaller/source -c "installer/source/$f.c" -o "windows/build/$f.o"
done
g++ -std=c++20 -O2 -Iinstaller/third_party/xxhash -c installer/source/texprep_codec.cpp -o windows/build/texprep_codec.o
g++ -std=c++20 -O2 -municode -c windows/converter.cpp -o windows/build/converter.o
g++ -municode windows/build/*.o -o windows/build/dcp_convert.exe -lcrypto -lz -lwinpthread -lws2_32 -lcrypt32 -lbcrypt
windows/build/dcp_convert.exe --version

# Package all non-system DLLs imported by the converter and its dependencies.
mkdir -p windows/dist
pending=(windows/build/dcp_convert.exe)
while (( ${#pending[@]} )); do
  binary=${pending[0]}
  pending=("${pending[@]:1}")
  imports=$(objdump -p "$binary" | awk '/DLL Name:/ { sub(/\r$/, "", $3); print $3 }')
  while IFS= read -r dll; do
    if [[ -n "$dll" && -f "/ucrt64/bin/$dll" && ! -f "windows/dist/$dll" ]]; then
      cp "/ucrt64/bin/$dll" "windows/dist/$dll"
      pending+=("windows/dist/$dll")
    fi
  done <<< "$imports"
done
