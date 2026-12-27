// PS4NX: Settings > Graphics > Prepare big textures. Goes through every texture pack of the game archives and the mods
// folder and makes the half-resolution copy of each big BC7 picture ahead of time (cache/texhalf on the SD card), so no
// loading screen has to make one.
#include "texhalf_prebuild.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

#include "../launcher/cpk_patch.h"
#include "../launcher/game_texture.h"
#include "net/background.h"
#include "nx/nx_platform.h"

extern "C" int dcp_texhalf_prepare(const uint8_t* blocks, uint32_t width, uint32_t height);

namespace {

std::atomic<int> g_state{TEXHALF_IDLE};
std::atomic<int> g_done{0}, g_total{0}, g_made{0}, g_found{0};
std::atomic<bool> g_nothing_new{false}; // the last run found every pack gone through before

// Written when a run finished, so a later start shows Done too.
std::string MarkerPath() {
    const char* root = nx_platform_root();
    return std::string(root ? root : "sdmc:/switch/ps4nx") + "/cache/texhalf/prepared.txt";
}

// The packs already gone through, one line each: what the pack is, and how many big textures it holds. Finding out that a
// pack was done before meant reading and hashing all of it: every press went through the whole game again. "files" lines
// say how many copies were on the card then; with fewer now, everything is gone through again.
class DoneList {
public:
    DoneList() : path_(MarkerPath()) {
        path_.replace(path_.rfind('/') + 1, std::string::npos, "prepared_packs.txt");
        int files = 0;
        if (FILE* f = std::fopen(path_.c_str(), "rb")) {
            char line[64];
            while (std::fgets(line, sizeof line, f)) {
                unsigned long long key = 0;
                int count = 0;
                if (std::sscanf(line, "files %d", &count) == 1) files = count;
                else if (std::sscanf(line, "%llx %d", &key, &count) == 2) packs_[key] = count;
            }
            std::fclose(f);
        }
        if (Copies() < files) packs_.clear();
        out_ = std::fopen(path_.c_str(), packs_.empty() ? "wb" : "ab");
    }
    ~DoneList() {
        if (out_) std::fclose(out_);
    }
    DoneList(const DoneList&) = delete;
    DoneList& operator=(const DoneList&) = delete;
    // The big textures of a pack done before, or -1.
    int Find(uint64_t key) const {
        const auto it = packs_.find(key);
        return it == packs_.end() ? -1 : it->second;
    }
    void Add(uint64_t key, int count) {
        packs_[key] = count;
        if (!out_) return;
        std::fprintf(out_, "%llx %d\n", (unsigned long long)key, count);
        if (++unsaved_ >= 32) Save(); // left half way, the next run goes on from here
    }
    void Finish() {
        if (!out_) return;
        std::fprintf(out_, "files %d\n", Copies());
        Save();
    }

private:
    void Save() {
        std::fflush(out_);
        unsaved_ = 0;
    }
    int Copies() const {
        int count = 0;
        std::error_code ec;
        for (auto it = std::filesystem::directory_iterator(std::filesystem::path(path_).parent_path(), ec);
             !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
            count += it->path().extension() == ".bc7";
        return count;
    }
    std::string path_;
    std::unordered_map<uint64_t, int> packs_;
    FILE* out_ = nullptr;
    int unsaved_ = 0;
};

uint64_t Mix(uint64_t hash, const void* data, size_t size) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i) hash = (hash ^ p[i]) * 0x100000001B3ull;
    return hash;
}
uint64_t Mix(uint64_t hash, uint64_t value) { return Mix(hash, &value, sizeof value); }

uint64_t ArchivePackKey(uint64_t archive, const dcp::CpkEntry& entry) {
    return Mix(Mix(Mix(archive, entry.path.data(), entry.path.size()), entry.offset), entry.size);
}

// A mod's pack: its place, size and 32 pieces of what is in it (another colour of the same mod has the same size).
uint64_t FilePackKey(const std::filesystem::path& path) {
    const std::string name = path.string();
    uint64_t key = Mix(0xCBF29CE484222325ull, name.data(), name.size());
    if (FILE* f = std::fopen(name.c_str(), "rb")) {
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f);
        key = Mix(key, uint64_t(size));
        char piece[2048];
        for (long i = 0; i < 32 && size > 0; ++i) {
            std::fseek(f, size / 32 * i, SEEK_SET);
            key = Mix(key, piece, std::fread(piece, 1, sizeof piece, f));
        }
        std::fclose(f);
    }
    return key;
}

bool EndsWithFtx(const std::string& name) {
    if (name.size() < 4) return false;
    std::string tail = name.substr(name.size() - 4);
    for (char& c : tail) c = char(std::tolower(static_cast<unsigned char>(c)));
    return tail == ".ftx";
}

// Each big BC7 surface of one FTX pack.
bool PreparePack(const std::vector<uint8_t>& pack) {
    const size_t count = dcp::FtxSurfaceCount(pack);
    std::vector<uint8_t> linear;
    for (size_t i = 0; i < count; ++i) {
        const auto layout = dcp::FtxLayoutOf(pack, i);
        if (!layout || (layout->width < 4096 && layout->height < 4096)) continue;
        const int columns = layout->width / 4, rows = layout->height / 4;
        linear.resize(size_t(columns) * size_t(rows) * 16);
        for (int by = 0; by < rows; ++by)
            for (int bx = 0; bx < columns; ++bx)
                std::copy_n(pack.data() + dcp::FtxBlockOffset(*layout, bx, by), 16,
                            linear.data() + (size_t(by) * size_t(columns) + size_t(bx)) * 16);
        const int result = dcp_texhalf_prepare(linear.data(), uint32_t(layout->width), uint32_t(layout->height));
        if (result > 0) ++g_found;
        if (result == 2) ++g_made;
        if (result < 0) return false;
    }
    return true;
}

