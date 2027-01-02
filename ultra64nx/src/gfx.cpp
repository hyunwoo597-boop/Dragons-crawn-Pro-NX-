#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include "gfx.hpp"
struct Gfx::Cache { std::unordered_map<uint64_t, Glyph> m; };
Gfx::Gfx() : own(W * H), px(&own), w(W), h(H), cache(new Cache) {}
void Gfx::to(Image* im) { px = &im->px; w = im->w; h = im->h; } void Gfx::screen() { px = &own; w = W; h = H; }
bool Gfx::fonts(const std::vector<plat::Font>& f) { static FT_Library lib; if (FT_Init_FreeType(&lib)) return false; for (auto& x : f) { FT_Face a; if (!FT_New_Memory_Face(lib, x.data, FT_Long(x.size), x.index, &a)) faces.push_back(a); } return !faces.empty(); }
static inline uint32_t mix(uint32_t d, uint32_t c, uint32_t a) {     // a: 0~256. c는 0xAARRGGBB, d는 0xAABBGGRR
    const uint32_t r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255, dr = d & 255, dg = d >> 8 & 255, db = d >> 16 & 255; return 0xFF000000u | (db + ((int(b) - int(db)) * int(a) >> 8)) << 16 | (dg + ((int(g) - int(dg)) * int(a) >> 8)) << 8 | (dr + ((int(r) - int(dr)) * int(a) >> 8));
}
void Gfx::dot(int x, int y, uint32_t c, float a) { if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return; const uint32_t k = uint32_t(std::min(a, 1.f) * (c >> 24) * 256 / 255 + .5f); uint32_t& d = (*px)[y * w + x]; d = mix(d, c, k); }
void Gfx::clear(const Image& bg) { memcpy(px->data(), bg.px.data(), std::min(px->size(), bg.px.size()) * 4); }
void Gfx::rect(float x, float y, float rw, float rh, uint32_t c) { round(x, y, rw, rh, 0, c, c); }
static uint32_t lerp(uint32_t a, uint32_t b, float t) { if (a == b) return a; uint32_t o = 0; for (int s = 0; s < 32; s += 8) o |= uint32_t((a >> s & 255) + (float(b >> s & 255) - float(a >> s & 255)) * t + .5f) << s; return o; }
static float sdf(float px, float py, float x, float y, float w, float h, float r) {     // 둥근 네모의 가장자리까지 거리 (안쪽이 음수)
    const float qx = std::fabs(px - x - w / 2) - w / 2 + r, qy = std::fabs(py - y - h / 2) - h / 2 + r; return qx > 0 && qy > 0 ? std::sqrt(qx * qx + qy * qy) - r : std::max(qx, qy) - r;
}
void Gfx::round(float x, float y, float rw, float rh, float r, uint32_t top, uint32_t bottom) {
    const int x0 = std::max(0, int(std::floor(x))), x1 = std::min(w, int(std::ceil(x + rw))), y0 = std::max(0, int(std::floor(y))), y1 = std::min(h, int(std::ceil(y + rh)));
    for (int j = y0; j < y1; j++) { const uint32_t c = lerp(top, bottom, std::clamp((j + .5f - y) / rh, 0.f, 1.f)), full = (c >> 24) * 256 / 255; const bool mid = j >= y + r + 1 && j + 1 <= y + rh - r - 1; const int a = mid ? int(std::ceil(x + 1)) : int(std::ceil(x + r + 1)), b = mid ? int(std::floor(x + rw - 1)) : int(std::floor(x + rw - r - 1)); const bool edge = j < y + 1 || j + 1 > y + rh - 1;
        for (int i = x0; i < x1; i++) { if (!edge && i >= a && i < b) { uint32_t* d = &(*px)[j * w + i]; if (full == 256) for (const uint32_t v = mix(0, c, 256); i < b && i < x1; i++) *d++ = v; else for (; i < b && i < x1; i++, d++) *d = mix(*d, c, full); i--; continue; } dot(i, j, c, .5f - sdf(i + .5f, j + .5f, x, y, rw, rh, r)); } }
}
void Gfx::line(float x, float y, float rw, float rh, float r, float t, uint32_t c) { for (int j = std::max(0, int(y)); j < std::min<float>(h, y + rh + 1); j++) for (int i = std::max(0, int(x)); i < std::min<float>(w, x + rw + 1); i++) { if (j > y + r + t && j < y + rh - r - t && i > x + t + 1 && i < x + rw - t - 2) { i = int(x + rw - t - 2); continue; } const float d = sdf(i + .5f, j + .5f, x, y, rw, rh, r); dot(i, j, c, std::min(.5f - d, d + t + .5f)); } }
void Gfx::shadow(float x, float y, float rw, float rh, float r, float s, uint32_t c) {      // 위에 덮일 안쪽(가장자리에서 s보다 깊은 곳)은 그리지 않는다
    const float in = s + 2; for (int j = std::max(0, int(y - s)); j < std::min<float>(h, y + rh + s); j++) { const bool mid = j > y + r + in && j < y + rh - r - in, deep = j > y + in && j < y + rh - in; const float cut = mid ? in : r + in; const int a = int(x + cut), b = deep ? int(x + rw - cut) : a;
        for (int i = std::max(0, int(x - s)); i < std::min<float>(w, x + rw + s); i++) { if (i >= a && i < b) { i = b - 1; continue; } const float t = std::clamp(.5f - sdf(i + .5f, j + .5f, x, y, rw, rh, r) / (2 * s), 0.f, 1.f); dot(i, j, c, t * t * (3 - 2 * t)); } }
}
void Gfx::image(const Image& im, float x, float y, float rw, float rh, float r, float light) {
    if (!im.w || rw < 1 || rh < 1) return; const uint32_t k = uint32_t(std::clamp(light, 0.f, 1.f) * 256); const int x0 = std::max(0, int(x)), x1 = int(std::min<float>(w, std::ceil(x + rw))), y1 = int(std::min<float>(h, std::ceil(y + rh))); if (x0 >= x1) return; struct Col { int a; uint32_t f; }; std::vector<Col> col(x1 - x0);
    for (int i = x0; i < x1; i++) { const float u = std::clamp((i + .5f - x) / rw * im.w - .5f, 0.f, im.w - 1.001f); col[i - x0] = {int(u), uint32_t((u - int(u)) * 256)}; }
    auto two = [](uint32_t p, uint32_t q, uint32_t f) { const uint32_t a = p & 0xFF00FF, b = p >> 8 & 0xFF00FF, c = q & 0xFF00FF, d = q >> 8 & 0xFF00FF; return ((a * (256 - f) + c * f) >> 8 & 0xFF00FF) | ((b * (256 - f) + d * f) & 0xFF00FF00); };      // 두 점 사이 (색 둘씩 한꺼번에)
    for (int j = std::max(0, int(y)); j < y1; j++) { const float v = std::clamp((j + .5f - y) / rh * im.h - .5f, 0.f, im.h - 1.001f); const int b = int(v); const uint32_t f = uint32_t((v - b) * 256), *p = &im.px[b * im.w], *q = p + im.w; const bool mid = j > y + r + 1 && j < y + rh - r - 1; uint32_t* d = &(*px)[j * w];
        for (int i = x0; i < x1; i++) { const Col& c = col[i - x0]; const uint32_t t = two(two(p[c.a], p[c.a + 1], c.f), two(q[c.a], q[c.a + 1], c.f), f), o = 0xFF000000u | ((t & 0xFF00FF) * k >> 8 & 0xFF00FF) | ((t >> 8 & 0xFF) * k & 0xFF00);
            if (mid && i > x + 1 && i < x + rw - 2) d[i] = o; else dot(i, j, 0xFF000000u | (o & 255) << 16 | (o & 0xFF00) | (o >> 16 & 255), .5f - sdf(i + .5f, j + .5f, x, y, rw, rh, r)); } }
}
Image square(const Image& im, int n) {
    Image o; if (!im.w || !im.h) return o; o.w = o.h = n; o.px.resize(n * n); const int s = std::min(im.w, im.h), ox = (im.w - s) / 2, oy = (im.h - s) / 2;
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) { float a[3] = {}, sum = 0; const float x0 = float(i) * s / n, x1 = std::max(float(i + 1) * s / n, x0 + 1), y0 = float(j) * s / n, y1 = std::max(float(j + 1) * s / n, y0 + 1);      // 덮는 넓이만큼 평균
        for (int y = int(y0); y < std::min<float>(s, y1); y++) for (int x = int(x0); x < std::min<float>(s, x1); x++) { const float k = (std::min<float>(x + 1, x1) - std::max<float>(x, x0)) * (std::min<float>(y + 1, y1) - std::max<float>(y, y0)); const uint32_t p = im.px[(y + oy) * im.w + x + ox]; for (int c = 0; c < 3; c++) a[c] += (p >> c * 8 & 255) * k; sum += k; }
        uint32_t v = 0xFF; for (int c = 2; c >= 0; c--) v = v << 8 | uint32_t(std::clamp(a[c] / sum + .5f, 0.f, 255.f)); o.px[j * n + i] = v; } return o;
}
// ---- 글 ----
static uint32_t next(const std::string& s, size_t& p) { const unsigned char c = s[p++]; if (c < 0x80) return c; int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; uint32_t v = c & (0x3F >> n); while (n-- && p < s.size()) v = v << 6 | (s[p++] & 0x3F); return v; }
const Gfx::Glyph& Gfx::glyph(uint32_t ch, int size, bool bold) {
    const uint64_t key = uint64_t(ch) << 16 | size << 1 | bold; auto i = cache->m.find(key); if (i != cache->m.end()) return i->second; Glyph g{};
    FT_Face f = nullptr; FT_UInt n = 0; for (void* x : faces) if ((n = FT_Get_Char_Index(FT_Face(x), ch))) { f = FT_Face(x); break; } if (!f && !faces.empty()) f = FT_Face(faces[0]);
    if (f) { FT_Set_Pixel_Sizes(f, 0, size); if (!FT_Load_Glyph(f, n, FT_LOAD_NO_BITMAP | FT_LOAD_TARGET_LIGHT)) { g.step = f->glyph->linearHoriAdvance / 65536.f; if (bold) { FT_Outline_Embolden(&f->glyph->outline, size * 64 / 26); g.step += size / 40.f; } if (!FT_Render_Glyph(f->glyph, FT_RENDER_MODE_NORMAL)) { const FT_Bitmap& b = f->glyph->bitmap; g.w = b.width; g.h = b.rows; g.left = f->glyph->bitmap_left; g.top = f->glyph->bitmap_top; g.a.resize(g.w * g.h); for (int y = 0; y < g.h; y++) memcpy(&g.a[y * g.w], b.buffer + y * b.pitch, g.w); } } }
    return cache->m.emplace(key, std::move(g)).first->second;
}
int Gfx::width(int size, const std::string& s, bool bold) { float x = 0; for (size_t p = 0; p < s.size();) x += glyph(next(s, p), size, bold).step; return int(std::ceil(x)); }
int Gfx::text(float x, float y, int size, uint32_t c, const std::string& in, Align al, bool bold, int max) {       // y는 글자 밑줄 자리. max보다 길면 …로 줄인다
    std::string s = in; if (max && width(size, s, bold) > max) { while (!s.empty() && width(size, s + "…", bold) > max) { do s.pop_back(); while (!s.empty() && (s.back() & 0xC0) == 0x80); if (!s.empty() && (s.back() & 0x80)) { size_t p = s.size() - 1; while (p && (s[p] & 0xC0) == 0x80) p--; const unsigned char h0 = s[p]; const size_t want = h0 >= 0xF0 ? 4 : h0 >= 0xE0 ? 3 : 2; if (s.size() - p < want) s.resize(p); } } s += "…"; }
    const int tw = width(size, s, bold); if (al == C) x -= tw / 2.f; else if (al == R) x -= tw;
    for (size_t p = 0; p < s.size();) { const Glyph& g = glyph(next(s, p), size, bold); const int gx = int(std::lround(x)) + g.left, gy = int(std::lround(y)) - g.top; for (int j = 0; j < g.h; j++) for (int i = 0; i < g.w; i++) if (const int a = g.a[j * g.w + i]) dot(gx + i, gy + j, c, a / 255.f); x += g.step; } return tw;
}
std::vector<std::string> Gfx::wrap(int size, const std::string& s, int max, bool bold) {       // 낱말 사이에서 줄을 바꾼다. 한 낱말이 너무 길 때만 글자 사이에서 자른다
    std::vector<std::string> out; size_t a = 0;
    while (a <= s.size()) { size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size(); std::string cur; size_t p = a;
        while (p < e) { size_t q = s.find(' ', p); if (q == std::string::npos || q > e) q = e; const std::string word = s.substr(p, q - p), t = cur.empty() ? word : cur + " " + word; if (width(size, t, bold) <= max) cur = t; else { if (!cur.empty()) out.push_back(cur); cur.clear(); for (size_t k = 0; k < word.size();) { const size_t b = k; next(word, k); const std::string ch = word.substr(b, k - b); if (!cur.empty() && width(size, cur + ch, bold) > max) { out.push_back(cur); cur.clear(); } cur += ch; } } p = q + 1; }
        out.push_back(cur); a = e + 1; } return out;
}
