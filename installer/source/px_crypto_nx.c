#ifdef __SWITCH__
#include "px_crypto.h"
#include <switch.h>
#include <mbedtls/bignum.h>
#include <string.h>

_Static_assert(sizeof(Sha256Context) <= sizeof(px_sha256_ctx), "sha ctx");
void px_sha256_init(px_sha256_ctx *c) { sha256ContextCreate((Sha256Context *)c->opaque); }
void px_sha256_update(px_sha256_ctx *c, const void *d, size_t n) { sha256ContextUpdate((Sha256Context *)c->opaque, d, n); }
void px_sha256_final(px_sha256_ctx *c, uint8_t out[32]) { sha256ContextGetHash((Sha256Context *)c->opaque, out); }
void px_sha256(const void *d, size_t n, uint8_t out[32]) { sha256CalculateHash(out, d, n); }
void px_hmac_sha256(const void *k, size_t kl, const void *m, size_t ml, uint8_t out[32]) { hmacSha256CalculateMac(out, k, kl, m, ml); }
void px_aes128_cbc_decrypt(const uint8_t key[16], const uint8_t iv[16], void *d, size_t n) {
    Aes128CbcContext c; aes128CbcContextCreate(&c, key, iv, false); aes128CbcDecrypt(&c, d, d, n & ~(size_t)15);
}
void px_aes128_ecb_encrypt_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    Aes128Context c; aes128ContextCreate(&c, key, true); aes128EncryptBlock(&c, out, in);
}
void px_aes128_xts(const uint8_t key[16], const uint8_t tweak[16], uint64_t sector, size_t ss, void *data, size_t len, int enc, int nin) {
    Aes128XtsContext c; aes128XtsContextCreate(&c, key, tweak, enc != 0);
    uint8_t *p = data;
    for (size_t o = 0; o < len; o += ss, ++sector) {
        size_t n = len - o < ss ? len - o : ss;
        aes128XtsContextResetSector(&c, sector, nin != 0);
        if (enc) aes128XtsEncrypt(&c, p + o, p + o, n); else aes128XtsDecrypt(&c, p + o, p + o, n);
    }
}
void px_aes128_ctr(const uint8_t key[16], const uint8_t ctr[16], void *d, size_t n) {
    Aes128CtrContext c; aes128CtrContextCreate(&c, key, ctr); aes128CtrCrypt(&c, d, d, n);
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
void px_random(void *b, size_t n) { randomGet(b, n); }
#endif
