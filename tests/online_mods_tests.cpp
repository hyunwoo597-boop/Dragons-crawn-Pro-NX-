// PS4NX: the online mod list and its installer (src/net/online_mods.cpp) with the network replaced by files:
//   online_mods_tests <repository folder with mods.txt and the zips>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "mod_packs.h"
#include "net/online_mods.h"

namespace fs = std::filesystem;
using namespace dcp::online_mods;

static fs::path repository;
static bool offline = false, damaged = false;
static int failures = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}
static std::string NameOf(const std::string& url) {
    const std::string tail = url.substr(url.rfind('/') + 1);
    return tail.substr(0, tail.find('?'));
}
bool https_read_text(const std::string& url, size_t, std::string* text, std::string* error) {
    if (offline) return *error = "No internet connection", false;
    std::ifstream in(repository / NameOf(url), std::ios::binary);
    text->assign(std::istreambuf_iterator<char>(in), {});
    return true;
}
bool https_download_file(const std::string& url, const std::string& path, uint64_t size, const std::string&,
                         std::atomic<int>* percent, std::string* error) {
    std::error_code ec;
    fs::copy_file(repository / NameOf(url), path, fs::copy_options::overwrite_existing, ec);
    if (ec || damaged || fs::file_size(path) != size) return *error = "The download was damaged; try again", false;
    percent->store(100);
    return true;
}
static ListState WaitList(std::vector<Item>* items) {
    for (int i = 0; i < 500 && List(items, nullptr) == ListState::Loading; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return List(items, nullptr);
}
static ItemState WaitItem(const std::string& folder, const fs::path& mods, std::string* error) {
    ItemState s;
    for (int i = 0; i < 3000; ++i) {
        s = StateOf(folder, fs::is_directory(mods / folder), nullptr, error);
        if (s != ItemState::Downloading && s != ItemState::Installing) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return s;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    repository = argv[1];
    const std::string sha(64, 'a');
    const std::string good = "Pack\tpack.zip\t10\t" + sha + "\tName\n";
    Check(ParseList("# note\r\n" + good).size() == 1, "a plain line is read");
    Check(ParseList(good)[0].name_en == "Name", "the English name falls back to the Korean one");
    Check(ParseList(good + good).size() == 1, "a folder is listed once");
    for (const std::string& bad : std::vector<std::string>{"../x\tpack.zip\t10\t" + sha + "\tN", "a/b\tpack.zip\t10\t" + sha + "\tN",
                                  "DRACRO.CPK\tpack.zip\t10\t" + sha + "\tN", "P\t../p.zip\t10\t" + sha + "\tN",
                                  "P\tp.zip?x\t10\t" + sha + "\tN", "P\tp.zip\t0\t" + sha + "\tN", "P\tp.zip\t9x\t" + sha + "\tN",
                                  "P\tp.zip\t10\tabc\tN", "P\tp.zip\t99999999999\t" + sha + "\tN", "P\tp.zip\t10"})
        Check(ParseList(bad).empty(), "an unsafe or broken line is left out");

    const fs::path root = fs::temp_directory_path() / "online_mods_tests", mods = root / "mods";
    fs::remove_all(root);
    fs::create_directories(mods / "Old look/DRACRO.CPK/player");
    std::ofstream(mods / "Old look/DRACRO.CPK/player/Sorceress00.mbs") << "x";
    fs::create_directories(mods / "Other/DRACRO.CPK/player");
    std::ofstream(mods / "Other/DRACRO.CPK/player/Elf00.mbs") << "x";

    std::vector<Item> items;
    offline = true;
    Load(mods, false);
    std::string error;
    Check(WaitList(&items) == ListState::Failed, "no network: the list says so");
    List(nullptr, &error);
    Check(error == "No internet connection", "with the reason");
    offline = false;
    Load(mods, false);
    Check(List(nullptr, nullptr) == ListState::Failed, "the quiet check runs once a session");
    Load(mods, true);
    Check(WaitList(&items) == ListState::Ready && !items.empty(), "the published list is read");
    if (items.empty()) return 1;
    const Item item = items[0];
    std::string ko, en;
    Check(NameOf(mods, item.folder, &ko, &en) && ko == item.name_ko && en == item.name_en, "an installed mod shows its published name");
    Check(!NameOf(mods, "Other", &ko, &en), "a mod of the player's own shows its folder's name");
    Check(fs::file_size(mods / "names.ini") > 0, "the names are kept for when there is no network");
    Check(StateOf(item.folder, false, nullptr, nullptr) == ItemState::Get, "not installed: download");
    damaged = true;
    Check(Install(mods, item.folder), "the install starts");
    Check(WaitItem(item.folder, mods, &error) == ItemState::Failed && !fs::exists(mods / item.folder), "a damaged download installs nothing");
    Check(!fs::exists(root / "online_mod.part"), "and leaves no file behind");
    damaged = false;
    Check(Install(mods, item.folder), "it can be tried again");
    Check(WaitItem(item.folder, mods, &error) == ItemState::Installed, "the mod installs");
    std::string folder;
    Check(TakeInstalled(&folder) && folder == item.folder && !TakeInstalled(&folder), "the menu hears it once");
    Check(!fs::exists(root / "online_mod.part"), "the zip is removed");
    size_t count = 0;
    for (const dcp::mods::Pack& pack : dcp::mods::ListPacks(mods, true)) {
        std::printf("     %s: %s, %zu files\n", pack.name.c_str(), pack.enabled ? "on" : "off", pack.files);
        if (pack.name == item.folder) count = pack.files;
        Check(pack.enabled == (pack.name != "Old look"), "the new look is on, the same character's old one off, others as they were");
    }
    Check(count > 0, "its files are there");
    Check(InstalledSha(mods, item.folder) == item.sha, "the version is kept");
    SaveInstalledSha(mods, item.folder, std::string(64, 'b'));
    Load(mods, true);
    WaitList(&items);
    Check(StateOf(item.folder, true, nullptr, nullptr) == ItemState::Update, "another version listed: update");
    Check(StateOf(item.folder, false, nullptr, nullptr) == ItemState::Get, "deleted: download again");
    if (argc < 3) fs::remove_all(root);
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures != 0;
}
