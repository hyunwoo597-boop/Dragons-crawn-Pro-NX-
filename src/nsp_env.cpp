// 설치형(NSP)으로 실행될 때의 준비: 프로그램 안의 파일, 사용자별 타이틀 세이브, 캐시 공간
#ifdef __SWITCH__
#include <cstdio>
#include <cstring>
#include <string>
#include <mutex>
#include <vector>
#include <unistd.h>
#include <sys/stat.h>
#include <switch.h>
#include "nsp_env.h"
#include "game.hpp"
static const std::string SDS = std::string("sdmc:/switch/") + game.folder; static const char* SD = SDS.c_str(); static std::string g_note; static bool g_save, g_cache; static u64 g_tid; static std::mutex g_cm;
static void note(const char* f, Result rc) { char b[160]; snprintf(b, sizeof b, f, rc); g_note += b; g_note += "\n"; }
static bool exists(const std::string& p) { struct stat s; return stat(p.c_str(), &s) == 0; }
static bool copy(const std::string& a, const std::string& b) {
    FILE* f = fopen(a.c_str(), "rb"); if (!f) return false; std::vector<char> d(0x20000); size_t n = fread(d.data(), 1, d.size(), f); fclose(f); if (!n) return false;
    FILE* g = fopen(b.c_str(), "wb"); if (!g) return false; const bool ok = fwrite(d.data(), 1, n, g) == n; return fclose(g) == 0 && ok;
}
static Result create(FsSaveDataType type, AccountUid uid, s64 size, s64 journal) {
    FsSaveDataAttribute a{}; a.application_id = g_tid; a.uid = uid; a.save_data_type = type; a.save_data_rank = FsSaveDataRank_Primary;
    FsSaveDataCreationInfo c{}; c.save_data_size = size; c.journal_size = journal; c.available_size = 0x4000; c.owner_id = g_tid; c.save_data_space_id = FsSaveDataSpaceId_User;
    FsSaveDataMetaInfo m{}; if (type == FsSaveDataType_Account) { m.size = 0x40060; m.type = FsSaveDataMetaType_Thumbnail; }
    return fsCreateSaveDataFileSystem(&a, &c, &m);
}
static bool pick_user(AccountUid& uid) {   // 실행할 때 고른 사용자
    Result rc = accountInitialize(AccountServiceType_Application); if (R_FAILED(rc)) { note("[세이브] 사용자 서비스 0x%x", rc); return false; }
    rc = accountGetPreselectedUser(&uid); if (R_FAILED(rc) || !accountUidIsValid(&uid)) { note("[세이브] 고른 사용자 없음 0x%x", rc); rc = accountGetLastOpenedUser(&uid); }
    if (R_FAILED(rc) || !accountUidIsValid(&uid)) { s32 n = 0; rc = accountListAllUsers(&uid, 1, &n); if (n < 1) rc = 1; }
    accountExit(); return R_SUCCEEDED(rc) && accountUidIsValid(&uid);
}
void nsp_env_open(NspDirs& d) {
    const std::string SAVE = std::string("save:/saves/") + game.id + ".bin";
    svcGetInfo(&g_tid, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0); Result rc = romfsInit(); if (R_FAILED(rc)) note("[설치형] 프로그램 안의 파일을 못 엶 0x%x", rc); d.files = rc;
    d.asset = "romfs:"; AccountUid uid{};
    if (pick_user(uid)) {
        rc = fsdevMountSaveData("save", g_tid, uid);
        if (R_FAILED(rc)) {   // 처음 실행: 정식 방법으로 만들고, 안 되면 직접 만든다
            s64 need = 0; const Result e = serviceDispatchInOut(appletGetServiceSession_Functions(), 20, uid, need); if (R_FAILED(e)) note("[세이브] 자동 만들기 0x%x", e);
            rc = fsdevMountSaveData("save", g_tid, uid);
            if (R_FAILED(rc)) { const Result c = create(FsSaveDataType_Account, uid, 0x400000, 0x100000); if (R_FAILED(c)) note("[세이브] 직접 만들기 0x%x", c); rc = fsdevMountSaveData("save", g_tid, uid); }
        }
        g_save = R_SUCCEEDED(rc); if (!g_save) note("[세이브] 열기 실패 0x%x", rc);
    }
    const AccountUid none{}; rc = fsdevMountCacheStorage("cache", g_tid, 0);
    if (R_FAILED(rc)) { const Result c = create(FsSaveDataType_Cache, none, 0x1000000, 0x400000); if (R_FAILED(c)) note("[캐시] 만들기 0x%x", c); rc = fsdevMountCacheStorage("cache", g_tid, 0); }
    g_cache = R_SUCCEEDED(rc); if (!g_cache) note("[캐시] 열기 실패 0x%x", rc);
    if (!g_save || !g_cache) { mkdir("sdmc:/switch", 0777); mkdir(SD, 0777); }
    d.save = g_save ? "save:" : SD; d.data = g_cache ? "cache:" : g_save ? "save:/cache" : SD; if (d.data == "save:/cache") mkdir("save:/cache", 0777);
    d.save_ok = g_save; mkdir((d.data + "/mods").c_str(), 0777); mkdir((d.data + "/mod_config").c_str(), 0777); nsp_env_commit(d.data);   // 런타임이 요구하는 빈 폴더
    if (g_save && !exists(SAVE)) {   // NRO판에서 하던 세이브가 SD카드에 있으면 처음 한 번 가져온다
        mkdir("save:/saves", 0777); const std::string old = std::string(SD) + "/saves/" + game.id + ".bin";
        if (exists(old)) { const bool ok = copy(old, SAVE.c_str()); if (!ok) unlink(SAVE.c_str()); g_note += ok ? "[세이브] SD카드의 세이브를 가져옴\n" : "[세이브] SD카드의 세이브를 가져오지 못함\n"; }
        nsp_env_commit("save:");
    }
    char b[200]; snprintf(b, sizeof b, "[설치형] 타이틀 %016lX, 세이브 %s, 캐시 %s", g_tid, d.save.c_str(), d.data.c_str()); g_note += b;
    d.log = exists(SD) ? std::string(SD) + "/" + game.folder + "_nsp.log" : "";   // 폴더가 있을 때만 로그를 남긴다
}
const char* nsp_env_note() { return g_note.c_str(); }
void nsp_env_commit(const std::string& path) {
    const char* dev = g_save && !path.compare(0, 5, "save:") ? "save" : g_cache && !path.compare(0, 6, "cache:") ? "cache" : nullptr; if (!dev) return;
    Result rc = 0; for (int i = 0; i < 50; i++) { { std::lock_guard l(g_cm); rc = fsdevCommitDevice(dev); } if (R_SUCCEEDED(rc)) return; svcSleepThread(20000000ull); }   // 다른 스레드가 파일을 쓰는 중이면 잠깐 뒤에 다시
    printf("[저장 공간] %s 확정 실패 0x%x\n", dev, rc);
}
void nsp_env_close() { if (g_save) { nsp_env_commit("save:"); fsdevUnmountDevice("save"); } if (g_cache) fsdevUnmountDevice("cache"); }
#endif
