// 닌텐도 스위치용. 소리 경로와 스레드 배치는 DK64Recomp-NX(GPL-3.0)를 참고함
#include <cstdio>
#include <cstring>
#include <cmath>
#include <atomic>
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
void ob_set_data_dir(const std::string&); static bool g_nsp; static NspDirs g_dirs;
extern "C" u32 __nx_nv_transfermem_size; u32 __nx_nv_transfermem_size = 32 * 1024 * 1024;
static const char* DIR = "sdmc:/switch/ob64kr";
SDL_Window* ob_window; static PadState g_pad; static std::atomic<uint32_t> g_state; static std::atomic<float> g_x, g_y; static HidVibrationDeviceHandle g_vib[2][2]; static std::atomic<bool> g_rumble;
extern "C" bool dk64nx_wait_vsync() { return false; }
void plat_init() {
    g_nsp = envIsNso();
    if (g_nsp) { nsp_env_open(g_dirs); ob_set_data_dir(g_dirs.data); if (!g_dirs.log.empty()) { const std::string p = g_dirs.log.substr(0, g_dirs.log.size() - 4) + ".prev.log"; remove(p.c_str()); rename(g_dirs.log.c_str(), p.c_str()); } ob_writer_start(g_dirs.log); }
    else { mkdir("sdmc:/switch", 0777); mkdir(DIR, 0777); std::string l = std::string(DIR) + "/ob64kr.log", p = std::string(DIR) + "/ob64kr.prev.log"; remove(p.c_str()); rename(l.c_str(), p.c_str()); ob_writer_start(l); }
    printf("[OB64] 시작. 실행 방식 %d%s\n", (int)appletGetAppletType(), g_nsp ? " 설치형" : ""); if (g_nsp) printf("%s\n", nsp_env_note());
    if (g_nsp && g_dirs.files) {   // 업데이트는 본편의 롬을 그대로 읽는다. 다른 롬으로 만든 본편이면 확인값이 달라 여기서 막힌다
        char t[400]; snprintf(t, sizeof t, "설치된 게임의 롬을 열 수 없습니다. (0x%x)\n\n업데이트가 설치된 게임과 맞지 않습니다.\nDBI에서 업데이트만 지우면 전처럼 실행됩니다. 세이브는 그대로입니다.\n\n제작기에서 '다른 롬'을 고르고, 설치할 때 쓴 롬으로 업데이트를 다시 만들어 주세요.", g_dirs.files); plat_fatal(t); plat_exit(); }
    if (g_nsp && !g_dirs.save_ok) plat_fatal("세이브 공간을 만들지 못했습니다.\n이번에는 SD카드(switch/ob64kr)에 저장합니다.");
    if (appletGetAppletType() != AppletType_Application && appletGetAppletType() != AppletType_SystemApplication) { plat_fatal("앨범에서 실행하면 메모리가 부족합니다.\nR 버튼을 누른 채 게임을 실행해 홈브루 메뉴를 열어 주세요."); plat_exit(); }
    padConfigureInput(1, HidNpadStyleSet_NpadStandard); padInitializeDefault(&g_pad);
    hidInitializeVibrationDevices(g_vib[0], 2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld); hidInitializeVibrationDevices(g_vib[1], 2, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey);
    appletSetAutoSleepDisabled(false);
}
std::string plat_dir() { return g_nsp ? g_dirs.save : DIR; }
std::string plat_asset_dir() { return g_nsp ? g_dirs.asset : DIR; }
bool plat_installed() { return g_nsp; }
void plat_commit(const std::string& p) { if (g_nsp) nsp_env_commit(p); }
void plat_fatal(const std::string& m) { fprintf(stderr, "[오류] %s\n", m.c_str()); ErrorApplicationConfig c; errorApplicationCreate(&c, m.c_str(), nullptr); ob_writer_flush(); errorApplicationShow(&c); }
ultramodern::renderer::WindowHandle plat_window() {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) printf("[SDL] %s\n", SDL_GetError());
    ob_window = SDL_CreateWindow("ob64kr", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ob_width(), ob_height(), SDL_WINDOW_OPENGL);
    if (!ob_window) printf("[SDL] 창 실패: %s\n", SDL_GetError());
    return ob_window;
}
void plat_pump() {
    SDL_Event e; while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT) plat_exit();
    padUpdate(&g_pad); u64 k = padGetButtons(&g_pad); if (padGetButtonsDown(&g_pad) & HidNpadButton_Minus) ob_toggle_wide(); if (padGetButtonsDown(&g_pad) & HidNpadButton_StickR) ob_crt_next(); HidAnalogStickState l = padGetStickPos(&g_pad, 0), r = padGetStickPos(&g_pad, 1); uint32_t b = 0;
    static const struct { u64 nx; uint16_t n64; } map[] = {{HidNpadButton_A, 0x8000}, {HidNpadButton_B, 0x4000}, {HidNpadButton_ZL, 0x2000}, {HidNpadButton_ZR, 0x2000}, {HidNpadButton_Plus, 0x1000}, {HidNpadButton_Up, 0x0800}, {HidNpadButton_Down, 0x0400}, {HidNpadButton_Left, 0x0200}, {HidNpadButton_Right, 0x0100}, {HidNpadButton_L, 0x0020}, {HidNpadButton_R, 0x0010}, {HidNpadButton_X, 0x0008}, {HidNpadButton_Y, 0x0002}};
    static bool zr, talk;   // ZR: 대화 중에는 누르고 있는 동안 대사 빨리 넘기기, 필드에서는 네 배 속도 켜고 끄기, 다른 화면에서는 ZL과 같은 Z 버튼
    const bool held = k & HidNpadButton_ZR, talking = ob_talk_on(); if (!held) zr = talk = false; else if (talking && !zr) talk = true;
    if ((padGetButtonsDown(&g_pad) & HidNpadButton_ZR) && !talking) zr = ob_turbo_key();
    ob_talk_key(held && !zr); if (zr || talk) k &= ~(u64)HidNpadButton_ZR;
    for (auto& m : map) if (k & m.nx) b |= m.n64;
    const float th = 16000; if (r.y > th) b |= 8; if (r.y < -th) b |= 4; if (r.x < -th) b |= 2; if (r.x > th) b |= 1;
    auto ax = [](int v) { float f = v / 32767.f; return std::fabs(f) < 0.12f ? 0.f : (f > 1 ? 1.f : f < -1 ? -1.f : f); };
    g_state = b; g_x = ax(l.x); g_y = ax(l.y);
    static bool on = false; if (on != g_rumble) { on = g_rumble; HidVibrationValue v{}; v.freq_low = 160; v.freq_high = 320; v.amp_low = v.amp_high = on ? 0.35f : 0.f; HidVibrationValue two[2] = {v, v}; hidSendVibrationValues(g_vib[padIsHandheld(&g_pad) ? 0 : 1], two, 2); }
    svcSleepThread(4000000);
}
bool plat_pad(uint16_t* b, float* x, float* y) { *b = (uint16_t)g_state; *x = g_x; *y = g_y; return true; }
void plat_rumble(bool on) { g_rumble = on; }
// --- 소리: 게임 주파수 -> 48kHz
static SDL_AudioDeviceID g_dev; static SDL_AudioStream* g_stream; static uint32_t g_rate = 32000; static std::mutex g_am; static std::atomic<uint32_t> g_gap;
static void open_audio() {
    if (g_dev) return; SDL_InitSubSystem(SDL_INIT_AUDIO); SDL_AudioSpec w{}; w.freq = 48000; w.format = AUDIO_S16SYS; w.channels = 2; w.samples = 1024;
    g_dev = SDL_OpenAudioDevice(nullptr, 0, &w, nullptr, 0); if (!g_dev) { printf("[소리] 열기 실패 %s\n", SDL_GetError()); return; } SDL_PauseAudioDevice(g_dev, 0);
}
void plat_audio_rate(uint32_t hz) { std::lock_guard l(g_am); open_audio(); g_rate = hz; if (g_stream) SDL_FreeAudioStream(g_stream); g_stream = SDL_NewAudioStream(AUDIO_S16SYS, 2, hz, AUDIO_S16SYS, 2, 48000); printf("[소리] %u Hz\n", hz); }
void plat_audio(int16_t* s, size_t n) {
    std::lock_guard l(g_am); if (!g_dev || !g_stream) return; static std::vector<int16_t> t; t.resize(n);
    for (size_t i = 0; i + 1 < n; i += 2) { t[i] = s[i + 1]; t[i + 1] = s[i]; }
    SDL_AudioStreamPut(g_stream, t.data(), n * 2); int a = SDL_AudioStreamAvailable(g_stream); if (a <= 0) return;
    static std::vector<uint8_t> o; o.resize(a); a = SDL_AudioStreamGet(g_stream, o.data(), a);
    const uint32_t q = SDL_GetQueuedAudioSize(g_dev); if (q == 0) g_gap++;
    if (q > 48000 * 4 / 4) return;  // 0.25초 넘게 밀리면 버림
    SDL_QueueAudio(g_dev, o.data(), a);
}
size_t plat_audio_left() { std::lock_guard l(g_am); if (!g_dev) return 0; uint64_t f = SDL_GetQueuedAudioSize(g_dev) / 4; f = f * g_rate / 48000; uint64_t one = g_rate / 60; return f > one ? f - one : 0; }
void plat_exit() {
    printf("[OB64] 끝\n");
    if (g_nsp) { if (g_dev) SDL_PauseAudioDevice(g_dev, 1); svcSleepThread(300000000ull); ob_writer_flush(); nsp_env_close(); for (int i = 0; i < 16; i++) appletExit(); envGetExitFuncPtr()(0); }   // 막 쓴 세이브까지 확정한 뒤 홈 메뉴에 정상 종료를 알린다
    ob_writer_flush(); svcExitProcess(); __builtin_unreachable();
}

std::string plat_cpu() {
    static u64 idle0[3], t0; const u64 t = armGetSystemTick(); std::string r = ", CPU"; bool ok = true;
    for (int c = 0; c < 3; c++) { u64 v = 0; if (R_FAILED(svcGetInfo(&v, InfoType_IdleTickCount, INVALID_HANDLE, c))) ok = false; if (t0) r += " " + std::to_string(100 - int((v - idle0[c]) * 100 / (t - t0))) + "%"; idle0[c] = v; }
    t0 = t; if (uint32_t n = g_gap.exchange(0)) r += ", 소리 끊김 " + std::to_string(n); return ok ? r + (appletGetOperationMode() == AppletOperationMode_Console ? ", TV" : ", 휴대") : "";
}
