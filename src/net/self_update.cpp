// PS4NX: the runtime's own updater (see self_update.h). HTTPS GET over a blocking socket with Mbed TLS against the
// built-in Mozilla roots; GitHub answers the release download with redirects to its asset host, which are followed.
#include "net/self_update.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include <filesystem>
#ifdef __SWITCH__
#include <switch.h>
#include <zlib.h>
#endif
#include <mutex>
#include <string>
#include <thread>

#ifdef DCP_NET_MBEDTLS
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include <mbedtls/version.h>
#include <mbedtls/x509_crt.h>

#include "net/background.h"
#include "net/crypto.h"
#endif

namespace {

constexpr const char* kRepo = "https://raw.githubusercontent.com/hyunwoo597-boop/Dragons-Cruwn-for-Switch-/main/";
constexpr const char* kTarget = "sdmc:/atmosphere/contents/01C9940004FC2000/exefs/main";

std::mutex mutex;
std::atomic<int> state{SELF_UPDATE_IDLE};
std::atomic<int> percent{0};
std::string detail;
bool running = false;
int active_kind = 0;
// PS4NX: what is already known per kind (0 the port, 1 game data 1.02) when no update ran this session: UP_TO_DATE
// from the System tab's quiet check, so the menu shows Done instead of A.
std::atomic<int> known[2]{SELF_UPDATE_IDLE, SELF_UPDATE_IDLE};
bool checked = false;
bool quiet_running = false;
thread_local std::string last_step; // the host and step a failure happened at, for the log (the mod list has its own thread)
void Finish(int s, const std::string& text) {
    std::printf("Update: %s%s%s\n", s == SELF_UPDATE_FAILED ? "failed: " : s == SELF_UPDATE_DONE ? "installed " : "up to date: ",
                text.c_str(), last_step.empty() ? "" : (" (" + last_step + ")").c_str());
    std::scoped_lock lock{mutex};
    detail = text;
    state.store(s);
    if (s == SELF_UPDATE_UP_TO_DATE) known[active_kind ? 1 : 0].store(s);
    running = false;
}

#ifdef DCP_NET_MBEDTLS
mbedtls_x509_crt* Roots() {
    static mbedtls_x509_crt* roots = [] {
        static const char kBundle[] =
#include "net/ca_bundle_pem.inc"
            ;
        auto* chain = new mbedtls_x509_crt;
        mbedtls_x509_crt_init(chain);
        if (mbedtls_x509_crt_parse(chain, reinterpret_cast<const unsigned char*>(kBundle), sizeof(kBundle)) < 0) {
            mbedtls_x509_crt_free(chain);
            delete chain;
            return static_cast<mbedtls_x509_crt*>(nullptr);
        }
        return chain;
    }();
    return roots;
}

constexpr int MBEDTLS_ERR_NET_SEND_FAILED_COMPAT = -0x004E;
constexpr int MBEDTLS_ERR_NET_RECV_FAILED_COMPAT = -0x004C;

int Random(void*, unsigned char* out, size_t size) { return dcp::net::random_bytes(out, size) ? 0 : -1; }
int Send(void* context, const unsigned char* data, size_t size) {
    const ssize_t n = ::send(*static_cast<int*>(context), data, size, 0);
    return n >= 0 ? int(n) : MBEDTLS_ERR_NET_SEND_FAILED_COMPAT;
}
int Receive(void* context, unsigned char* out, size_t size) {
    const ssize_t n = ::recv(*static_cast<int*>(context), out, size, 0);
    if (n > 0) return int(n);
    return n == 0 ? MBEDTLS_ERR_SSL_CONN_EOF : MBEDTLS_ERR_NET_RECV_FAILED_COMPAT;
}

// One HTTPS connection, read through a small buffer so headers and chunk sizes can be read as lines.
class Https {
public:
    ~Https() {
        if (open_) mbedtls_ssl_close_notify(&ssl_);
        mbedtls_ssl_free(&ssl_);
        mbedtls_ssl_config_free(&config_);
        if (fd_ >= 0) ::close(fd_);
    }

