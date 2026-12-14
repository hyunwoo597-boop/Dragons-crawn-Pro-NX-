#include <array>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "crypto.h"
#include "net/addr.h"
#include "net/connection_test.h"
#include "net/crypto.h"
#include "net/identity.h"
#include "net/json.h"
#include "net/lobby_link.h"
#include "net/online_config.h"
#include "net/online_version.h"
#include "net/peer_socket.h"
#include "net/relay_ends.h"
#include "net/session_watch.h"
#include "net/stun.h"
#include "net/upnp.h"

namespace trg {
FILE* OpenFile(const std::string& path, const char* mode) { return std::fopen(path.c_str(), mode); }
bool RemoveFile(const std::string& path) { return std::remove(path.c_str()) == 0; }
bool MoveFileOver(const std::string& from, const std::string& to) {
    std::remove(to.c_str());
    return std::rename(from.c_str(), to.c_str()) == 0;
}
} // namespace trg

#define u128 nx_u128
extern "C" {
#include <switch/crypto/sha256.h>
}
#undef u128

namespace dcp::crypto {
struct Sha256Stream::Impl {
    Sha256Context ctx{};
};
Sha256Stream::Sha256Stream() : impl_(std::make_unique<Impl>()) {
    sha256ContextCreate(&impl_->ctx);
}
Sha256Stream::~Sha256Stream() = default;
bool Sha256Stream::Update(const void* data, size_t size) {
    if (!impl_) return false;
    sha256ContextUpdate(&impl_->ctx, data, size);
    return true;
}
bool Sha256Stream::Finish(uint8_t (&digest)[32]) {
    if (!impl_) return false;
    sha256ContextGetHash(&impl_->ctx, digest);
    return true;
}

struct AesKey::Impl {};
AesKey::AesKey() = default;
AesKey::~AesKey() = default;
bool AesKey::Init(AesMode, const uint8_t*) { return false; }
bool AesKey::Encrypt(uint8_t*, size_t, uint8_t*) { return false; }
bool AesKey::Decrypt(uint8_t*, size_t, uint8_t*) { return false; }
} // namespace dcp::crypto

// PS4NX: the network itself (dcp::net) is the real library now (src/net, Mbed TLS for wss://).

namespace DcpUltrawide {
bool SideMaskWanted() { return false; }
} // namespace DcpUltrawide

extern "C" {
int dcp_build_boot_image(const char*, const char*, const char*, char*, size_t) { return 0; }
int dcp_custom_appearance(const char*) { return 0; }
void dcp_remote_appearance_clear(void) {}
const void* dcp_remote_appearance_of(uint64_t) { return nullptr; }
uint64_t dcp_remote_appearance_serial(void) { return 0; }
void dcp_remote_appearance_set(uint64_t, const void*, size_t) {}
void dcp_remote_appearance_start(const char*, const char*) {}
void dcp_activate_text_language(const char*) {}
int dcp_text_composed_glyphs(const char*, const char*, void*, size_t) { return 0; }
int dcp_text_cyrillic_cells(const char*, const char*, void*, size_t) { return 0; }
int dcp_text_cyrillic_metrics(const char*, const char*, void*, size_t) { return 0; }
int dcp_text_default_bone(const char*, void*, size_t) { return 0; }
int dcp_text_font_probe(const char*, void*, size_t) { return 0; }
int dcp_text_native_default_bone(const char*, void*, size_t) { return 0; }
int dcp_text_stage_overlay(const char*, const char*, void*, size_t) { return 0; }
int dcp_text_translation(const char*, const char*, void*, size_t) { return 0; }
}
