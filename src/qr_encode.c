/* PS4NX: a small QR Code encoder for the log transfer page's address: byte mode, error correction level M, versions 1-6
 * (up to 106 bytes). The steps follow ISO/IEC 18004: data bits, Reed-Solomon blocks interleaved, function patterns,
 * zigzag placement, the mask with the lowest penalty, then the format bits. */
#include "qr_encode.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Level M, versions 1-6: error correction codewords per block, number of blocks, total codewords. */
static const int kEccPerBlock[7] = {0, 10, 16, 26, 18, 24, 16};
static const int kBlocks[7] = {0, 1, 1, 1, 2, 2, 4};
static const int kTotal[7] = {0, 26, 44, 70, 100, 134, 172};

typedef struct {
    int size;
    uint8_t *mod;  /* size*size, 1 = dark */
    uint8_t *func; /* size*size, 1 = function pattern */
} Grid;

static void set_mod(Grid *g, int x, int y, int dark) {
    g->mod[y * g->size + x] = (uint8_t)(dark != 0);
    g->func[y * g->size + x] = 1;
}

static int get_mod(const Grid *g, int x, int y) { return g->mod[y * g->size + x]; }

static uint8_t gf_mul(uint8_t x, uint8_t y) {
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return (uint8_t)z;
}

static void rs_divisor(int degree, uint8_t *out) {
    memset(out, 0, (size_t)degree);
    out[degree - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            out[j] = gf_mul(out[j], root);
            if (j + 1 < degree) out[j] ^= out[j + 1];
        }
        root = gf_mul(root, 0x02);
    }
}

static void rs_remainder(const uint8_t *data, int len, const uint8_t *div, int degree, uint8_t *out) {
    memset(out, 0, (size_t)degree);
    for (int i = 0; i < len; ++i) {
        const uint8_t factor = data[i] ^ out[0];
        memmove(out, out + 1, (size_t)(degree - 1));
        out[degree - 1] = 0;
        for (int j = 0; j < degree; ++j) out[j] ^= gf_mul(div[j], factor);
    }
}

static void draw_finder(Grid *g, int x, int y) {
    for (int dy = -4; dy <= 4; ++dy)
        for (int dx = -4; dx <= 4; ++dx) {
            const int ax = abs(dx), ay = abs(dy), dist = ax > ay ? ax : ay;
            const int xx = x + dx, yy = y + dy;
            if (xx >= 0 && xx < g->size && yy >= 0 && yy < g->size) set_mod(g, xx, yy, dist != 2 && dist != 4);
        }
}

static void draw_alignment(Grid *g, int x, int y) {
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) {
            const int ax = abs(dx), ay = abs(dy);
            set_mod(g, x + dx, y + dy, (ax > ay ? ax : ay) != 1);
        }
}

static void draw_format(Grid *g, int mask) {
    const int data = (0 << 3) | mask; /* level M = 00 */
    int rem = data;
    for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int bits = ((data << 10) | rem) ^ 0x5412;
    const int n = g->size;
#define BIT(i) (((bits) >> (i)) & 1)
    for (int i = 0; i <= 5; ++i) set_mod(g, 8, i, BIT(i));
    set_mod(g, 8, 7, BIT(6));
    set_mod(g, 8, 8, BIT(7));
    set_mod(g, 7, 8, BIT(8));
    for (int i = 9; i < 15; ++i) set_mod(g, 14 - i, 8, BIT(i));
    for (int i = 0; i < 8; ++i) set_mod(g, n - 1 - i, 8, BIT(i));
    for (int i = 8; i < 15; ++i) set_mod(g, 8, n - 15 + i, BIT(i));
    set_mod(g, 8, n - 8, 1); /* the dark module */
#undef BIT
}

