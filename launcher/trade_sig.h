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

// Uncompressed P-256 point (0x04 || X || Y) of Luka's release key: the keypair he made himself, so the private
// key is only on his own device.
inline constexpr std::array<uint8_t, 65> kDevTradePubKey = {
    0x04,
    0xf4,0x8c,0xd7,0x12,0x09,0x06,0x41,0x91,0xf0,0xcd,0x08,0xa1,0x31,0xda,0xb8,0x0b,
    0x7d,0x4f,0x59,0x86,0xd5,0xa9,0x4b,0x73,0x12,0x67,0x70,0x21,0x68,0xcd,0x3e,0x96,
    0xc1,0xa1,0x7b,0x56,0x14,0xbc,0x3a,0x13,0x72,0x02,0x8e,0x92,0x85,0xc2,0xa3,0xc2,
    0x07,0x95,0x6a,0x46,0xeb,0x57,0x44,0x45,0xce,0x27,0xd7,0x44,0x1c,0x96,0x64,0x23,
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
