# PC에서 화면 시험: app.sh 출력
cd "$(dirname "$0")" && g++ -std=c++20 -O2 -g -Wall -Wextra -Wno-misleading-indentation -Wno-format-truncation -DAPP_VERSION=\"${VER:-1.1.0}\" ${SAN:+-fsanitize=address,undefined} $(pkg-config --cflags freetype2) plat_pc.cpp ../src/{main,app,update,lib,gfx,bytes,nsp,nso,patch}.cpp -o "${1:-/tmp/uapp}" -lfreetype -lpng -lz -lpthread