static int mask_bit(int mask, int x, int y) {
    switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

static void apply_mask(Grid *g, int mask) {
    for (int y = 0; y < g->size; ++y)
        for (int x = 0; x < g->size; ++x)
            if (!g->func[y * g->size + x] && mask_bit(mask, x, y)) g->mod[y * g->size + x] ^= 1;
}

static long penalty(const Grid *g) {
    const int n = g->size;
    long score = 0;
    /* Runs of five or more of one color, rows then columns. */
    for (int pass = 0; pass < 2; ++pass)
        for (int a = 0; a < n; ++a) {
            int run = 0, color = -1;
            for (int b = 0; b < n; ++b) {
                const int c = pass ? get_mod(g, a, b) : get_mod(g, b, a);
                if (c == color) {
                    ++run;
                    if (run == 5) score += 3;
                    else if (run > 5) score += 1;
                } else {
                    color = c;
                    run = 1;
                }
            }
        }
    /* 2x2 blocks of one color. */
    for (int y = 0; y + 1 < n; ++y)
        for (int x = 0; x + 1 < n; ++x) {
            const int c = get_mod(g, x, y);
            if (c == get_mod(g, x + 1, y) && c == get_mod(g, x, y + 1) && c == get_mod(g, x + 1, y + 1)) score += 3;
        }
    /* Finder-like 1:1:3:1:1 with four light modules on one side. */
    static const int pat1[11] = {1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0};
    static const int pat2[11] = {0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1};
    for (int pass = 0; pass < 2; ++pass)
        for (int a = 0; a < n; ++a)
            for (int b = 0; b + 11 <= n; ++b) {
                int m1 = 1, m2 = 1;
                for (int k = 0; k < 11; ++k) {
                    const int c = pass ? get_mod(g, a, b + k) : get_mod(g, b + k, a);
                    if (c != pat1[k]) m1 = 0;
                    if (c != pat2[k]) m2 = 0;
                }
                score += 40 * (m1 + m2);
            }
    /* Dark share away from half. */
    long dark = 0;
    for (int i = 0; i < n * n; ++i) dark += g->mod[i];
    const long total = (long)n * n;
    long k = (labs(dark * 20 - total * 10) + total - 1) / total - 1;
    if (k > 0) score += k * 10;
    return score;
}

int qr_encode(const char *text, uint8_t *modules, int capacity, int *size_out) {
    const int len = text ? (int)strlen(text) : 0;
    int ver = 0;
    for (int v = 1; v <= 6; ++v) {
        const int data_cw = kTotal[v] - kEccPerBlock[v] * kBlocks[v];
        if (4 + 8 + len * 8 <= data_cw * 8) {
            ver = v;
            break;
        }
    }
    if (!ver) return 0;
    const int n = ver * 4 + 17;
    if (capacity < n * n) return 0;
    const int ecc = kEccPerBlock[ver], blocks = kBlocks[ver], total = kTotal[ver];
    const int data_cw = total - ecc * blocks, per_block = data_cw / blocks;

    /* Data codewords: mode 0100, 8-bit count, the bytes, terminator, padding. */
    uint8_t data[172];
    memset(data, 0, sizeof data);
    int bit = 0;
#define PUT(value, count)                                                                                              \
    do {                                                                                                               \
        for (int i_ = (count)-1; i_ >= 0; --i_, ++bit)                                                                 \
            if (((value) >> i_) & 1) data[bit >> 3] |= (uint8_t)(0x80 >> (bit & 7));                                  \
    } while (0)
    PUT(4, 4);
    PUT(len, 8);
    for (int i = 0; i < len; ++i) PUT((uint8_t)text[i], 8);
    const int cap_bits = data_cw * 8;
    const int term = cap_bits - bit < 4 ? cap_bits - bit : 4;
    bit += term;
    bit = (bit + 7) & ~7;
    for (int pad = 0xEC; bit < cap_bits; pad ^= 0xEC ^ 0x11) PUT(pad, 8);
#undef PUT

    /* Reed-Solomon per block, then interleaved. */
    uint8_t div[32], blk_ecc[4][32], all[172];
    rs_divisor(ecc, div);
    for (int b = 0; b < blocks; ++b) rs_remainder(data + b * per_block, per_block, div, ecc, blk_ecc[b]);
    int at = 0;
    for (int i = 0; i < per_block; ++i)
        for (int b = 0; b < blocks; ++b) all[at++] = data[b * per_block + i];
    for (int i = 0; i < ecc; ++i)
        for (int b = 0; b < blocks; ++b) all[at++] = blk_ecc[b][i];

    uint8_t func[41 * 41];
    Grid g = {n, modules, func};
    memset(modules, 0, (size_t)(n * n));
    memset(func, 0, sizeof func);
    for (int i = 0; i < n; ++i) {
        set_mod(&g, 6, i, i % 2 == 0);
        set_mod(&g, i, 6, i % 2 == 0);
    }
    draw_finder(&g, 3, 3);
    draw_finder(&g, n - 4, 3);
    draw_finder(&g, 3, n - 4);
    if (ver >= 2) draw_alignment(&g, 4 * ver + 10, 4 * ver + 10);
    draw_format(&g, 0); /* reserves the format areas */

    /* Zigzag placement from the bottom right, two columns at a time, skipping the timing column. */
    int i = 0;
    for (int right = n - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < n; ++vert)
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const int upward = ((right + 1) & 2) == 0;
                const int y = upward ? n - 1 - vert : vert;
                if (!func[y * n + x] && i < total * 8) {
                    modules[y * n + x] = (all[i >> 3] >> (7 - (i & 7))) & 1;
                    ++i;
                }
            }
    }

    /* The mask with the lowest penalty. */
    int best = 0;
    long best_score = -1;
    for (int m = 0; m < 8; ++m) {
        apply_mask(&g, m);
        draw_format(&g, m);
        const long s = penalty(&g);
        if (best_score < 0 || s < best_score) {
            best_score = s;
            best = m;
        }
        apply_mask(&g, m); /* undo */
    }
    apply_mask(&g, best);
    draw_format(&g, best);
    if (size_out) *size_out = n;
    return 1;
}
