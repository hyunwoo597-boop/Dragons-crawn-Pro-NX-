#include <cstdio>
#include <cstdlib>
#include <png.h>
#include "../src/gfx.hpp"
static int diff(const Image& a, const Image& b) { if (a.w != b.w || a.h != b.h) return 999; long s = 0; for (size_t i = 0; i < a.px.size(); i++) for (int c = 0; c < 24; c += 8) s += std::abs(int(a.px[i] >> c & 255) - int(b.px[i] >> c & 255)); return int(s * 100 / (a.px.size() * 3)); }
int main() {
    Image m; m.w = 300; m.h = 420; m.px.resize(m.w * m.h); for (int y = 0; y < m.h; y++) for (int x = 0; x < m.w; x++) m.px[y * m.w + x] = 0xFF000000u | uint32_t(x * 255 / m.w) << 16 | uint32_t(y * 255 / m.h) << 8 | uint32_t((x + y) / 3 & 255);
    const Bytes j = encode_jpeg(m, 92); const Image a = decode_image(j); png_image p{}; p.version = PNG_IMAGE_VERSION; p.width = m.w; p.height = m.h; p.format = PNG_FORMAT_RGBA; png_alloc_size_t n = 0; png_image_write_to_memory(&p, nullptr, &n, 0, m.px.data(), 0, nullptr); Bytes f(n); png_image_write_to_memory(&p, f.data(), &n, 0, m.px.data(), 0, nullptr); const Image b = decode_image(f); Bytes bad(j.begin(), j.begin() + j.size() / 3); bad[200] ^= 0xFF; decode_image(bad); f.resize(f.size() / 2); decode_image(f);
    const Image s = square(a, 256); const int dj = diff(m, a), dp = diff(m, b); printf("JPEG %zu바이트 오차 %d.%02d, PNG 오차 %d, 자르기 %dx%d\n", j.size(), dj / 100, dj % 100, dp, s.w, s.h); return !(j.size() > 100 && dj < 300 && dp == 0 && s.w == 256 && s.px[0] >> 24 == 255);
}
