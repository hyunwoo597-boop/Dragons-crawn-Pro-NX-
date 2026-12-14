#if !defined(__SWITCH__) && !defined(PX_CRYPTO_MBED)
#include "px_crypto.h"
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>
#include <openssl/bn.h>
#include <openssl/rand.h>
#include <string.h>
#include <stdlib.h>

void px_sha256_init(px_sha256_ctx *c) { SHA256_Init((SHA256_CTX *)c->opaque); }
void px_sha256_update(px_sha256_ctx *c, const void *d, size_t n) { SHA256_Update((SHA256_CTX *)c->opaque, d, n); }
void px_sha256_final(px_sha256_ctx *c, uint8_t out[32]) { SHA256_Final(out, (SHA256_CTX *)c->opaque); }
void px_sha256(const void *d, size_t n, uint8_t out[32]) { SHA256(d, n, out); }
void px_hmac_sha256(const void *k, size_t kl, const void *m, size_t ml, uint8_t out[32]) {
    unsigned int len = 32; HMAC(EVP_sha256(), k, (int)kl, m, ml, out, &len);
}
static void evp(const EVP_CIPHER *c, const uint8_t *key, const uint8_t *iv, void *data, size_t len, int enc) {
    EVP_CIPHER_CTX *x = EVP_CIPHER_CTX_new(); int o = 0;
    EVP_CipherInit_ex(x, c, NULL, key, iv, enc);
    EVP_CIPHER_CTX_set_padding(x, 0);
    EVP_CipherUpdate(x, data, &o, data, (int)len);
    EVP_CIPHER_CTX_free(x);
}
void px_aes128_cbc_decrypt(const uint8_t key[16], const uint8_t iv[16], void *d, size_t n) { evp(EVP_aes_128_cbc(), key, iv, d, n & ~(size_t)15, 0); }
void px_aes128_ecb_encrypt_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    memcpy(out, in, 16); evp(EVP_aes_128_ecb(), key, NULL, out, 16, 1);
}
void px_aes128_xts(const uint8_t key[16], const uint8_t tweak[16], uint64_t sector, size_t ss, void *data, size_t len, int enc, int nin) {
    uint8_t k[32], iv[16]; memcpy(k, key, 16); memcpy(k + 16, tweak, 16);
    uint8_t *p = data;
    for (size_t o = 0; o < len; o += ss, ++sector) {
        memset(iv, 0, 16);
        for (int i = 0; i < 8; ++i) { if (nin) iv[15 - i] = (uint8_t)(sector >> (8 * i)); else iv[i] = (uint8_t)(sector >> (8 * i)); }
        evp(EVP_aes_128_xts(), k, iv, p + o, len - o < ss ? len - o : ss, enc);
    }
}
void px_aes128_ctr(const uint8_t key[16], const uint8_t ctr[16], void *d, size_t n) { evp(EVP_aes_128_ctr(), key, ctr, d, n, 1); }
size_t px_rsa_decrypt_pkcs1(const uint8_t c[256], const char *nh, const char *dh, uint8_t *out, size_t outsz) {
    BIGNUM *n = NULL, *d = NULL, *x = BN_bin2bn(c, 256, NULL), *r = BN_new(); BN_CTX *ctx = BN_CTX_new();
    BN_hex2bn(&n, nh); BN_hex2bn(&d, dh);
    BN_mod_exp(r, x, d, n, ctx);
    uint8_t m[256]; BN_bn2binpad(r, m, 256);
    BN_free(n); BN_free(d); BN_free(x); BN_free(r); BN_CTX_free(ctx);
    if (m[0] != 0 || m[1] != 2) return 0;
    size_t i = 2; while (i < 256 && m[i]) ++i;
    if (i >= 256) return 0;
    size_t len = 256 - i - 1; if (len > outsz) len = outsz;
    memcpy(out, m + i + 1, len); return len;
}
void px_random(void *b, size_t n) { RAND_bytes(b, (int)n); }
#endif
