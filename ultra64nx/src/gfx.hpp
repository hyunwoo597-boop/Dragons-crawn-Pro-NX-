// 화면 그리기. 1280x720 그림 한 장에 직접 그린다 (그래픽 칩을 쓰지 않아 PC에서 그린 그림과 기기의 그림이 같다). 색은 0xAARRGGBB
#pragma once
#include <string>
#include <vector>
#include "bytes.hpp"
#include "plat.hpp"
struct Image { int w = 0, h = 0; std::vector<uint32_t> px; };       // 0xAABBGGRR
Image decode_image(const Bytes& file);                              // JPEG, PNG. 못 열면 빈 그림
Bytes encode_jpeg(const Image& im, int quality);
Image square(const Image& im, int size);                            // 가운데를 정사각형으로 잘라 줄인다
class Gfx {
public:
    static constexpr int W = 1280, H = 720; enum Align { L, C, R };
    Gfx(); bool fonts(const std::vector<plat::Font>& f); const uint32_t* pixels() const { return px->data(); }
    void to(Image* im); void screen();      // 다른 그림에 그리기 (표지 만들 때)
    void clear(const Image& bg); void rect(float x, float y, float w, float h, uint32_t c); void round(float x, float y, float w, float h, float r, uint32_t top, uint32_t bottom); void round(float x, float y, float w, float h, float r, uint32_t c) { round(x, y, w, h, r, c, c); }
    void line(float x, float y, float w, float h, float r, float t, uint32_t c); void shadow(float x, float y, float w, float h, float r, float spread, uint32_t c); void image(const Image& im, float x, float y, float w, float h, float r, float light = 1);
    int text(float x, float y, int size, uint32_t c, const std::string& s, Align a = L, bool bold = false, int max = 0); int width(int size, const std::string& s, bool bold = false); std::vector<std::string> wrap(int size, const std::string& s, int w, bool bold = false);
private:
    struct Glyph { int w, h, left, top; float step; std::vector<uint8_t> a; }; const Glyph& glyph(uint32_t ch, int size, bool bold); void dot(int x, int y, uint32_t c, float a);
    std::vector<uint32_t> own; std::vector<uint32_t>* px; int w, h; std::vector<void*> faces; struct Cache; Cache* cache;
};
