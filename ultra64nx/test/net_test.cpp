// 사용: net_test 주소 맞는파일 | net_test -주소 (반드시 실패해야 하는 주소)
#include <cstdio>
#include "../src/net.hpp"
std::string net_ca() { return "ca.pem"; }
int main(int argc, char** a) {
    const std::atomic<bool> stop{false}; net_open(); const bool bad = a[1][0] == '-'; try { const Bytes b = http_get(a[1] + bad, 0x800000, stop); if (bad) { printf("막지 못함: %s\n", a[1] + 1); return 1; } FILE* f = fopen(a[2], "rb"); Bytes c(b.size() + 1); c.resize(fread(c.data(), 1, c.size(), f)); fclose(f); printf("받기 %zu바이트 %s\n", b.size(), b == c ? "맞음" : "틀림"); return !(b == c); } catch (const Fail& e) { printf("%s: %s\n", bad ? "막음" : "실패", e.what()); return !bad; } (void)argc;
}