    bool Connect(const std::string& host, std::string* error) {
        mbedtls_ssl_init(&ssl_);
        mbedtls_ssl_config_init(&config_);
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* found = nullptr;
        last_step = host + " lookup";
        if (getaddrinfo(host.c_str(), "443", &hints, &found) != 0 || !found) {
            *error = "No internet connection";
            return false;
        }
        for (const addrinfo* p = found; p && fd_ < 0; p = p->ai_next) {
            fd_ = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
            if (fd_ < 0) continue;
            timeval tv{20, 0};
            setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            setsockopt(fd_, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            if (::connect(fd_, p->ai_addr, p->ai_addrlen) != 0) {
                ::close(fd_);
                fd_ = -1;
            }
        }
        freeaddrinfo(found);
        if (fd_ < 0) {
            last_step = host + " connect errno " + std::to_string(errno);
            *error = "Could not connect to the server";
            return false;
        }
        mbedtls_x509_crt* roots = Roots();
        if (!roots ||
            mbedtls_ssl_config_defaults(&config_, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT)) {
            *error = "TLS setup failed";
            return false;
        }
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
        mbedtls_ssl_conf_min_tls_version(&config_, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_max_tls_version(&config_, MBEDTLS_SSL_VERSION_TLS1_2);
#else
        mbedtls_ssl_conf_min_version(&config_, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
#endif
        mbedtls_ssl_conf_authmode(&config_, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&config_, roots, nullptr);
        mbedtls_ssl_conf_rng(&config_, Random, nullptr);
        if (mbedtls_ssl_setup(&ssl_, &config_) || mbedtls_ssl_set_hostname(&ssl_, host.c_str())) {
            *error = "TLS setup failed";
            return false;
        }
        mbedtls_ssl_set_bio(&ssl_, &fd_, Send, Receive, nullptr);
        int r;
        while ((r = mbedtls_ssl_handshake(&ssl_)) != 0) {
            if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) {
                char code[48];
                std::snprintf(code, sizeof(code), "%s handshake -0x%04x", host.c_str(), unsigned(-r));
                last_step = code;
                *error = "Secure connection failed";
                return false;
            }
        }
        open_ = true;
        return true;
    }

    bool Write(const std::string& text) {
        size_t done = 0;
        while (done < text.size()) {
            const int r = mbedtls_ssl_write(&ssl_, reinterpret_cast<const unsigned char*>(text.data() + done),
                                            text.size() - done);
            if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (r <= 0) return false;
            done += size_t(r);
        }
        return true;
    }

    // Bytes into the buffer; false at the end of the stream or on an error.
    bool Fill() {
        if (at_ < have_) return true;
        for (;;) {
            const int r = mbedtls_ssl_read(&ssl_, buffer_, sizeof(buffer_));
            if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (r <= 0) return false;
            at_ = 0;
            have_ = size_t(r);
            return true;
        }
    }

    bool Line(std::string* line) {
        line->clear();
        while (Fill()) {
            const char c = char(buffer_[at_++]);
            if (c == '\n') {
                if (!line->empty() && line->back() == '\r') line->pop_back();
                return true;
            }
            if (line->size() > 8192) return false;
            line->push_back(c);
        }
        return false;
    }

    // Up to `size` bytes (all that are left when size is ~0) to `sink`; false when the stream ended early.
    template <typename Sink>
    bool Body(uint64_t size, Sink&& sink) {
        while (size) {
            if (!Fill()) return size == ~0ull;
            const size_t n = size_t(std::min<uint64_t>(size, have_ - at_));
            if (!sink(buffer_ + at_, n)) return false;
            at_ += n;
            if (size != ~0ull) size -= n;
        }
        return true;
    }

private:
    mbedtls_ssl_context ssl_;
    mbedtls_ssl_config config_;
    int fd_ = -1;
    bool open_ = false;
    unsigned char buffer_[16384];
    size_t at_ = 0, have_ = 0;
};

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// GET with redirects. `on_size` hears the body's length (~0 when unknown) before `sink` gets the bytes.
template <typename OnSize, typename Sink>
bool Get(std::string url, OnSize&& on_size, Sink&& sink, std::string* error) {
    for (int hop = 0; hop < 8; ++hop) {
        if (url.rfind("https://", 0) != 0) {
            *error = "Unexpected address";
            return false;
        }
        const size_t slash = url.find('/', 8);
        const std::string host = url.substr(8, slash == std::string::npos ? std::string::npos : slash - 8);
        const std::string path = slash == std::string::npos ? "/" : url.substr(slash);
        auto connection = std::make_unique<Https>(); // the TLS state and the buffer stay off the thread's stack
        Https& https = *connection;
        if (!https.Connect(host, error)) return false;
        if (!https.Write("GET " + path + " HTTP/1.1\r\nHost: " + host +
                         "\r\nUser-Agent: PS4NX-updater\r\nAccept: */*\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n")) {
            *error = "Request failed";
            return false;
        }
        std::string line;
        if (!https.Line(&line) || line.size() < 12) {
            *error = "No answer from the server";
            return false;
        }
        const int status = std::atoi(line.c_str() + 9);
        last_step = host + " HTTP " + std::to_string(status);
        std::string location;
        uint64_t length = ~0ull;
        bool chunked = false;
        while (https.Line(&line) && !line.empty()) {
            const size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            const std::string key = Lower(line.substr(0, colon));
            std::string value = line.substr(colon + 1);
            while (!value.empty() && value.front() == ' ') value.erase(0, 1);
            if (key == "location") location = value;
            else if (key == "content-length") length = std::strtoull(value.c_str(), nullptr, 10);
            else if (key == "transfer-encoding") chunked = Lower(value).find("chunked") != std::string::npos;
        }
        if (status >= 300 && status < 400 && !location.empty()) {
            url = location[0] == '/' ? "https://" + host + location : location;
            continue;
        }
        if (status != 200) {
            *error = status == 404 ? "No release published yet" : "Server answered " + std::to_string(status);
            return false;
        }
        if (!chunked) {
            on_size(length);
            if (!https.Body(length, sink)) {
                if (error->empty()) *error = "Download interrupted";
                return false;
            }
            return true;
        }
        on_size(~0ull);
        for (;;) {
            if (!https.Line(&line)) {
                *error = "Download interrupted";
                return false;
            }
            const uint64_t n = std::strtoull(line.c_str(), nullptr, 16);
            if (n == 0) return true;
            if (!https.Body(n, sink) || !https.Line(&line)) {
                if (error->empty()) *error = "Download interrupted";
                return false;
            }
        }
    }
    *error = "Too many redirects";
    return false;
}

std::string Hex(const unsigned char* d, size_t n) {
    static const char* k = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) s += k[d[i] >> 4], s += k[d[i] & 15];
    return s;
}

#ifdef __SWITCH__
#include "game_update_102.inc"
#endif

// CI uses monotonically increasing numeric tags, independent of the displayed product version.
bool BuildNumber(const std::string& tag, unsigned long long* number) {
    if (tag.rfind("ps4nx-", 0) != 0 || tag.size() <= 6 || tag.size() > 15) return false;
    unsigned long long value = 0;
    for (size_t i = 6; i < tag.size(); ++i) {
        if (tag[i] < '0' || tag[i] > '9') return false;
        value = value * 10 + static_cast<unsigned>(tag[i] - '0');
    }
    if (!value) return false;
    *number = value;
    return true;
}

struct Manifest {
    std::string tag, sha;
    unsigned long long size = 0;
    unsigned long long build = 0;
};

bool ParseManifest(const std::string& text, Manifest* result) {
    char tag[64] = {}, sha[80] = {}, extra = 0;
    unsigned long long size = 0, build = 0;
    if (std::sscanf(text.c_str(), "%63s %llu %79s %c", tag, &size, sha, &extra) != 3 ||
        !BuildNumber(tag, &build) || size < (1ull << 20) || size > (512ull << 20) ||
        std::strlen(sha) != 64) return false;
    for (const char* p = sha; *p; ++p)
        if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F'))) return false;
    result->tag = tag;
    result->sha = Lower(sha);
    result->size = size;
    result->build = build;
    return true;
}

bool ReadManifest(Manifest* manifest, std::string* error) {
    std::string version;
    if (!Get(std::string(kRepo) + "version.txt", [](uint64_t) {},
             [&](const unsigned char* d, size_t n) {
                 if (n >= 4096 || version.size() >= 4096 - n) return false;
                 version.append(reinterpret_cast<const char*>(d), n);
                 return true;
             }, error)) return false;
    if (!ParseManifest(version, manifest)) {
        *error = "The release has no valid version.txt";
        return false;
    }
    return true;
}

// PS4NX: what changed in the build that was just installed. Kept on the SD card so the first start on the new
// build can show it once; the fetch is best effort and never fails the update.
constexpr const char* kNotesPath = "sdmc:/switch/ps4nx/update_notes.txt";

void SaveUpdateNotes(const std::string& tag) {
    std::remove(kNotesPath); // never leave an older build's notes behind
    std::string notes;
    std::string error;
    if (!Get(std::string(kRepo) + "notes.txt", [](uint64_t) {},
             [&](const unsigned char* d, size_t n) {
                 if (n >= 8192 || notes.size() + n >= 8192) return false;
                 notes.append(reinterpret_cast<const char*>(d), n);
                 return true;
             },
             &error) ||
        notes.empty()) {
        return;
    }
    std::error_code dir_error;
    std::filesystem::create_directories(std::filesystem::path(kNotesPath).parent_path(), dir_error);
    FILE* out = std::fopen(kNotesPath, "wb");
    if (!out) return;
    const std::string head = tag + "\n";
    const bool written = std::fwrite(head.data(), 1, head.size(), out) == head.size() &&
                         std::fwrite(notes.data(), 1, notes.size(), out) == notes.size();
    if (std::fclose(out) != 0 || !written) std::remove(kNotesPath);
}

void Run(std::string current) {
    std::string error;
    Manifest manifest;
    if (!ReadManifest(&manifest, &error)) {
        Finish(SELF_UPDATE_FAILED, error);
        return;
    }
    unsigned long long installed = 0;
    if (!BuildNumber(current, &installed) && current != "local") {
        Finish(SELF_UPDATE_FAILED, "Invalid installed build tag");
        return;
    }
    if (installed >= manifest.build) {
        Finish(SELF_UPDATE_UP_TO_DATE, current);
        return;
    }
    const std::string& tag = manifest.tag;
    const unsigned long long size = manifest.size;
    std::error_code dir_error;
    std::filesystem::create_directories(std::filesystem::path(kTarget).parent_path(), dir_error);
    if (dir_error) {
        Finish(SELF_UPDATE_FAILED, "Could not create the update folder on the SD card");
        return;
    }
    state.store(SELF_UPDATE_DOWNLOADING);
    const std::string temp = std::string(kTarget) + ".new";
    FILE* out = std::fopen(temp.c_str(), "wb");
    if (!out) {
        Finish(SELF_UPDATE_FAILED, "Could not write to the SD card");
        return;
    }
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
    mbedtls_sha256_starts(&hash, 0);
#else
    mbedtls_sha256_starts_ret(&hash, 0);
#endif
    uint64_t got = 0;
    bool write_failed = false;
    // The digest-qualified URL avoids reusing a stale cached binary for a different manifest.
    const bool ok = Get(std::string(kRepo) + "main?sha256=" + manifest.sha, [](uint64_t) {},
                        [&](const unsigned char* d, size_t n) {
                            if (got > size || n > size - got) {
                                error = "The download was damaged; try again";
                                return false;
                            }
                            if (std::fwrite(d, 1, n, out) != n) {
                                write_failed = true;
                                return false;
                            }
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
                            mbedtls_sha256_update(&hash, d, n);
#else
                            mbedtls_sha256_update_ret(&hash, d, n);
#endif
                            got += n;
                            percent.store(int(got * 100 / size > 100 ? 100 : got * 100 / size));
                            return got <= size;
                        },
                        &error);
    unsigned char digest[32];
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
    mbedtls_sha256_finish(&hash, digest);
#else
    mbedtls_sha256_finish_ret(&hash, digest);
#endif
    mbedtls_sha256_free(&hash);
    const bool closed = std::fclose(out) == 0;
    if (!ok || !closed || write_failed) {
        std::remove(temp.c_str());
        Finish(SELF_UPDATE_FAILED, write_failed || !closed ? "Could not write to the SD card" : error);
        return;
    }
    if (got != size || manifest.sha != Hex(digest, sizeof(digest))) {
        std::remove(temp.c_str());
        Finish(SELF_UPDATE_FAILED, "The download was damaged; try again");
        return;
    }
    // Verify the expected executable format before touching the installed runtime.
    char magic[4] = {};
    FILE* verify = std::fopen(temp.c_str(), "rb");
    const bool valid_nso = verify && std::fread(magic, 1, sizeof(magic), verify) == sizeof(magic) &&
                           std::memcmp(magic, "NSO0", sizeof(magic)) == 0;
    if (verify) std::fclose(verify);
    if (!valid_nso) {
        std::remove(temp.c_str());
        Finish(SELF_UPDATE_FAILED, "The download was damaged; try again");
        return;
    }
    const std::string old = std::string(kTarget) + ".old";
    struct stat existing;
    const bool had_target = stat(kTarget, &existing) == 0;
    if (had_target && std::remove(old.c_str()) != 0 && errno != ENOENT) {
        std::remove(temp.c_str());
        Finish(SELF_UPDATE_FAILED, "Could not clear the previous update backup");
        return;
    }
    if (had_target && std::rename(kTarget, old.c_str()) != 0) {
        std::remove(temp.c_str());
        Finish(SELF_UPDATE_FAILED, "Could not back up the installed update");
        return;
    }
    if (std::rename(temp.c_str(), kTarget) != 0) {
        if (had_target && std::rename(old.c_str(), kTarget) != 0) {
            std::remove(temp.c_str());
            Finish(SELF_UPDATE_FAILED, "Update failed; restore main.old to main on the SD card");
            return;
        }
        std::remove(temp.c_str());
        Finish(SELF_UPDATE_FAILED, "Could not replace the file on the SD card");
        return;
    }
    if (had_target) std::remove(old.c_str());
    SaveUpdateNotes(tag);
    Finish(SELF_UPDATE_DONE, tag);
}

// The System update row checks the runtime only. Game data has its own explicit update path.
void QuietCheck(std::string current) {
    Manifest manifest;
    std::string error;
    unsigned long long installed = 0;
    if (ReadManifest(&manifest, &error) &&
        (BuildNumber(current, &installed) || current == "local")) {
        known[0].store(installed >= manifest.build ? SELF_UPDATE_UP_TO_DATE : SELF_UPDATE_AVAILABLE);
    }
#ifdef __SWITCH__
    const std::string boot = FileHash("romfs:/game/boot.bin");
    if (boot == kBootSha) known[1].store(SELF_UPDATE_UP_TO_DATE);
    else if (boot == kBaseSha) known[1].store(SELF_UPDATE_AVAILABLE);
#endif
    std::scoped_lock lock{mutex};
    running = false;
    quiet_running = false;
}
#endif

} // namespace

#ifdef DCP_NET_MBEDTLS
bool https_read_text(const std::string& url, size_t limit, std::string* text, std::string* error) {
    text->clear();
    return Get(url, [](uint64_t) {},
               [&](const unsigned char* d, size_t n) {
                   if (n > limit - text->size()) {
                       *error = "Unexpected answer from the server";
                       return false;
                   }
                   text->append(reinterpret_cast<const char*>(d), n);
                   return true;
               },
               error);
}

bool https_download_file(const std::string& url, const std::string& path, uint64_t size, const std::string& sha,
                         std::atomic<int>* percent_out, std::string* error) {
    FILE* out = std::fopen(path.c_str(), "wb");
    if (!out) {
        *error = "Could not write to the SD card";
        return false;
    }
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
    mbedtls_sha256_starts(&hash, 0);
#else
    mbedtls_sha256_starts_ret(&hash, 0);
#endif
    uint64_t got = 0;
    bool write_failed = false;
    const bool ok = Get(url, [](uint64_t) {},
                        [&](const unsigned char* d, size_t n) {
                            if (n > size - got) {
                                *error = "The download was damaged; try again";
                                return false;
                            }
                            if (std::fwrite(d, 1, n, out) != n) {
                                write_failed = true;
                                return false;
                            }
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
                            mbedtls_sha256_update(&hash, d, n);
#else
                            mbedtls_sha256_update_ret(&hash, d, n);
#endif
                            got += n;
                            if (percent_out) percent_out->store(int(got * 100 / size));
                            return true;
                        },
                        error);
    unsigned char digest[32];
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
    mbedtls_sha256_finish(&hash, digest);
#else
    mbedtls_sha256_finish_ret(&hash, digest);
#endif
    mbedtls_sha256_free(&hash);
    if (std::fclose(out) != 0) write_failed = true;
    if (write_failed) *error = "Could not write to the SD card";
    else if (ok && (got != size || Hex(digest, sizeof(digest)) != sha)) *error = "The download was damaged; try again";
    else if (ok) return true;
    std::remove(path.c_str());
    return false;
}
#else
bool https_read_text(const std::string&, size_t, std::string*, std::string* error) {
    *error = "Not available";
    return false;
}
bool https_download_file(const std::string&, const std::string&, uint64_t, const std::string&, std::atomic<int>*,
                         std::string* error) {
    *error = "Not available";
    return false;
}
#endif

extern "C" void self_update_start(const char* current_tag, int game_data) {
    std::scoped_lock lock{mutex};
    if (running) return;
    active_kind=game_data;
#ifdef DCP_NET_MBEDTLS
    #ifdef __SWITCH__
    if (!envIsNso()) {
        state.store(SELF_UPDATE_NOT_INSTALLED);
        detail.clear();
        return;
    }
    #endif
    running = true;
    last_step.clear();
    percent.store(0);
    detail.clear();
    state.store(SELF_UPDATE_CHECKING);
    // Horizon has no pthread_detach: std::thread::detach() throws and ends the game.
    #ifdef __SWITCH__
    if (game_data) {
        dcp::net::run_detached([] { GameUpdate102(); });
        return;
    }
#endif
    dcp::net::run_detached([tag = std::string(current_tag ? current_tag : "")] { Run(tag); });
#else
    (void)current_tag;
    state.store(SELF_UPDATE_NOT_INSTALLED);
#endif
}

extern "C" void self_update_quiet_check(const char* current_tag) {
#if defined(DCP_NET_MBEDTLS) && defined(__SWITCH__)
    std::scoped_lock lock{mutex};
    if (running || checked || !envIsNso()) return;
    checked = true;
    running = true;
    quiet_running = true;
    dcp::net::run_detached([tag = std::string(current_tag ? current_tag : "")] { QuietCheck(tag); });
#else
    (void)current_tag;
#endif
}

extern "C" int self_update_poll(int* out_percent, char* out_detail, unsigned detail_size, int game_data) {
    std::scoped_lock lock{mutex};
    const int kind_known = known[game_data ? 1 : 0].load();
    if (active_kind!=game_data || state.load() == SELF_UPDATE_IDLE) {
        if (out_detail && detail_size) out_detail[0]=0;
        if (out_percent) *out_percent=0;
        return quiet_running && kind_known == SELF_UPDATE_IDLE ? SELF_UPDATE_CHECKING : kind_known;
    }
    if (out_percent) *out_percent = percent.load();
    if (out_detail && detail_size) std::snprintf(out_detail, detail_size, "%s", detail.c_str());
    return state.load();
}
