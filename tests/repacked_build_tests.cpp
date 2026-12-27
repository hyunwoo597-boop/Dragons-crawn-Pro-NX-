// A game whose eboot.bin was made again (another SHA-256) is told by its code: repacked_build_tests <boot100> <boot102> <folder>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "../launcher/dcp_launcher.h"
#include "../launcher/game_files.h"

using namespace dcp;
using Bytes = std::vector<uint8_t>;
static Bytes Read(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}
static void Write(const std::filesystem::path& p, const Bytes& b) {
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
static uint64_t Le64(const uint8_t* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
static std::string Label(const GameBuild* b) { return b ? b->label : "-"; }

int main(int argc, char** argv) {
    assert(argc == 4);
    const std::filesystem::path dir = argv[3], tmp = dir / "boot.bin";
    const Bytes files[2] = {Read(argv[1]), Read(argv[2])};
    const char* want[2] = {"CUSA10209 1.00 Asia/Hong Kong", "CUSA10209 1.02 Asia/Hong Kong"};
    const auto builds = SupportedBuilds();
    for (int f = 0; f < 2; ++f) {
        const Bytes& file = files[f];
        const size_t size = Le64(file.data() + 8), at = file.size() - size;
        const std::span<const uint8_t> image(file.data() + at, size);
        assert(Label(BuildOfImageCode("CUSA10209", image, builds)) == want[f]);
        assert(!BuildOfImageCode("CUSA03873", image, builds)); // another title is never one of ours
        // A changed SDK version or data constant is still the same code; a changed site is not ours to patch.
        Bytes changed(image.begin(), image.end());
        changed[size - 100] ^= 0xff;
        assert(Label(BuildOfImageCode("CUSA10209", changed, builds)) == want[f]);
        const uint8_t site[] = {0xb8, 0x80, 0x07, 0x00, 0x00, 0xb9, 0x00, 0x0f, 0x00, 0x00};
        const auto found = std::search(changed.begin(), changed.end(), std::begin(site), std::end(site));
        assert(found != changed.end());
        found[1] = 0;
        assert(!BuildOfImageCode("CUSA10209", changed, builds));
        assert(Label(BuildOfBootImage(argv[1 + f], "CUSA10209", builds)) == want[f]);
        // Cut short, empty, or not a boot image: unknown, no crash.
        Write(tmp, Bytes(file.begin(), file.begin() + 40));
        assert(!BuildOfBootImage(tmp, "CUSA10209", builds));
        Write(tmp, {});
        assert(!BuildOfBootImage(tmp, "CUSA10209", builds));
    }
    // The start itself: image.json with an unknown SHA-256 (the switch's lookup, compiled in with __SWITCH__).
    const int which = std::getenv("REPACKED") ? std::atoi(std::getenv("REPACKED")) : 0;
    Bytes boot = files[which == 2 ? 0 : which];
    if (which == 2) { // code nobody knows
        const uint8_t site[] = {0xb8, 0x80, 0x07, 0x00, 0x00};
        for (auto it = boot.begin(); (it = std::search(it, boot.end(), std::begin(site), std::end(site))) != boot.end(); ++it) it[1] = 1;
    }
    Write(tmp, boot);
    // A merged package may keep APP_VER 01.00 around the 1.02 executable.
    std::ofstream(dir / "image.json") << "{\r\n  \"title_id\": \"CUSA10209\",\r\n  \"app_ver\": \"01.00\",\r\n  \"eboot_sha256\": \""
                                      << std::string(64, '1') << "\"\r\n}\r\n";
    DcpGameBuild game{};
    const int known = dcp_game_build(dir.string().c_str(), &game);
    if (which == 2) assert(!known);
    else assert(known && std::string(game.label) == want[which] && dcp_game_build(dir.string().c_str(), &game));
    std::printf("case %d: %s: OK\n", which, known ? game.label : "unknown");
    std::filesystem::remove(tmp);
}
