// Mods folder: files laid over the entries of the game's CPK archives when the game reads them (runtime_file_overlay).
// <mods>/<ARCHIVE.CPK>/<path in the archive>, for example mods/DRACRO.CPK/player/Sorceress00.ftx, replaces that entry;
// the archive itself is never written. A file whose path the archive does not hold is skipped and named in the log.
// PS4NX: mods/<pack>/<ARCHIVE.CPK>/... folders are mod packs switched on and off in the Options menu (mod_packs.h).
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <list>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "cpk_patch.h"
#include "dcp_launcher.h"
#include "mod_packs.h"

namespace {

dcp::ArchiveOverlay OverlayOfPatches(uint64_t length, const DcpFilePatch* patches, size_t count) {
    dcp::ArchiveOverlay overlay;
    overlay.length = length;
    for (size_t i = 0; i < count; ++i)
        overlay.patches.emplace_back(patches[i].offset, std::vector<uint8_t>(patches[i].data, patches[i].data + patches[i].size));
    return overlay;
}

unsigned char narrator_voices[7];

bool KoreanPack(const std::string& name) {
    std::string low = name;
    for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
    return low.starts_with("kr_") || low.find("korean") != std::string::npos || name.find("한국어") != std::string::npos ||
           name.find("한글") != std::string::npos;
}

// snd/narration_gm40000.awb: the voice of narrator 2 of the game's seven.
void NoteNarrator(const std::string& path, const std::string& pack) {
    constexpr std::string_view kHead = "snd/narration_gm", kTail = "0000.awb";
    if (path.size() != kHead.size() + 1 + kTail.size() || !path.starts_with(kHead) || !path.ends_with(kTail)) return;
    const int index = path[kHead.size()] - '2';
    if (index >= 0 && index < int(sizeof(narrator_voices))) narrator_voices[index] = KoreanPack(pack) ? 2 : 1;
}

constexpr uint64_t kMaxFile = 64ull << 20;   // one entry
constexpr uint64_t kMaxTotal = 192ull << 20; // everything a session holds in memory

} // namespace

extern "C" const unsigned char* dcp_mods_narrator_voices(void) { return narrator_voices; }

extern "C" int dcp_mods_overlay(const char* app0, const char* mods_dir, const char* archive_name, uint64_t base_length,
                                const DcpFilePatch* base_patches, size_t base_count, uint64_t* length,
                                DcpFilePatch** patches, size_t* count, char* message, size_t message_size) {
    using namespace dcp;
    static std::list<ArchiveOverlay> retained; // the runtime borrows the patches for the life of the process
    static std::vector<DcpFilePatch> table;
    static uint64_t total = 0;
    if (message_size) *message = '\0';
    if (!app0 || !mods_dir || !archive_name) return 0;
    std::error_code ec;
    // The enabled packs in name order, then the loose archive folder: a later source replaces an earlier one's file.
    std::vector<std::pair<std::string, std::filesystem::path>> sources;
    for (const mods::Pack& pack : mods::ListPacks(mods_dir))
        if (pack.enabled) sources.emplace_back(pack.name, std::filesystem::path(mods_dir) / pack.name / archive_name);
    sources.emplace_back(std::string(), std::filesystem::path(mods_dir) / archive_name);
    bool any = false;
    for (const auto& source : sources) any = any || std::filesystem::is_directory(source.second, ec);
    if (!any) return 0;
    const std::filesystem::path archive_path = std::filesystem::path(app0) / archive_name;
    std::string notes;
    auto note = [&](const std::string& text) { notes += (notes.empty() ? "" : "; ") + text; };
    CpkArchive cpk;
    std::string error;
    if (!cpk.Open(archive_path, &error)) {
        std::snprintf(message, message_size, "%s cannot be read: %s", archive_name, error.c_str());
        return 0;
    }
    std::vector<std::pair<std::string, std::vector<uint8_t>>> replaced;
    for (const auto& [pack, dir] : sources) {
        if (!std::filesystem::is_directory(dir, ec)) continue;
        const std::string from = pack.empty() ? std::string() : " [" + pack + "]";
        for (auto it = std::filesystem::recursive_directory_iterator(dir, ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const std::string rel = it->path().lexically_relative(dir).generic_string();
            const CpkEntry* entry = cpk.Find(rel);
            if (!entry) { note(rel + from + " is not in " + archive_name + ", skipped"); continue; }
            const uint64_t size = it->file_size(ec);
            if (ec || size > kMaxFile || total + size > kMaxTotal) { note(rel + from + " too large, skipped"); ec.clear(); continue; }
            std::ifstream in(it->path(), std::ios::binary);
            std::vector<uint8_t> data(static_cast<size_t>(size));
            if (!in.read(reinterpret_cast<char*>(data.data()), std::streamsize(size))) { note(rel + from + " cannot be read, skipped"); continue; }
            auto same = std::find_if(replaced.begin(), replaced.end(), [&](const auto& r) { return r.first == entry->path; });
            if (same != replaced.end()) {
                total -= same->second.size();
                replaced.erase(same);
                note(entry->path + " replaced by" + (from.empty() ? std::string(" the loose file") : from));
            }
            total += size;
            note(entry->path + from + " (" + std::to_string(size) + " bytes)");
            NoteNarrator(entry->path, pack);
            replaced.emplace_back(entry->path, std::move(data));
        }
        ec.clear();
    }
    if (replaced.empty()) {
        std::snprintf(message, message_size, "%s: %s", archive_name, notes.empty() ? "no files" : notes.c_str());
        return 0;
    }
    std::optional<ArchiveOverlay> base;
    if (base_length) base = OverlayOfPatches(base_length, base_patches, base_count);
    const uint64_t file_length = base ? base->length : std::filesystem::file_size(archive_path, ec);
    std::optional<ArchiveOverlay> overlay =
        OverlayChangedEntries(archive_path, file_length, replaced, {}, &error, {}, base ? &*base : nullptr);
    if (!overlay) {
        std::snprintf(message, message_size, "%s: overlay failed (%s); %s", archive_name, error.c_str(), notes.c_str());
        return 0;
    }
    retained.push_back(std::move(*overlay));
    const ArchiveOverlay& kept = retained.back();
    table.clear();
    for (const auto& [offset, data] : kept.patches) table.push_back({offset, data.size(), data.data()});
    *length = kept.length;
    *patches = table.data();
    *count = table.size();
    std::snprintf(message, message_size, "%s: %zu replaced: %s", archive_name, replaced.size(), notes.c_str());
    return int(replaced.size());
}
