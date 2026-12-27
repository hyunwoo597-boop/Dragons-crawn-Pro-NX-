// PS4NX: updates the Switch runtime (the exefs `main` of the installed title) from the public release repository.
// The repository's main branch carries `version.txt` (tag, size, SHA-256 of `main`) and `main`; the new file is written next to
// the old one, checked, then swapped in. The game runs the new one after a restart.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

enum SelfUpdateState {
    SELF_UPDATE_IDLE = 0,
    SELF_UPDATE_CHECKING,
    SELF_UPDATE_DOWNLOADING,
    SELF_UPDATE_UP_TO_DATE,
    SELF_UPDATE_DONE,      // written: restart to run it
    SELF_UPDATE_FAILED,
    SELF_UPDATE_NOT_INSTALLED, // not running as the installed title (no exefs main to replace)
    SELF_UPDATE_AVAILABLE,     // the quiet check found a newer port (or game data 1.02 not installed): press A
};

// Starts a check (and the download when a newer build is out) on its own thread. Ignored while one runs.
void self_update_start(const char* current_tag, int game_data);
// Once per session, on its own thread: whether the port is the released one and game data 1.02 is installed, so the
// menu shows Done for them. Downloads nothing; ignored while an update runs.
void self_update_quiet_check(const char* current_tag);
// The state, the download in percent (0-100) and, for FAILED and DONE, a short English reason or the new tag.
int self_update_poll(int* percent, char* detail, unsigned detail_size, int game_data);

#ifdef __cplusplus
}

#include <atomic>
#include <cstdint>
#include <string>
// The updater's verified HTTPS GET, for the online mod list (online_mods.h). Both block; `error` gets a short English
// reason. The file one writes `path` and passes only a file of exactly this size and SHA-256 (lower case hex).
bool https_read_text(const std::string& url, size_t limit, std::string* text, std::string* error);
bool https_download_file(const std::string& url, const std::string& path, uint64_t size, const std::string& sha,
                         std::atomic<int>* percent, std::string* error);
#endif
