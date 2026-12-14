/* PS4NX: crypto backend on Mbed TLS, for the Android app (built with -DPX_CRYPTO_MBED). */
#if defined(PX_CRYPTO_MBED) && !defined(__SWITCH__)
#include "px_crypto.h"
#include <mbedtls/aes.h>
#include <mbedtls/bignum.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <stdlib.h>
#include <string.h>
#if defined(__ANDROID__) || defined(__APPLE__)
#define px_fill_random(b, n) arc4random_buf(b, n)
#else
#include <sys/random.h>
static void px_fill_random(void *b, size_t n) { uint8_t *p = b; while (n) { ssize_t r = getrandom(p, n, 0); if (r <= 0) break; p += r; n -= (size_t)r; } }
#endif

_Static_assert(sizeof(mbedtls_sha256_context) <= sizeof(px_sha256_ctx), "sha ctx");
void px_sha256_init(px_sha256_ctx *c) { mbedtls_sha256_context *x = (void *)c->opaque; mbedtls_sha256_init(x); mbedtls_sha256_starts(x, 0); }
void px_sha256_update(px_sha256_ctx *c, const void *d, size_t n) { mbedtls_sha256_update((void *)c->opaque, d, n); }
void px_sha256_final(px_sha256_ctx *c, uint8_t out[32]) { mbedtls_sha256_finish((void *)c->opaque, out); mbedtls_sha256_free((void *)c->opaque); }
void px_sha256(const void *d, size_t n, uint8_t out[32]) { mbedtls_sha256(d, n, out, 0); }
void px_hmac_sha256(const void *k, size_t kl, const void *m, size_t ml, uint8_t out[32]) {
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), k, kl, m, ml, out);
}
void px_aes128_cbc_decrypt(const uint8_t key[16], const uint8_t iv[16], void *d, size_t n) {
    mbedtls_aes_context c; uint8_t v[16]; memcpy(v, iv, 16);
    mbedtls_aes_init(&c); mbedtls_aes_setkey_dec(&c, key, 128);
    mbedtls_aes_crypt_cbc(&c, MBEDTLS_AES_DECRYPT, n & ~(size_t)15, v, d, d);
    mbedtls_aes_free(&c);
}
void px_aes128_ecb_encrypt_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    mbedtls_aes_context c; mbedtls_aes_init(&c); mbedtls_aes_setkey_enc(&c, key, 128);
    mbedtls_aes_crypt_ecb(&c, MBEDTLS_AES_ENCRYPT, in, out); mbedtls_aes_free(&c);
}
void px_aes128_xts(const uint8_t key[16], const uint8_t tweak[16], uint64_t sector, size_t ss, void *data, size_t len, int enc, int nin) {
    uint8_t k[32]; memcpy(k, key, 16); memcpy(k + 16, tweak, 16);
    mbedtls_aes_xts_context c; mbedtls_aes_xts_init(&c);
    if (enc) mbedtls_aes_xts_setkey_enc(&c, k, 256); else mbedtls_aes_xts_setkey_dec(&c, k, 256);
    uint8_t *p = data;
    for (size_t o = 0; o < len; o += ss, ++sector) {
        uint8_t unit[16] = {0};
        for (int i = 0; i < 8; ++i) { if (nin) unit[15 - i] = (uint8_t)(sector >> (8 * i)); else unit[i] = (uint8_t)(sector >> (8 * i)); }
        mbedtls_aes_crypt_xts(&c, enc ? MBEDTLS_AES_ENCRYPT : MBEDTLS_AES_DECRYPT, len - o < ss ? len - o : ss, unit, p + o, p + o);
    }
    mbedtls_aes_xts_free(&c);
}
void px_aes128_ctr(const uint8_t key[16], const uint8_t ctr[16], void *d, size_t n) {
    mbedtls_aes_context c; uint8_t nc[16], sb[16]; size_t off = 0; memcpy(nc, ctr, 16);
    mbedtls_aes_init(&c); mbedtls_aes_setkey_enc(&c, key, 128);
    mbedtls_aes_crypt_ctr(&c, n, &off, nc, sb, d, d); mbedtls_aes_free(&c);
}
size_t px_rsa_decrypt_pkcs1(const uint8_t c[256], const char *nh, const char *dh, uint8_t *out, size_t outsz) {
    mbedtls_mpi n, d, x, r; mbedtls_mpi_init(&n); mbedtls_mpi_init(&d); mbedtls_mpi_init(&x); mbedtls_mpi_init(&r);
    uint8_t m[256]; size_t len = 0;
    if (!mbedtls_mpi_read_string(&n, 16, nh) && !mbedtls_mpi_read_string(&d, 16, dh) &&
        !mbedtls_mpi_read_binary(&x, c, 256) && !mbedtls_mpi_exp_mod(&r, &x, &d, &n, NULL) &&
        !mbedtls_mpi_write_binary(&r, m, 256) && m[0] == 0 && m[1] == 2) {
        size_t i = 2; while (i < 256 && m[i]) ++i;
        if (i < 256) { len = 256 - i - 1; if (len > outsz) len = outsz; memcpy(out, m + i + 1, len); }
    }
    mbedtls_mpi_free(&n); mbedtls_mpi_free(&d); mbedtls_mpi_free(&x); mbedtls_mpi_free(&r);
    return len;
}
void px_random(void *b, size_t n) { px_fill_random(b, n); }
#endif
