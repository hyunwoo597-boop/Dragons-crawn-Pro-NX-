#pragma once
// Developer signature for abnormal-stat trade items, format 11.
//
// A proposal containing an abnormal item is only honoured when it carries an
// ECDSA P-256 signature over trade::signature_message(...) made with the
// developer private key. Signing happens only on a device that has the
// key file (<runtime root>/dev_trade_key.pem or .der); verification uses
// the public key embedded below.
//
// Release key: the embedded public key is Luka's (made on his own device; the private key
// never left it). A leaked private key means a new keypair and a new build.
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/pk.h"
#include "mbedtls/sha256.h"
#include "net/crypto.h"

namespace dcp::trade_sig {

// Uncompressed P-256 point (0x04 || X || Y) of Luka's release key (replaced 2026-12-15 at his request).
inline constexpr std::array<uint8_t, 65> kDevTradePubKey = {
    0x04,
    0x12,0xc2,0x67,0xf0,0x92,0xf1,0x7e,0x19,0x56,0xdb,0x9a,0x9d,0x02,0x30,0x54,0x38,
    0x07,0x41,0xc4,0x4b,0x33,0x09,0x9a,0x30,0x7e,0xf4,0x7d,0xbc,0x00,0x67,0x48,0x65,
    0x72,0xa3,0x3e,0xe7,0xa7,0xd2,0x43,0x6b,0x5a,0xcd,0x62,0x64,0xe3,0x6f,0x4a,0x83,
    0xb2,0x53,0x74,0xae,0x73,0x75,0x6d,0xa5,0x4a,0xf5,0xeb,0x52,0xd5,0xa3,0x2e,0x93,
};

inline int rng_bytes(void*, unsigned char* out, size_t len) {
    return net::random_bytes(out, len) ? 0 : MBEDTLS_ERR_ECP_RANDOM_FAILED;
}

// Verify a DER ECDSA signature over the 32-byte message digest.
inline bool verify(const std::array<uint8_t, 32>& digest,
                   const uint8_t* sig, size_t sig_len) {
    if (!sig || sig_len < 8 || sig_len > 80) return false;
    mbedtls_ecdsa_context ctx;
    mbedtls_ecdsa_init(&ctx);
    bool ok = false;
    if (mbedtls_ecp_group_load(&ctx.grp, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
        mbedtls_ecp_point_read_binary(&ctx.grp, &ctx.Q,
                                      kDevTradePubKey.data(),
                                      kDevTradePubKey.size()) == 0 &&
        mbedtls_ecp_check_pubkey(&ctx.grp, &ctx.Q) == 0) {
        ok = mbedtls_ecdsa_read_signature(&ctx, digest.data(), digest.size(),
                                          sig, sig_len) == 0;
    }
    mbedtls_ecdsa_free(&ctx);
    return ok;
}

// Sign the digest with a PEM/DER private key file's contents.
// Returns the DER signature, or empty on any failure.
inline std::vector<uint8_t> sign(const std::array<uint8_t, 32>& digest,
                                 const uint8_t* key, size_t key_len) {
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    std::vector<uint8_t> out;
    // mbedtls wants a NUL-terminated buffer for PEM.
    std::vector<uint8_t> buf(key, key + key_len);
    buf.push_back(0);
    if (mbedtls_pk_parse_key(&pk, buf.data(), buf.size(), nullptr, 0) == 0 &&
        mbedtls_pk_get_type(&pk) == MBEDTLS_PK_ECKEY) {
        unsigned char sig[MBEDTLS_PK_SIGNATURE_MAX_SIZE];
        size_t sig_len = 0;
        if (mbedtls_pk_sign(&pk, MBEDTLS_MD_SHA256, digest.data(), digest.size(),
                            sig, &sig_len, rng_bytes, nullptr) == 0)
            out.assign(sig, sig + sig_len);
    }
    mbedtls_pk_free(&pk);
    return out;
}

} // namespace dcp::trade_sig
