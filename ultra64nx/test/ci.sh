# 게임 데이터 없이 하는 시험: 해시와 암호, 지어낸 자료로 만든 NSP가 웹판 제작기와 같은지, 표지 그림 읽고 쓰기
set -e; cd "$(dirname "$0")"; D=$(mktemp -d); bash core.sh $D/core; $D/core hash; mkdir $D/e
python3 - $D <<'P'
import os, random, struct, sys
d = sys.argv[1]; r = random.Random(64); w = lambda n, b: open(d + '/' + n, 'wb').write(b); w('e/main', r.randbytes(777777)); w('rom', r.randbytes(5 << 20)); w('icon', r.randbytes(30001)); w('keys', ('header_key = ' + r.randbytes(32).hex() + '\nkey_area_key_application_00 = ' + r.randbytes(16).hex() + '\n').encode())
n = bytearray(0x600); n[:4] = b'META'; struct.pack_into('<I', n, 0x70, 0x80); struct.pack_into('<I', n, 0x78, 0x100); n[0x80:0x84] = b'ACI0'; n[0x300:0x304] = b'ACID'; w('e/main.npdm', bytes(n))
P
$D/core nsp $D/e $D/rom $D/icon - - $D/keys $D/a; node ref.js $D/e $D/rom $D/icon - - $D/keys $D/b; cmp $D/a $D/b && echo "NSP 같음"
g++ -std=c++20 -O2 -Wall $(pkg-config --cflags freetype2) image_test.cpp ../src/image.cpp ../src/gfx.cpp ../src/bytes.cpp -o $D/img -ljpeg -lpng -lfreetype; $D/img
# 인터넷: 들어 있는 인증 기관 목록만으로 GitHub에서 받아지는지, 가짜 인증서와 http는 막는지
cd ..; U=https://raw.githubusercontent.com/hyunwoo597-boop/Dragons-crawn-Pro-NX-/native-engine/LICENSE; curl -sS --cacert ca.pem --capath /nonexistent -o $D/l $U && cmp $D/l ../LICENSE && echo "인증 기관 목록 맞음"
g++ -std=c++20 -O2 -Wall test/net_test.cpp src/net_curl.cpp src/bytes.cpp -o $D/net -lcurl; (ulimit -s 128; $D/net $U ../LICENSE); openssl req -x509 -newkey rsa:2048 -nodes -keyout $D/k -out $D/c -days 2 -subj /CN=localhost 2>/dev/null; openssl s_server -quiet -accept 4443 -key $D/k -cert $D/c -www & sleep 1; $D/net -https://localhost:4443/; $D/net -http://raw.githubusercontent.com/; $D/net -$U.none; kill %1
# 지금 올라가 있는 업데이트 자리의 파일이 모두 받아지고 확인값이 맞는지
F=https://raw.githubusercontent.com/hyunwoo597-boop/Dragons-crawn-Pro-NX-/ultra64nx-update; curl -sSf --cacert ca.pem -o $D/index $F/index.txt; grep -E '^(app\.)?file' $D/index | sed 's/^[^=]*=//' | while IFS='|' read -r N S H; do curl -sSf --cacert ca.pem -o $D/f $F/f/$N; [ "$(stat -c %s $D/f)" = "$S" ] && echo "$H  $D/f" | sha256sum -c --status && echo "업데이트 파일 맞음 $N" || { echo "업데이트 파일 틀림 $N"; exit 1; }; done
