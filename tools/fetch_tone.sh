#!/usr/bin/env bash
# 한국말투 견본을 받는다: FLEURS 한국어(Google, CC BY 4.0) 여성 낭독 한 문장
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; D=$(mktemp -d); N=14474626712370288502.wav
curl -fsSL --retry 3 https://huggingface.co/datasets/google/fleurs/resolve/main/data/ko_kr/audio/dev.tar.gz | tar xz -C "$D"
F=$(find "$D" -name "$N" | head -1); [ -n "$F" ]
python3 - "$F" "$ROOT/app/src/main/assets/tone_ko.wav" <<'P'
import struct,sys
b=open(sys.argv[1],'rb').read();i=12;f=d=None
while i+8<=len(b):
    n=struct.unpack_from('<I',b,i+4)[0]
    if b[i:i+4]==b'fmt ': f=struct.unpack_from('<HHIIHH',b,i+8)
    if b[i:i+4]==b'data': d=b[i+8:i+8+n]
    i+=8+n+(n&1)
assert f[1]==1 and f[2]==16000,f
s=struct.unpack('<%dh'%(len(d)//2),d) if f[5]==16 else [max(-32768,min(32767,round(v*32767))) for v in struct.unpack('<%df'%(len(d)//4),d)]
o=struct.pack('<%dh'%len(s),*s);assert len(s)>16000*6
open(sys.argv[2],'wb').write(b'RIFF'+struct.pack('<I',36+len(o))+b'WAVEfmt '+struct.pack('<IHHIIHH',16,1,1,16000,32000,2,16)+b'data'+struct.pack('<I',len(o))+o)
P
sha256sum "$ROOT/app/src/main/assets/tone_ko.wav"; rm -rf "$D"
