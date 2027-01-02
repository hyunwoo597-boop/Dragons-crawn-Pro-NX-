// 표지 그림 읽고 쓰기 (libjpeg, libpng)
#include <csetjmp>
#include <cstdio>
#include <jpeglib.h>
#include <png.h>
#include "gfx.hpp"
struct Err { jpeg_error_mgr m; jmp_buf j; };
static void fail(j_common_ptr c) { longjmp(reinterpret_cast<Err*>(c->err)->j, 1); } static void quiet(j_common_ptr) {}
constexpr int MAX = 8192;
static bool jpeg(const Bytes& f, Image& im) {
    jpeg_decompress_struct c; Err e; c.err = jpeg_std_error(&e.m); e.m.error_exit = fail; e.m.output_message = quiet; static std::vector<uint8_t> row; jpeg_create_decompress(&c); if (setjmp(e.j)) { jpeg_destroy_decompress(&c); return false; }
    jpeg_mem_src(&c, const_cast<uint8_t*>(f.data()), f.size()); jpeg_read_header(&c, TRUE); if (c.image_width > MAX || c.image_height > MAX) longjmp(e.j, 1); while (c.scale_denom < 8 && c.image_width / (c.scale_denom * 2) >= 512 && c.image_height / (c.scale_denom * 2) >= 512) c.scale_denom *= 2;
    c.out_color_space = JCS_RGB; jpeg_start_decompress(&c); im.w = c.output_width; im.h = c.output_height; im.px.resize(size_t(im.w) * im.h); row.resize(size_t(im.w) * 3); while (c.output_scanline < c.output_height) { const size_t y = c.output_scanline; JSAMPROW r = row.data(); jpeg_read_scanlines(&c, &r, 1); for (int x = 0; x < im.w; x++) im.px[y * im.w + x] = 0xFF000000u | row[x * 3 + 2] << 16 | row[x * 3 + 1] << 8 | row[x * 3]; } jpeg_finish_decompress(&c); jpeg_destroy_decompress(&c); return true;
}
Image decode_image(const Bytes& f) {
    Image im; if (f.size() < 16) return im; if (f[0] == 0xFF && f[1] == 0xD8) { if (!jpeg(f, im)) im = {}; return im; }
    png_image p{}; p.version = PNG_IMAGE_VERSION; if (!png_image_begin_read_from_memory(&p, f.data(), f.size())) return im; if (p.width > MAX || p.height > MAX) { png_image_free(&p); return im; } p.format = PNG_FORMAT_RGBA; im.w = p.width; im.h = p.height; im.px.resize(size_t(im.w) * im.h); const png_color black{0, 0, 0}; if (!png_image_finish_read(&p, &black, im.px.data(), 0, nullptr)) return {};
    for (auto& v : im.px) { const uint32_t a = v >> 24; v = 0xFF000000u | ((v >> 16 & 255) * a / 255) << 16 | ((v >> 8 & 255) * a / 255) << 8 | (v & 255) * a / 255; } return im;
}
Bytes encode_jpeg(const Image& im, int quality) {      // 홈 메뉴 표지는 차례로 나오는(progressive) 방식이면 안 나온다. 기본 방식으로 쓴다
    jpeg_compress_struct c; Err e; c.err = jpeg_std_error(&e.m); e.m.error_exit = fail; e.m.output_message = quiet; unsigned char* out = nullptr; unsigned long n = 0; static std::vector<uint8_t> row; jpeg_create_compress(&c); if (setjmp(e.j)) { jpeg_destroy_compress(&c); free(out); return {}; }
    jpeg_mem_dest(&c, &out, &n); c.image_width = im.w; c.image_height = im.h; c.input_components = 3; c.in_color_space = JCS_RGB; jpeg_set_defaults(&c); jpeg_set_quality(&c, quality, TRUE); jpeg_start_compress(&c, TRUE); row.resize(size_t(im.w) * 3);
    while (c.next_scanline < c.image_height) { const uint32_t* s = &im.px[size_t(c.next_scanline) * im.w]; for (int x = 0; x < im.w; x++) { row[x * 3] = s[x]; row[x * 3 + 1] = s[x] >> 8; row[x * 3 + 2] = s[x] >> 16; } JSAMPROW r = row.data(); jpeg_write_scanlines(&c, &r, 1); } jpeg_finish_compress(&c); jpeg_destroy_compress(&c); Bytes b(out, out + n); free(out); return b;
}
