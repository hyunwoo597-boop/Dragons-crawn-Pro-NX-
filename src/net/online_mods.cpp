// PS4NX: the online mod list and its installer (see online_mods.h).
#include "net/online_mods.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <system_error>
#include <utility>

#include "log_share.h"
#include "mod_packs.h"
#include "net/background.h"
#include "net/self_update.h"

namespace dcp::online_mods {
namespace {

constexpr const char* kSource = "https://raw.githubusercontent.com/hyunwoo597-boop/Dragons-Cruwn-for-Switch-/mods/";
constexpr uint64_t kMaxZip = 256ull << 20;

std::mutex mutex;
ListState list_state = ListState::Idle;
std::string list_error;
std::vector<Item> items;
std::vector<std::string> recorded; // per item: the SHA-256 of the zip its folder was last installed from, if any
std::string active, active_error, finished;
ItemState active_state = ItemState::Get;
std::atomic<int> active_percent{0};
bool busy = false;
std::map<std::string, std::pair<std::string, std::string>> names; // folder: Korean, English
bool names_read = false;

// One folder or file name: no path, nothing the SD card's file system refuses, not hidden.
bool SafeName(const std::string& name) {
    if (name.empty() || name.size() > 100 || name.front() == '.' || name.front() == ' ' || name.back() == ' ' ||
        name.back() == '.')
        return false;
    for (const char c : name)
        if (static_cast<unsigned char>(c) < 0x20 || std::strchr("/\\:*?\"<>|=", c)) return false;
    return true;
}

// In a URL only plain names: the published zips are named that way.
bool SafeFile(const std::string& name) {
    if (!SafeName(name) || name.size() < 5 || name.compare(name.size() - 4, 4, ".zip") != 0) return false;
    return std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
    });
}

void ReadInstalled(const std::filesystem::path& mods_dir) { // under the lock
    recorded.clear();
    for (const Item& item : items) recorded.push_back(InstalledSha(mods_dir, item.folder));
}

// mods/names.ini: "<folder>\t<Korean>\t<English>" a line.
void ReadNames(const std::filesystem::path& mods_dir) { // under the lock
    if (names_read) return;
    names_read = true;
    std::ifstream in(mods_dir / "names.ini", std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos || a == 0 || b == a + 1 || b + 1 == line.size()) continue;
        names[line.substr(0, a)] = {line.substr(a + 1, b - a - 1), line.substr(b + 1)};
    }
}

// Takes the names of a list just read; the file is written only when one is new.
void KeepNames(const std::filesystem::path& mods_dir, const std::vector<Item>& found) {
    std::string text;
    {
        std::scoped_lock lock{mutex};
        ReadNames(mods_dir);
        const auto before = names;
        for (const Item& item : found) names[item.folder] = {item.name_ko, item.name_en};
        if (names == before) return;
        for (const auto& [folder, name] : names) text += folder + '\t' + name.first + '\t' + name.second + '\n';
    }
    std::error_code ec;
    std::filesystem::create_directories(mods_dir, ec);
    std::ofstream(mods_dir / "names.ini", std::ios::trunc | std::ios::binary) << text;
}

void Failed(const std::string& error) {
    std::printf("Online mods: %s: %s\n", active.c_str(), error.c_str());
    std::scoped_lock lock{mutex};
    active_state = ItemState::Failed;
    active_error = error;
    busy = false;
}

void RunInstall(const std::filesystem::path mods_dir, const Item item) {
    std::error_code ec;
    std::filesystem::create_directories(mods_dir, ec);
    const std::string zip = (mods_dir.parent_path() / "online_mod.part").string();
    std::string error;
    if (!https_download_file(std::string(kSource) + item.file + "?sha256=" + item.sha, zip, item.size, item.sha,
                             &active_percent, &error)) {
        std::remove(zip.c_str());
        Failed(error);
        return;
    }
    {
        std::scoped_lock lock{mutex};
        active_state = ItemState::Installing;
    }
    const int files = log_share_install_zip(zip.c_str(), item.folder.c_str(), mods_dir.string().c_str());
    std::remove(zip.c_str());
    if (files <= 0 || !std::filesystem::is_directory(mods_dir / item.folder, ec)) {
        Failed(files < 0 ? "Could not write to the SD card" : "The download was damaged; try again");
        return;
    }
    // On, and the other looks of the same character off: the one just picked is the one used.
    std::vector<dcp::mods::Pack> packs = dcp::mods::ListPacks(mods_dir);
    for (size_t i = 0; i < packs.size(); ++i)
        if (packs[i].name == item.folder) dcp::mods::EnableExclusive(mods_dir, packs, i);
    if (!dcp::mods::SavePacks(mods_dir, packs) || !SaveInstalledSha(mods_dir, item.folder, item.sha)) {
        Failed("Could not write to the SD card");
        return;
    }
    std::printf("Online mods: installed %s (%d files)\n", item.folder.c_str(), files);
    std::scoped_lock lock{mutex};
    active_state = ItemState::Installed;
    finished = item.folder;
    ReadInstalled(mods_dir);
    busy = false;
}

