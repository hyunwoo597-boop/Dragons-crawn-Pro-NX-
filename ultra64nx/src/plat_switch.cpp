// 닌텐도 스위치용
#ifdef __SWITCH__
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <switch.h>
#include "net.hpp"
#include "plat.hpp"
#include "title.h"
static const std::string ROOT = "sdmc:/switch/Ultra64NX"; static Framebuffer fb; static bool fb_on; static PadState pad; static PadRepeater rep; static bool ns_ok;
static void log(const char* f, auto... a) { if (FILE* o = fopen((ROOT + "/log.txt").c_str(), "a")) { fprintf(o, f, a...); fputc('\n', o); fclose(o); } }      // 문제가 생겼을 때 까닭을 남긴다
static std::string code(Result rc) { char t[40]; snprintf(t, sizeof t, "%04d-%04d", 2000 + R_MODULE(rc), R_DESCRIPTION(rc)); return t; }
[[noreturn]] static void stop(const std::string& what, Result rc) { log("실패: %s %s (0x%x)", what.c_str(), code(rc).c_str(), rc); throw Fail(what + "\n오류 번호 " + code(rc)); }
static void must(Result rc, const char* what) { if (R_FAILED(rc)) stop(what, rc); }
std::string net_ca() { return "romfs:/ca.pem"; }
extern "C" { extern char** __system_argv; extern int __system_argc; }
namespace plat {
bool init(std::string& e) {
    mkdir("sdmc:/switch", 0777); mkdir(ROOT.c_str(), 0777); for (const char* d : {"/roms", "/patches", "/covers", "/filter", "/games"}) mkdir((ROOT + d).c_str(), 0777); remove((ROOT + "/log.txt").c_str()); const u32 v = hosversionGet(); log("울트라64NX 시작. 펌웨어 %u.%u.%u, 실행 방식 %d", HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v), (int)appletGetAppletType());
    make_random = [](uint8_t* d, size_t n) { randomGet(d, n); }; Result rc = romfsInit(); if (R_FAILED(rc)) { e = "romfs"; log("romfs 0x%x", rc); return false; }
    rc = plInitialize(PlServiceType_User); if (R_FAILED(rc)) { log("글꼴 0x%x", rc); return false; } rc = nsInitialize(); ns_ok = R_SUCCEEDED(rc); if (!ns_ok) log("ns 0x%x", rc);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard); padInitializeDefault(&pad); padRepeaterInitialize(&rep, 24, 6); hidInitializeTouchScreen(); rc = framebufferCreate(&fb, nwindowGetDefault(), 1280, 720, PIXEL_FORMAT_RGBA_8888, 2); if (R_FAILED(rc)) { log("화면 0x%x", rc); return false; } framebufferMakeLinear(&fb); fb_on = true; return true;
}
void quit() { if (fb_on) framebufferClose(&fb); if (ns_ok) nsExit(); plExit(); romfsExit(); }
bool poll(Input& in) {
    in = {}; if (!appletMainLoop()) return false; padUpdate(&pad); constexpr u64 dirs = HidNpadButton_AnyLeft | HidNpadButton_AnyRight | HidNpadButton_AnyUp | HidNpadButton_AnyDown; padRepeaterUpdate(&rep, padGetButtons(&pad) & dirs); const u64 k = padGetButtonsDown(&pad) | padRepeaterGetButtons(&rep);
    static const struct { u64 nx; uint32_t me; } map[] = {{HidNpadButton_A, A}, {HidNpadButton_B, B}, {HidNpadButton_X, X}, {HidNpadButton_Y, Y}, {HidNpadButton_AnyUp, UP}, {HidNpadButton_AnyDown, DOWN}, {HidNpadButton_AnyLeft, LEFT}, {HidNpadButton_AnyRight, RIGHT}, {HidNpadButton_Plus, PLUS}, {HidNpadButton_Minus, MINUS}}; for (auto& m : map) if (k & m.nx) in.down |= m.me;
    static bool held; static int x, y, x0, y0; HidTouchScreenState t{}; if (hidGetTouchScreenStates(&t, 1) && t.count > 0) { x = t.touches[0].x; y = t.touches[0].y; if (!held) { x0 = x; y0 = y; } held = true; } else if (held) { held = false; if (abs(x - x0) < 24 && abs(y - y0) < 24) { in.tap = true; in.x = x0; in.y = y0; } }
    static u64 last; const u64 now = armTicksToNs(armGetSystemTick()); if (now - last < 16000000) svcSleepThread(16000000 - (now - last)); last = armTicksToNs(armGetSystemTick()); return true;
}
void present(const uint32_t* px) { u32 stride = 0; auto* d = (uint8_t*)framebufferBegin(&fb, &stride); for (int y = 0; y < 720; y++) memcpy(d + y * stride, px + y * 1280, 1280 * 4); framebufferEnd(&fb); }
std::string root() { return ROOT; } std::string data() { return "romfs:"; }
std::vector<std::string> rom_dirs() { return {ROOT + "/roms", ROOT, "sdmc:/roms/n64", "sdmc:/roms", "sdmc:/n64", "sdmc:/"}; } std::vector<std::string> key_files() { return {"sdmc:/switch/prod.keys", ROOT + "/prod.keys", "sdmc:/prod.keys"}; }
std::vector<Font> fonts() {      // 기기에 든 글꼴. 한국어에 맞는 차례로 받는다
    PlFontData f[PlSharedFontType_Total]; s32 n = 0; u64 lang = 0; std::vector<Font> v; if (R_SUCCEEDED(setInitialize())) { setMakeLanguageCode(SetLanguage_KO, &lang); setExit(); } if (R_FAILED(plGetSharedFont(lang, f, PlSharedFontType_Total, &n))) n = 0;
    if (!n) for (PlSharedFontType t : {PlSharedFontType_KO, PlSharedFontType_Standard}) if (R_SUCCEEDED(plGetSharedFontByType(&f[n], t))) n++; for (s32 i = 0; i < n; i++) v.push_back({(const uint8_t*)f[i].address, f[i].size, 0}); return v;
}
int installed(uint64_t t, std::string& ver) {
    ver.clear(); if (!ns_ok) return -1; bool on = false; if (R_FAILED(nsIsAnyApplicationEntityInstalled(t, &on))) return -1; if (!on) return 0; auto* c = (NsApplicationControlData*)calloc(1, sizeof(NsApplicationControlData)); u64 n = 0;
    if (c && R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, t, c, sizeof *c, &n)) && n >= sizeof c->nacp) ver.assign(c->nacp.display_version, strnlen(c->nacp.display_version, sizeof c->nacp.display_version)); free(c); return 1;
}
bool enough_memory() { const AppletType t = appletGetAppletType(); return t == AppletType_Application || t == AppletType_SystemApplication; }
uint64_t host_title() { u64 t = 0; svcGetInfo(&t, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0); return t; }
int64_t free_space(bool nand) { s64 n = 0; return ns_ok && R_SUCCEEDED(nsGetFreeSpaceSize(nand ? NcmStorageId_BuiltInUser : NcmStorageId_SdCard, &n)) ? n : -1; }
void install(const Package& p, const GameInfo& g, bool nand, const Progress& pr) {
    // 차례: 새 파일을 임시 자리에 모두 쓴다 -> 옛 게임을 지운다(세이브는 남는다) -> 임시 파일을 제자리로 옮기고 목록에 올린다. 지우기 전까지 실패하면 옛 게임은 그대로다
    if (!ns_ok) throw Fail("설치 기능을 쓸 수 없습니다"); const NcmStorageId id = nand ? NcmStorageId_BuiltInUser : NcmStorageId_SdCard; log("설치 %016lX %s, %s", g.tid, g.version.c_str(), nand ? "본체" : "SD");
    struct Session { NcmContentStorage cs{}; NcmContentMetaDatabase db{}; bool a = false, b = false, c = false; ~Session() { if (c) ncmContentMetaDatabaseClose(&db); if (b) ncmContentStorageClose(&cs); if (a) ncmExit(); } } s; must(ncmInitialize(), "설치 기능을 열지 못했습니다"); s.a = true; must(ncmOpenContentStorage(&s.cs, id), "저장 공간을 열지 못했습니다"); s.b = true; must(ncmOpenContentMetaDatabase(&s.db, id), "게임 목록을 열지 못했습니다"); s.c = true;
    const auto parts = nsp_order(p); NcmPlaceHolderId ph[3]; NcmContentId cid[3]; bool made[3] = {}, put[3] = {}; size_t total = 0, done = 0; for (auto* n : parts) total += n->data.size(); NcmContentMetaKey key{}; key.id = g.tid; key.type = NcmContentMetaType_Application; key.install_type = NcmContentInstallType_Full; bool listed = false;
    try {
        for (int i = 0; i < 3; i++) { const Bytes& d = parts[i]->data; memcpy(cid[i].c, parts[i]->hash, 16); must(ncmContentStorageGeneratePlaceHolderId(&s.cs, &ph[i]), "임시 자리를 만들지 못했습니다"); must(ncmContentStorageCreatePlaceHolder(&s.cs, &cid[i], &ph[i], d.size()), "임시 자리를 만들지 못했습니다"); made[i] = true;
            for (size_t at = 0; at < d.size();) { const size_t n = std::min<size_t>(d.size() - at, 0x400000); must(ncmContentStorageWritePlaceHolder(&s.cs, &ph[i], at, &d[at], n), "파일을 쓰지 못했습니다"); at += n; done += n; pr(.95f * done / total); } }
        bool old = false; nsIsAnyApplicationEntityInstalled(g.tid, &old); if (old) must(nsDeleteApplicationCompletely(g.tid), "전에 설치한 게임을 지우지 못했습니다");
        for (int i = 0; i < 3; i++) { must(ncmContentStorageRegister(&s.cs, &cid[i], &ph[i]), "파일을 제자리로 옮기지 못했습니다"); made[i] = false; put[i] = true; }
        struct { NcmContentMetaHeader h; NcmApplicationMetaExtendedHeader x; NcmContentInfo c[3]; } m{}; static_assert(sizeof m == 8 + 16 + 3 * 24); m.h.extended_header_size = sizeof m.x; m.h.content_count = 3; m.x.patch_id = g.tid + 0x800;
        for (int i = 0; i < 3; i++) { const int k = (i + 2) % 3; m.c[i].content_id = cid[k]; ncmU64ToContentInfoSize(parts[k]->data.size(), &m.c[i]); m.c[i].content_type = parts[k]->type; }      // 목록 파일, 실행 파일, 게임 정보의 차례
        must(ncmContentMetaDatabaseSet(&s.db, &key, &m, sizeof m), "게임 목록에 올리지 못했습니다"); listed = true; must(ncmContentMetaDatabaseCommit(&s.db), "게임 목록을 저장하지 못했습니다"); must(title_push_record(g.tid, &key, id), "홈 메뉴에 올리지 못했습니다"); title_refresh(g.tid); log("설치 끝"); pr(1);
    } catch (...) { for (int i = 0; i < 3; i++) if (made[i]) ncmContentStorageDeletePlaceHolder(&s.cs, &ph[i]); if (listed) { ncmContentMetaDatabaseRemove(&s.db, &key); ncmContentMetaDatabaseCommit(&s.db); } for (int i = 0; i < 3; i++) if (put[i]) ncmContentStorageDelete(&s.cs, &cid[i]); throw; }
}
Online::Online() {
    NifmInternetConnectionStatus st{}; NifmInternetConnectionType ty{}; u32 bars = 0; Result rc = nifmInitialize(NifmServiceType_User); if (R_SUCCEEDED(rc)) { rc = nifmGetInternetConnectionStatus(&ty, &bars, &st); nifmExit(); } if (R_FAILED(rc) || st != NifmInternetConnectionStatus_Connected) { log("인터넷 연결 없음 0x%x %d", rc, (int)st); throw Fail("인터넷에 연결돼 있지 않습니다.\n스위치의 인터넷 설정을 확인해 주세요."); }
    rc = socketInitializeDefault(); if (R_FAILED(rc)) stop("인터넷 기능을 켜지 못했습니다", rc); try { net_open(); } catch (...) { socketExit(); throw; }
}
Online::~Online() { net_close(); socketExit(); }
std::string feed() { return "https://raw.githubusercontent.com/hyunwoo597-boop/Dragons-crawn-Pro-NX-/ultra64nx-update/"; }
std::string self() { const std::string p = __system_argc > 0 && __system_argv[0] ? __system_argv[0] : ""; return p.size() > 4 && p.substr(p.size() - 4) == ".nro" ? p : ROOT + "/Ultra64NX.nro"; } void drop_data() { romfsExit(); }
bool launch(const std::string& nro, const std::string& rom) { if (!envHasNextLoad()) return false; const Result rc = envSetNextLoad(nro.c_str(), (rom.empty() ? "\"" + nro + "\"" : nro + " " + rom).c_str()); log("바로 하기 %s 0x%x", nro.c_str(), rc); return R_SUCCEEDED(rc); }
bool keyboard(const std::string& head, std::string& text) { SwkbdConfig k; if (R_FAILED(swkbdCreate(&k, 0))) return false; swkbdConfigMakePresetDefault(&k); swkbdConfigSetHeaderText(&k, head.c_str()); swkbdConfigSetInitialText(&k, text.c_str()); swkbdConfigSetStringLenMax(&k, 40); char t[256] = {}; const Result rc = swkbdShow(&k, t, sizeof t); swkbdClose(&k); if (R_FAILED(rc)) return false; text = t; return true; }
void busy(bool on) { appletSetAutoSleepDisabled(on); appletSetCpuBoostMode(on ? ApmCpuBoostMode_FastLoad : ApmCpuBoostMode_Normal); if (on) appletLockExit(); else appletUnlockExit(); }      // 작업 중에는 저절로 잠들거나 꺼지지 않게 한다
}
#endif
