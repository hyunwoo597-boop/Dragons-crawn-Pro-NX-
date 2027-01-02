// PS4NX: mods published online (Settings > Mods). The release repository's `mods` branch carries `mods.txt`, the list,
// and the mod zips. A picked mod is downloaded beside the mods folder, checked against the list's size and SHA-256,
// unpacked into the mods folder and switched on. Everything here runs on its own thread; the menu only polls.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace dcp::online_mods {

struct Item {
    std::string folder; // the mod's folder in the zip and in the mods folder
    std::string file;   // the zip's name in the repository
    uint64_t size = 0;
    std::string sha;    // SHA-256 of the zip, lower case
    std::string name_ko, name_en;
};

enum class ListState { Idle, Loading, Ready, Failed };
enum class ItemState { Get, Update, Installed, Downloading, Installing, Failed }; // Update: a newer zip is listed

// mods.txt: one mod a line, tab separated: folder, file, size, sha256, Korean name, English name. '#' starts a comment.
// Lines that are not whole and safe are left out.
std::vector<Item> ParseList(const std::string& text);

// Which zip each mod folder came from: mods/online.ini, "<folder>=<sha256>" a line.
std::string InstalledSha(const std::filesystem::path& mods_dir, const std::string& folder);
bool SaveInstalledSha(const std::filesystem::path& mods_dir, const std::string& folder, const std::string& sha);

// The published name of an installed mod (its folder is named in plain letters), from the last list read; kept in
// mods/names.ini, so it is there without a network too. False: not a published mod, show the folder's name.
bool NameOf(const std::filesystem::path& mods_dir, const std::string& folder, std::string* name_ko, std::string* name_en);

// Reads the list once a session (`again`: also after that). Ignored while a list or a mod is loading.
void Load(const std::filesystem::path& mods_dir, bool again);
ListState List(std::vector<Item>* items, std::string* error);
// Downloads and installs one mod of the list; false while another one is running.
bool Install(const std::filesystem::path& mods_dir, const std::string& folder);
// The state of one mod; percent for Downloading, the reason (English) for Failed. `present`: its folder is there now.
ItemState StateOf(const std::string& folder, bool present, int* percent, std::string* error);
// True once after each finished install, with the folder's name: the menu reads its mod list again.
bool TakeInstalled(std::string* folder);

} // namespace dcp::online_mods
