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
#include <vector>

#include "../launcher/cpk_patch.h"
#include "../launcher/game_texture.h"
#include "net/background.h"
#include "nx/nx_platform.h"

extern "C" int dcp_texhalf_prepare(const uint8_t* blocks, uint32_t width, uint32_t height);

namespace {

std::atomic<int> g_state{TEXHALF_IDLE};
std::atomic<int> g_done{0}, g_total{0}, g_made{0}, g_found{0};

// Written when a run finished, so a later start shows Done too.
std::string MarkerPath() {
    const char* root = nx_platform_root();
    return std::string(root ? root : "sdmc:/switch/ps4nx") + "/cache/texhalf/prepared.txt";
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
    for (Source& source : sources) {
        for (const dcp::CpkEntry* entry : source.entries) {
            std::string error;
            const std::vector<uint8_t> pack = source.archive.Read(*entry, &error);
            if (!pack.empty() && !PreparePack(pack)) {
                std::printf("Textures: the SD card cache could not be written\n");
                g_state = TEXHALF_FAILED;
                return;
            }
            ++g_done;
        }
    }
    for (const auto& path : loose) {
        std::ifstream in(path, std::ios::binary);
        const std::vector<uint8_t> pack((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (!pack.empty() && !PreparePack(pack)) {
            g_state = TEXHALF_FAILED;
            return;
        }
        ++g_done;
    }
    std::printf("Textures: %d big textures ready (%d made now) from %d packs\n", g_found.load(), g_made.load(), total);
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
    dcp::net::run_detached([] {
        try {
            Run();
        } catch (...) {
            g_state = TEXHALF_FAILED;
            throw;
        }
    });
}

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
