#pragma once
#include <cstdint>
#include <cstddef>
#include <xxhash.h>
#include "../launcher/game_texture.h"
namespace dcp::texhalf {
// PS4NX: bc3 = the blocks are BC3 (Odin Sphere) instead of BC7; both are 16 bytes a block.
inline void HalveBc7Rows(const uint8_t* src, size_t src_row_bytes, uint8_t* dst, uint32_t dst_columns, uint32_t first_row, uint32_t rows,
                         bool bc3 = false) {
    const auto decode = bc3 ? dcp::DecodeBc3Block : dcp::DecodeBc7Block;
    const auto encode = bc3 ? dcp::EncodeBc3Block : dcp::EncodeBc7Block;
    uint8_t quad[4][64], out[64];
    for (uint32_t r = first_row; r < first_row + rows; ++r) {
        const uint8_t* top = src + size_t(2 * r) * src_row_bytes;
        const uint8_t* bottom = top + src_row_bytes;
        uint8_t* line = dst + size_t(r - first_row) * dst_columns * 16;
        for (uint32_t c = 0; c < dst_columns; ++c) {
            decode(top + size_t(2 * c) * 16, quad[0]);
            decode(top + size_t(2 * c + 1) * 16, quad[1]);
            decode(bottom + size_t(2 * c) * 16, quad[2]);
            decode(bottom + size_t(2 * c + 1) * 16, quad[3]);
            for (int y = 0; y < 4; ++y) {
                for (int x = 0; x < 4; ++x) {
                    const uint8_t* q = quad[(y >> 1) * 2 + (x >> 1)];
                    const int sx = (x & 1) * 2, sy = (y & 1) * 2;
                    for (int ch = 0; ch < 4; ++ch) {
                        const int sum = q[((sy) * 4 + sx) * 4 + ch] + q[((sy) * 4 + sx + 1) * 4 + ch] +
                                        q[((sy + 1) * 4 + sx) * 4 + ch] + q[((sy + 1) * 4 + sx + 1) * 4 + ch];
                        out[(y * 4 + x) * 4 + ch] = uint8_t((sum + 2) >> 2);
                    }
                }
            }
            encode(out, line + size_t(c) * 16);
        }
    }
}

inline uint64_t HalfCacheKey(const uint8_t* data, size_t stride, size_t row_bytes, uint32_t block_rows, uint32_t width, uint32_t height,
                             bool bc3 = false) {
    return XXH3_64bits_withSeed(data, size_t(block_rows - 1) * stride + row_bytes,
                                (uint64_t(width) << 32 | height) ^ 0x48414C4631ull ^ (bc3 ? 0x4243330000000000ull : 0));
}


}
