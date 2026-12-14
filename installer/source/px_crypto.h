/* PS4NX installer: small crypto facade. Switch: libnx hardware AES/SHA + mbedtls bignum.
 * Host (tests): OpenSSL. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct { uint64_t opaque[64]; } px_sha256_ctx;
void px_sha256_init(px_sha256_ctx *c);
void px_sha256_update(px_sha256_ctx *c, const void *data, size_t len);
void px_sha256_final(px_sha256_ctx *c, uint8_t out[32]);
void px_sha256(const void *data, size_t len, uint8_t out[32]);
void px_hmac_sha256(const void *key, size_t klen, const void *msg, size_t mlen, uint8_t out[32]);

/* In place. */
void px_aes128_cbc_decrypt(const uint8_t key[16], const uint8_t iv[16], void *data, size_t len);
void px_aes128_ecb_encrypt_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);
/* XTS over whole sectors starting at `sector`. key = data key, tweak = tweak key.
 * nintendo: big-endian sector tweak (NCA headers); otherwise little-endian (PS4 PFS). */
void px_aes128_xts(const uint8_t key[16], const uint8_t tweak[16], uint64_t sector, size_t sector_size,
                   void *data, size_t len, int encrypt, int nintendo);
/* CTR: ctr is the counter block for the first byte of data (data must start 16-aligned). */
void px_aes128_ctr(const uint8_t key[16], const uint8_t ctr[16], void *data, size_t len);
/* RSA raw private op, returns PKCS#1 v1.5 type-2 payload length into out (0 on failure). */
size_t px_rsa_decrypt_pkcs1(const uint8_t c[256], const char *n_hex, const char *d_hex, uint8_t *out, size_t outsz);
void px_random(void *buf, size_t len);