void RunList(const std::filesystem::path mods_dir) {
    std::string text, error;
    const bool ok = https_read_text(std::string(kSource) + "mods.txt", 65536, &text, &error);
    std::vector<Item> found = ParseList(text);
    std::printf("Online mods: %s\n", ok ? (std::to_string(found.size()) + " listed").c_str() : error.c_str());
    if (ok) KeepNames(mods_dir, found);
    std::scoped_lock lock{mutex};
    busy = false;
    list_state = ok ? ListState::Ready : ListState::Failed;
    list_error = error;
    if (!ok) return; // the rows of an earlier list stay
    items = std::move(found);
    active.clear();
    ReadInstalled(mods_dir);
}

} // namespace

std::vector<Item> ParseList(const std::string& text) {
    std::vector<Item> out;
    std::istringstream in(text);
    std::string line;
    while (out.size() < 100 && std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> cell;
        std::istringstream cells(line);
        for (std::string c; std::getline(cells, c, '\t');) cell.push_back(c);
        if (cell.size() < 5) continue;
        Item item;
        item.folder = cell[0];
        item.file = cell[1];
        char* end = nullptr;
        item.size = std::strtoull(cell[2].c_str(), &end, 10);
        item.sha = cell[3];
        item.name_ko = cell[4];
        item.name_en = cell.size() > 5 && !cell[5].empty() ? cell[5] : cell[4];
        if (!SafeName(item.folder) || dcp::mods::IsArchiveName(item.folder) || !SafeFile(item.file) || !end || *end ||
            item.size == 0 || item.size > kMaxZip || item.sha.size() != 64 ||
            item.sha.find_first_not_of("0123456789abcdef") != std::string::npos || item.name_ko.empty())
            continue;
        if (std::any_of(out.begin(), out.end(), [&](const Item& o) { return o.folder == item.folder; })) continue;
        out.push_back(std::move(item));
    }
    return out;
}

std::string InstalledSha(const std::filesystem::path& mods_dir, const std::string& folder) {
    std::ifstream in(mods_dir / "online.ini");
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.rfind('=');
        if (eq != std::string::npos && line.compare(0, eq, folder) == 0) return line.substr(eq + 1);
    }
    return {};
}

bool SaveInstalledSha(const std::filesystem::path& mods_dir, const std::string& folder, const std::string& sha) {
    std::string kept;
    {
        std::ifstream in(mods_dir / "online.ini");
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t eq = line.rfind('=');
            if (eq != std::string::npos && line.compare(0, eq, folder) != 0) kept += line + "\n";
        }
    }
    std::ofstream out(mods_dir / "online.ini", std::ios::trunc | std::ios::binary);
    out << kept << folder << '=' << sha << '\n';
    out.close();
    return bool(out);
}

bool NameOf(const std::filesystem::path& mods_dir, const std::string& folder, std::string* name_ko, std::string* name_en) {
    std::scoped_lock lock{mutex};
    ReadNames(mods_dir);
    const auto it = names.find(folder);
    if (it == names.end()) return false;
    *name_ko = it->second.first;
    *name_en = it->second.second;
    return true;
}

void Load(const std::filesystem::path& mods_dir, bool again) {
    std::scoped_lock lock{mutex};
    if (busy || (list_state != ListState::Idle && !again)) return;
    busy = true;
    list_state = ListState::Loading;
    list_error.clear();
    dcp::net::run_detached([mods_dir] { RunList(mods_dir); });
}

ListState List(std::vector<Item>* out, std::string* error) {
    std::scoped_lock lock{mutex};
    if (out) *out = items;
    if (error) *error = list_error;
    return list_state;
}

bool Install(const std::filesystem::path& mods_dir, const std::string& folder) {
    std::scoped_lock lock{mutex};
    if (busy) return false;
    const auto it = std::find_if(items.begin(), items.end(), [&](const Item& i) { return i.folder == folder; });
    if (it == items.end()) return false;
    busy = true;
    active = folder;
    active_error.clear();
    active_percent.store(0);
    active_state = ItemState::Downloading;
    dcp::net::run_detached([mods_dir, item = *it] { RunInstall(mods_dir, item); });
    return true;
}

ItemState StateOf(const std::string& folder, bool present, int* percent, std::string* error) {
    std::scoped_lock lock{mutex};
    if (percent) *percent = active_percent.load();
    if (error) *error = active_error;
    if (folder == active && active_state != ItemState::Installed && active_state != ItemState::Get) return active_state;
    if (!present) return ItemState::Get; // never installed, or deleted since
    for (size_t i = 0; i < items.size() && i < recorded.size(); ++i)
        if (items[i].folder == folder && !recorded[i].empty())
            return recorded[i] == items[i].sha ? ItemState::Installed : ItemState::Update;
    return ItemState::Get; // put in by hand: which version is not known
}

bool TakeInstalled(std::string* folder) {
    std::scoped_lock lock{mutex};
    if (finished.empty()) return false;
    *folder = finished;
    finished.clear();
    return true;
}

} // namespace dcp::online_mods
