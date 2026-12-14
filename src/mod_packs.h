// Mod packs: each folder of the mods folder that is not an archive name (mods/<pack>/DRACRO.CPK/...) is one mod the
// Options menu can switch on or off. Loose archive folders (mods/DRACRO.CPK/...) stay always on. Off packs are listed in
// mods/mods.ini as "<pack>=0"; a pack not listed is on. Packs apply in name order, later ones over earlier ones, and the
// loose files last.
#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace dcp::mods {

struct Pack {
    std::string name;
    bool enabled = true;
    size_t files = 0; // files under its archive folders
};

inline bool IsArchiveName(const std::string& name) {
    if (name.size() < 5) return false;
    std::string tail = name.substr(name.size() - 4);
    for (char& c : tail) c = char(std::toupper(static_cast<unsigned char>(c)));
    return tail == ".CPK";
}

inline std::filesystem::path IniPath(const std::filesystem::path& mods_dir) { return mods_dir / "mods.ini"; }

inline std::vector<std::string> DisabledPacks(const std::filesystem::path& mods_dir) {
    std::vector<std::string> off;
    std::ifstream in(IniPath(mods_dir));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.rfind('=');
        if (eq == std::string::npos || line.empty() || line[0] == '#' || line[0] == ';') continue;
        std::string value = line.substr(eq + 1);
        if (value == "0" || value == "off" || value == "false") off.push_back(line.substr(0, eq));
    }
    return off;
}

inline std::vector<Pack> ListPacks(const std::filesystem::path& mods_dir, bool count_files = false) {
    std::vector<Pack> packs;
    std::error_code ec;
    if (!std::filesystem::is_directory(mods_dir, ec)) return packs;
    const std::vector<std::string> off = DisabledPacks(mods_dir);
    for (auto it = std::filesystem::directory_iterator(mods_dir, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        Pack pack;
        pack.name = it->path().filename().string();
        if (pack.name.empty() || pack.name[0] == '.' || IsArchiveName(pack.name)) continue;
        pack.enabled = std::find(off.begin(), off.end(), pack.name) == off.end();
        if (count_files) {
            std::error_code walk;
            for (auto f = std::filesystem::recursive_directory_iterator(it->path(), walk);
                 !walk && f != std::filesystem::recursive_directory_iterator(); f.increment(walk))
                if (f->is_regular_file(walk)) ++pack.files;
        }
        packs.push_back(std::move(pack));
    }
    std::sort(packs.begin(), packs.end(), [](const Pack& a, const Pack& b) { return a.name < b.name; });
    return packs;
}

// The files a pack replaces, as paths inside the pack folder (DRACRO.CPK/player/Sorceress00.ftx).
inline std::vector<std::string> PackFiles(const std::filesystem::path& mods_dir, const std::string& name) {
    std::vector<std::string> files;
    const std::filesystem::path dir = mods_dir / name;
    std::error_code ec;
    for (auto f = std::filesystem::recursive_directory_iterator(dir, ec);
         !ec && f != std::filesystem::recursive_directory_iterator(); f.increment(ec))
        if (f->is_regular_file(ec)) files.push_back(f->path().lexically_relative(dir).generic_string());
    return files;
}

// Turning `index` on turns off the other packs that replace one of the same files (two looks for one character):
// the one just picked is the one used. Returns how many were turned off.
inline int EnableExclusive(const std::filesystem::path& mods_dir, std::vector<Pack>& packs, size_t index) {
    packs[index].enabled = true;
    const std::vector<std::string> mine = PackFiles(mods_dir, packs[index].name);
    int off = 0;
    for (size_t i = 0; i < packs.size(); ++i) {
        if (i == index || !packs[i].enabled) continue;
        for (const std::string& file : PackFiles(mods_dir, packs[i].name)) {
            if (std::find(mine.begin(), mine.end(), file) != mine.end()) {
                packs[i].enabled = false;
                ++off;
                break;
            }
        }
    }
    return off;
}

// Writes the whole list: every pack with its state, so the file also shows what is installed.
inline bool SavePacks(const std::filesystem::path& mods_dir, const std::vector<Pack>& packs) {
    std::ofstream out(IniPath(mods_dir), std::ios::trunc);
    if (!out) return false;
    out << "# 1 = on, 0 = off. Changed from the Options menu (Mods); applies after a restart.\n";
    for (const Pack& pack : packs) out << pack.name << '=' << (pack.enabled ? 1 : 0) << '\n';
    return bool(out);
}

// Deletes a pack's folder with everything in it. Not std::filesystem::remove_all: on the Switch it goes through
// remove(), which removes files but not folders there, so it stopped at the first folder. 1 when the folder is gone.
inline bool RemoveTree(const std::filesystem::path& dir) {
    std::error_code ec;
    std::vector<std::filesystem::path> entries;
    for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec))
        entries.push_back(it->path());
    for (const std::filesystem::path& entry : entries) {
        std::error_code kind;
        if (std::filesystem::is_directory(std::filesystem::symlink_status(entry, kind))) RemoveTree(entry);
#ifdef _WIN32
        else std::filesystem::remove(entry, kind);
    }
    std::error_code removed;
    std::filesystem::remove(dir, removed);
#else
        else ::unlink(entry.c_str());
    }
    ::rmdir(dir.c_str());
#endif
    std::error_code gone;
    return !std::filesystem::exists(dir, gone);
}

inline bool DeletePack(const std::filesystem::path& mods_dir, const std::string& name) {
    if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos ||
        name.find('\\') != std::string::npos)
        return false;
    return RemoveTree(mods_dir / name);
}

} // namespace dcp::mods
