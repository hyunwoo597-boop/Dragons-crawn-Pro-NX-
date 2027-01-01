// 닌텐도 스위치용
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>
#include <unistd.h>
#include <sys/stat.h>
#include <SDL.h>
#include <switch.h>
#include "plat.hpp"
#include "video.hpp"
#include "writer.h"
#include "nsp_env.h"
static bool g_nsp; static NspDirs g_dirs; static const char* DIR = "sdmc:/switch/n64nsp";
extern "C" u32 __nx_nv_transfermem_size; u32 __nx_nv_transfermem_size = 32 * 1024 * 1024;
SDL_Window* ob_window; static PadState g_pads[4]; static HidVibrationDeviceHandle g_vib[4][3][2]; static std::atomic<bool> g_rumble[4];
void plat_init() {
    g_nsp = envIsNso(); const auto logs = [](const std::string& l) { if (l.empty()) { ob_writer_start(l); return; } const std::string p = l.substr(0, l.size() - 4) + ".prev.log"; remove(p.c_str()); rename(l.c_str(), p.c_str()); ob_writer_start(l); };
    if (g_nsp) { nsp_env_open(g_dirs); logs(g_dirs.log); } else { mkdir("sdmc:/switch", 0777); mkdir(DIR, 0777); mkdir((std::string(DIR) + "/cache").c_str(), 0777); logs(std::string(DIR) + "/n64nsp.log"); }
    printf("[N64] 시작. 실행 방식 %d%s\n", (int)appletGetAppletType(), g_nsp ? " 설치형" : ""); if (g_nsp) printf("%s\n", nsp_env_note());
    if (g_nsp && g_dirs.files) { char t[400]; snprintf(t, sizeof t, "설치된 게임의 롬을 열 수 없습니다. (0x%x)\n\n업데이트가 설치된 게임과 맞지 않습니다.\nDBI에서 업데이트만 지우면 전처럼 실행됩니다. 세이브는 그대로입니다.\n\n설치할 때 쓴 롬으로 업데이트를 다시 만들어 주세요.", g_dirs.files); plat_fatal(t); plat_exit(); }
    if (g_nsp && !g_dirs.save_ok) plat_fatal("세이브 공간을 만들지 못했습니다.\n이번에는 SD카드(switch/n64nsp)에 저장합니다.");
    if (!g_nsp && appletGetAppletType() != AppletType_Application && appletGetAppletType() != AppletType_SystemApplication) { plat_fatal("앨범에서 실행하면 메모리가 부족합니다.\nR 버튼을 누른 채 게임을 실행해 홈브루 메뉴를 열어 주세요."); plat_exit(); }
    padConfigureInput(4, HidNpadStyleSet_NpadStandard); padInitialize(&g_pads[0], HidNpadIdType_No1, HidNpadIdType_Handheld); for (int i = 1; i < 4; i++) padInitialize(&g_pads[i], (HidNpadIdType)(HidNpadIdType_No1 + i));
    for (int i = 0; i < 4; i++) { const auto id = (HidNpadIdType)(HidNpadIdType_No1 + i); hidInitializeVibrationDevices(g_vib[i][0], 2, id, HidNpadStyleTag_NpadFullKey); hidInitializeVibrationDevices(g_vib[i][1], 2, id, HidNpadStyleTag_NpadJoyDual); }
    hidInitializeVibrationDevices(g_vib[0][2], 2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld); svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2);   // 소리와 기록은 0번 코어에 남긴다
}
std::string plat_dir() { return g_nsp ? g_dirs.save : DIR; } std::string plat_data() { return g_nsp ? g_dirs.data : std::string(DIR) + "/cache"; } std::string plat_rom() { return g_nsp ? g_dirs.asset + "/rom.z64" : std::string(DIR) + "/rom.z64"; }
void plat_commit(const std::string& p) { if (g_nsp) nsp_env_commit(p); }
void plat_fatal(const std::string& m) { fprintf(stderr, "[오류] %s\n", m.c_str()); ErrorApplicationConfig c; errorApplicationCreate(&c, m.c_str(), nullptr); ob_writer_flush(); errorApplicationShow(&c); }
extern "C" void nx_no_code(unsigned rc) { char t[200]; snprintf(t, sizeof t, "게임을 돌릴 메모리를 준비하지 못했습니다. (0x%x)\n\n스위치를 다시 시작한 뒤 실행해 주세요.", rc); plat_fatal(t); plat_exit(); }
bool plat_window() {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) printf("[SDL] %s\n", SDL_GetError());
    ob_window = SDL_CreateWindow("n64", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ob_width(), ob_height(), SDL_WINDOW_OPENGL); if (!ob_window) printf("[SDL] 창 실패: %s\n", SDL_GetError()); return ob_window != nullptr;
}
static std::atomic<bool> g_fast;
bool plat_pump() {
    SDL_Event e; while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT) return false;
    for (auto& p : g_pads) padUpdate(&p); const u64 d = padGetButtonsDown(&g_pads[0]), k = padGetButtons(&g_pads[0]);
    if (d & HidNpadButton_Minus) ob_toggle_wide(); if (d & HidNpadButton_StickR) ob_crt_next(); if (d & HidNpadButton_StickL) host_pak_next(); g_fast = k & HidNpadButton_ZR;
    static bool on[4]; static u64 again; const u64 t = armGetSystemTick(); const bool keep = armTicksToNs(t - again) > 50000000; if (keep) again = t;
    for (int i = 0; i < 4; i++) { const bool want = g_rumble[i]; if (want == on[i] && !(want && keep)) continue; on[i] = want; HidVibrationValue v{}; v.freq_low = 160; v.freq_high = 320; v.amp_low = v.amp_high = want ? 0.4f : 0.f; HidVibrationValue two[2] = {v, v};
        const u32 s = padGetStyleSet(&g_pads[i]); hidSendVibrationValues(g_vib[i][s & HidNpadStyleTag_NpadFullKey ? 0 : s & HidNpadStyleTag_NpadJoyDual ? 1 : i ? 1 : 2], two, 2); }
    return true;
}
void plat_pads(Pad (&p)[4]) {
    static const struct { u64 nx; uint16_t n64; } map[] = {{HidNpadButton_A, 0x8000}, {HidNpadButton_B, 0x4000}, {HidNpadButton_ZL, 0x2000}, {HidNpadButton_Plus, 0x1000}, {HidNpadButton_Up, 0x0800}, {HidNpadButton_Down, 0x0400}, {HidNpadButton_Left, 0x0200}, {HidNpadButton_Right, 0x0100}, {HidNpadButton_L, 0x0020}, {HidNpadButton_R, 0x0010}, {HidNpadButton_X, 0x0008}, {HidNpadButton_Y, 0x0002}};
    auto ax = [](int v) { float f = v / 32767.f; const float a = std::fabs(f); return a < 0.10f ? 0.f : std::copysign(std::min(1.f, (a - 0.10f) / 0.86f), f); };
    for (int i = 0; i < 4; i++) { const u64 k = padGetButtons(&g_pads[i]); const HidAnalogStickState l = padGetStickPos(&g_pads[i], 0), r = padGetStickPos(&g_pads[i], 1); uint16_t b = 0; for (auto& m : map) if (k & m.nx) b |= m.n64;
        const int th = 16000; if (r.y > th) b |= 8; if (r.y < -th) b |= 4; if (r.x < -th) b |= 2; if (r.x > th) b |= 1; p[i] = {b, ax(l.x), ax(l.y), i == 0 || padIsConnected(&g_pads[i])}; }
}
bool plat_fast() { return g_fast; }
void plat_rumble(int port, bool on) { if (port >= 0 && port < 4) g_rumble[port] = on; }
// --- 소리: 44.1kHz -> 48kHz
static SDL_AudioDeviceID g_dev; static SDL_AudioStream* g_stream; static uint32_t g_gap;
void plat_audio(const int16_t* s, size_t n, unsigned rate) {
    if (!g_dev) { SDL_InitSubSystem(SDL_INIT_AUDIO); SDL_AudioSpec w{}; w.freq = 48000; w.format = AUDIO_S16SYS; w.channels = 2; w.samples = 1024; g_dev = SDL_OpenAudioDevice(nullptr, 0, &w, nullptr, 0); if (!g_dev) { static bool once; if (!once) printf("[소리] 열기 실패 %s\n", SDL_GetError()); once = true; return; } SDL_PauseAudioDevice(g_dev, 0); g_stream = SDL_NewAudioStream(AUDIO_S16SYS, 2, rate, AUDIO_S16SYS, 2, 48000); }
    SDL_AudioStreamPut(g_stream, s, n * 4); int a = SDL_AudioStreamAvailable(g_stream); if (a <= 0) return; static std::vector<uint8_t> o; o.resize(a); a = SDL_AudioStreamGet(g_stream, o.data(), a);
    const uint32_t q = SDL_GetQueuedAudioSize(g_dev); if (q == 0) g_gap++; if (q > 48000) return; SDL_QueueAudio(g_dev, o.data(), a);   // 0.25초 넘게 밀리면 버림
}
double plat_audio_left() { return g_dev ? SDL_GetQueuedAudioSize(g_dev) / (48000.0 * 4) : -1; }
std::string plat_stat() {
    static u64 idle0[3], t0; const u64 t = armGetSystemTick(); std::string r = ", CPU"; for (int c = 0; c < 3; c++) { u64 v = 0; svcGetInfo(&v, InfoType_IdleTickCount, INVALID_HANDLE, c); if (t0) r += " " + std::to_string(100 - int((v - idle0[c]) * 100 / (t - t0))) + "%"; idle0[c] = v; } t0 = t;
    if (g_gap) r += ", 소리 끊김 " + std::to_string(g_gap); g_gap = 0; return r + (appletGetOperationMode() == AppletOperationMode_Console ? ", TV" : ", 휴대");
}
void plat_exit() {
    printf("[N64] 끝\n"); if (g_dev) SDL_PauseAudioDevice(g_dev, 1); ob_writer_flush();
    if (g_nsp) { svcSleepThread(200000000ull); ob_writer_flush(); nsp_env_close(); for (int i = 0; i < 16; i++) appletExit(); envGetExitFuncPtr()(0); }
    svcExitProcess(); __builtin_unreachable();
}