void Run() {
    const char* game = nx_platform_game_dir();
    const char* root = nx_platform_root();
    std::printf("Textures: preparing big textures\n");
    struct Source {
        dcp::CpkArchive archive;
        std::vector<const dcp::CpkEntry*> entries;
        uint64_t key = 0;
    };
    std::vector<Source> sources;
    sources.reserve(4);
    std::vector<std::filesystem::path> loose;
    int total = 0;
    static const char* const archives[] = {"DRACRO.CPK", "DRACRO_CK.CPK", "DRACRO_US.CPK", "DRACRO_JP.CPK"};
    for (const char* name : archives) {
        Source source;
        std::string error;
        if (!game || !source.archive.Open(std::filesystem::path(game) / name, &error)) continue;
        std::error_code size_error;
        source.key = Mix(Mix(0xCBF29CE484222325ull, name, std::char_traits<char>::length(name)),
                         uint64_t(std::filesystem::file_size(std::filesystem::path(game) / name, size_error)));
        sources.push_back(std::move(source));
        Source& kept = sources.back();
        for (const auto& entry : kept.archive.entries())
            if (EndsWithFtx(entry.path)) kept.entries.push_back(&entry);
        total += int(kept.entries.size());
    }
    std::error_code ec;
    const std::filesystem::path mods = std::filesystem::path(root ? root : "sdmc:/switch/ps4nx") / "mods";
    for (auto it = std::filesystem::recursive_directory_iterator(mods, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec) && EndsWithFtx(it->path().filename().string())) loose.push_back(it->path());
    total += int(loose.size());
    g_total = total;
    if (total == 0) {
        std::printf("Textures: no texture packs found\n");
        g_state = TEXHALF_FAILED;
        return;
    }
    DoneList done;
    int looked = 0;
    const auto known = [&](uint64_t key) {
        const int count = done.Find(key);
        if (count < 0) return false;
        g_found += count;
        ++g_done;
        return true;
    };
    for (Source& source : sources) {
        for (const dcp::CpkEntry* entry : source.entries) {
            const uint64_t key = ArchivePackKey(source.key, *entry);
            if (known(key)) continue;
            ++looked;
            const int before = g_found;
            std::string error;
            const std::vector<uint8_t> pack = source.archive.Read(*entry, &error);
            if (!pack.empty() && !PreparePack(pack)) {
                std::printf("Textures: the SD card cache could not be written\n");
                g_state = TEXHALF_FAILED;
                return;
            }
            if (!pack.empty() || entry->size == 0) done.Add(key, g_found - before);
            ++g_done;
        }
    }
    for (const auto& path : loose) {
        const uint64_t key = FilePackKey(path);
        if (known(key)) continue;
        ++looked;
        const int before = g_found;
        std::ifstream in(path, std::ios::binary);
        const std::vector<uint8_t> pack((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (!pack.empty() && !PreparePack(pack)) {
            g_state = TEXHALF_FAILED;
            return;
        }
        if (!pack.empty()) done.Add(key, g_found - before);
        ++g_done;
    }
    if (looked) done.Finish();
    g_nothing_new = looked == 0;
    std::printf("Textures: %d big textures ready (%d made now) from %d packs, %d of them new\n", g_found.load(), g_made.load(), total, looked);
    if (FILE* f = std::fopen(MarkerPath().c_str(), "wb")) {
        std::fprintf(f, "%d\n", g_found.load());
        std::fclose(f);
    }
    g_state = TEXHALF_DONE;
}

} // namespace

extern "C" void texhalf_prebuild_start(void) {
    int expected = g_state.load();
    if (expected == TEXHALF_RUNNING) return;
    if (!g_state.compare_exchange_strong(expected, TEXHALF_RUNNING)) return;
    g_done = 0;
    g_total = 0;
    g_made = 0;
    g_found = 0;
    g_nothing_new = false;
    dcp::net::run_detached([] {
        try {
            Run();
        } catch (...) {
            g_state = TEXHALF_FAILED;
            throw;
        }
    });
}

extern "C" int texhalf_prebuild_nothing_new(void) { return g_nothing_new.load() ? 1 : 0; }

extern "C" int texhalf_prebuild_poll(int* done, int* total, int* found) {
    if (done) *done = g_done.load();
    if (total) *total = g_total.load();
    if (found) *found = g_found.load();
    const int state = g_state.load();
    if (state == TEXHALF_IDLE) {
        static const int earlier = [] {
            int count = -1;
            FILE* f = std::fopen(MarkerPath().c_str(), "rb");
            if (!f) f = std::fopen("romfs:/texhalf/prepared.txt", "rb");
            if (f) {
                if (std::fscanf(f, "%d", &count) != 1) count = -1;
                std::fclose(f);
            }
            return count;
        }();
        if (earlier >= 0) {
            if (found) *found = earlier;
            return TEXHALF_DONE;
        }
    }
    return state;
}
