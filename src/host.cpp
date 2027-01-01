// Mupen64Plus-Next(libretro 코어)를 설치형 게임 하나로 돌리는 껍데기. 롬 하나를 열어 화면, 소리, 버튼, 세이브를 이어 준다.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>
#include "libretro.h"
#include "plat.hpp"
#include "video.hpp"
#include "writer.h"
#include "gl_keep.hpp"
extern "C" {
#include "api/m64p_types.h"
extern m64p_rom_settings ROM_SETTINGS; extern m64p_rom_header ROM_HEADER;
struct config { char mark[16]; unsigned cap, len; char text[8192]; }; extern volatile struct config ob_config_slot;
int nx_host_keys(int port, uint32_t* v); unsigned nx_save_shaders(void);
}
static const auto T0 = std::chrono::steady_clock::now();
double ob_now() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - T0).count(); }
// ---- 설정 ----
static std::map<std::string, std::string> g_conf, g_var; static bool g_dirty;
static std::string conf(const char* k, const char* d = "") { auto i = g_conf.find(k); return i == g_conf.end() ? d : i->second; }
static void read_config() {
    std::string s; const unsigned n = ob_config_slot.len; if (n && n <= sizeof ob_config_slot.text) { s.resize(n); for (unsigned i = 0; i < n; i++) s[i] = ob_config_slot.text[i]; }
#ifndef __SWITCH__
    if (FILE* f = fopen("config.txt", "rb")) { char b[8192]; s.assign(b, fread(b, 1, sizeof b, f)); fclose(f); }
#endif
    for (size_t i = 0; i < s.size();) { size_t e = s.find('\n', i); if (e == std::string::npos) e = s.size(); std::string l = s.substr(i, e - i); i = e + 1; if (!l.empty() && l.back() == '\r') l.pop_back(); const size_t q = l.find('='); if (q != std::string::npos && l[0] != '#') g_conf[l.substr(0, q)] = l.substr(q + 1); }
    for (auto& [k, v] : g_conf) printf("[설정] %s=%s\n", k.c_str(), v.c_str());
}
static void var(const char* k, const std::string& v) { auto& x = g_var[std::string("mupen64plus-") + k]; if (x != v) { x = v; g_dirty = true; } }
// ---- 화면 ----
static retro_hw_render_callback g_hw; static GLuint g_fbo, g_color, g_depth; static int g_w = 960, g_h = 720; static bool g_hack, g_fresh; static uint32_t n_new, n_run;
static std::atomic<int> g_wide{-1};
static int wide() { int w = g_wide; if (w < 0) { w = conf("stretch", "0") == "1"; if (FILE* f = fopen((plat_dir() + "/screen.txt").c_str(), "r")) { w = fgetc(f) == '1'; fclose(f); } g_wide = w; } return w; }
bool ob_is_wide() { return g_hack || wide(); }
void ob_toggle_wide() { const int w = !wide(); g_wide = w; ob_write_later(plat_dir() + "/screen.txt", w ? "1\n" : "0\n"); printf("[화면] %s\n", w ? "꽉 찬 화면" : "원래 비율 4:3"); }
static bool make_target() {
    Gl& g = Gl::get(); auto rb = (PFNGLGENRENDERBUFFERSPROC)ob_gl_proc("glGenRenderbuffers"); auto bb = (PFNGLBINDRENDERBUFFERPROC)ob_gl_proc("glBindRenderbuffer"); auto st = (PFNGLRENDERBUFFERSTORAGEPROC)ob_gl_proc("glRenderbufferStorage"); auto at = (PFNGLFRAMEBUFFERRENDERBUFFERPROC)ob_gl_proc("glFramebufferRenderbuffer");
    g_color = g.texture(0, GL_RGBA8, g_w, g_h, GL_LINEAR, GL_CLAMP_TO_EDGE); rb(1, &g_depth); bb(GL_RENDERBUFFER, g_depth); st(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, g_w, g_h);
    g.GenFramebuffers(1, &g_fbo); g.BindFramebuffer(GL_FRAMEBUFFER, g_fbo); g.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_color, 0); at(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_depth);
    const bool ok = g.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE; g.BindFramebuffer(GL_FRAMEBUFFER, 0); g.BindTexture(GL_TEXTURE_2D, 0); return ok;
}
static void present() {
    { GlKeep keep; Gl& g = keep.g; static auto blit = (PFNGLBLITFRAMEBUFFERPROC)ob_gl_proc("glBlitFramebuffer"); static auto cc = (PFNGLCLEARCOLORPROC)ob_gl_proc("glClearColor"); static auto cl = (PFNGLCLEARPROC)ob_gl_proc("glClear");
      const int w = ob_width(), h = ob_height(), pw = ob_is_wide() ? w : h * 4 / 3, x = (w - pw) / 2; GLfloat c[4]; static auto gf = (PFNGLGETFLOATVPROC)ob_gl_proc("glGetFloatv"); gf(GL_COLOR_CLEAR_VALUE, c);
      g.BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0); g.BindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo); cc(0, 0, 0, 1); cl(GL_COLOR_BUFFER_BIT); cc(c[0], c[1], c[2], c[3]);
      blit(0, 0, g_w, g_h, x, 0, x + pw, h, GL_COLOR_BUFFER_BIT, pw == g_w && h == g_h ? GL_NEAREST : GL_LINEAR); }
    ob_crt_draw(ob_is_wide()); ob_video_swap();
}
static void on_video(const void* d, unsigned, unsigned, size_t) { if (d == RETRO_HW_FRAME_BUFFER_VALID) { g_fresh = true; n_new++; } }
// ---- 소리 ----
static std::atomic<bool> g_mute; static size_t on_audio(const int16_t* s, size_t n) { if (!g_mute) plat_audio(s, n, 44100); return n; }
static void on_sample(int16_t l, int16_t r) { const int16_t s[2] = {l, r}; on_audio(s, 1); }
// ---- 버튼 ----
static Pad g_pad[4]; static float g_range = 80;
int nx_host_keys(int port, uint32_t* v) {   // mupen64plus의 BUTTONS 배치: 아래 바이트 A B Z S ↑↓←→(7~0), 다음 바이트 - - L R C↑↓←→, 그다음 X, Y
    const Pad p = g_pad[port & 3]; const float r = std::sqrt(p.x * p.x + p.y * p.y), k = r > 1 ? 1 / r : 1; const int x = (int)std::lround(p.x * k * g_range), y = (int)std::lround(p.y * k * g_range);
    *v = (uint32_t)(p.b >> 8) | (uint32_t)(p.b & 0x3F) << 8 | (uint32_t)(uint8_t)x << 16 | (uint32_t)(uint8_t)y << 24; return 1;
}
static void on_poll() { plat_pads(g_pad); }
static int16_t on_input(unsigned, unsigned, unsigned, unsigned) { return 0; }
static bool on_rumble(unsigned port, retro_rumble_effect e, uint16_t s) { if (e == RETRO_RUMBLE_STRONG) plat_rumble(port, s > 0); return true; }
static int g_paks[4];   // 0 메모리팩, 1 진동팩
static void set_pak(int i, int kind) { g_paks[i] = kind; static const char* n[] = {"memory", "rumble", "none"}; char k[8]; snprintf(k, sizeof k, "pak%d", i + 1); var(k, n[kind]); }
void host_pak_next() { const int k = g_paks[0] == 0; for (int i = 0; i < 4; i++) set_pak(i, k); printf("[컨트롤러] %s\n", k ? "진동팩" : "메모리팩"); ob_write_later(plat_dir() + "/pak.txt", k ? "1\n" : "0\n"); if (k) { plat_rumble(0, true); std::this_thread::sleep_for(std::chrono::milliseconds(150)); plat_rumble(0, false); } }
// ---- libretro 환경 ----
static void on_log(retro_log_level l, const char* f, ...) { if (l < RETRO_LOG_INFO) return; static int n; if (l < RETRO_LOG_ERROR && ++n > 400) return; va_list a; va_start(a, f); vprintf(f, a); va_end(a); const size_t z = strlen(f); if (!z || f[z - 1] != '\n') printf("\n"); }
static retro_time_t now_us() { return (retro_time_t)(ob_now() * 1e6); } static uint64_t cpu_features() { return 0; } static retro_perf_tick_t ticks() { return (retro_perf_tick_t)(ob_now() * 1e9); } static void perf_none(retro_perf_counter*) {} static void perf_log() {}
static void clear_waits(unsigned, void*) {}
static bool on_env(unsigned c, void* d) {
    switch (c & ~(unsigned)RETRO_ENVIRONMENT_EXPERIMENTAL) {
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY & ~RETRO_ENVIRONMENT_EXPERIMENTAL: { static std::string s = plat_data(); *(const char**)d = s.c_str(); return true; }
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *(retro_pixel_format*)d == RETRO_PIXEL_FORMAT_XRGB8888;
        case RETRO_ENVIRONMENT_SET_HW_RENDER: { auto* h = (retro_hw_render_callback*)d; printf("[화면] 필요한 GL %u.%u (종류 %d)\n", h->version_major, h->version_minor, h->context_type); h->get_current_framebuffer = [] { return (uintptr_t)g_fbo; }; h->get_proc_address = [](const char* n) { return (retro_proc_address_t)ob_gl_proc(n); }; g_hw = *h; return true; }
        case RETRO_ENVIRONMENT_GET_VARIABLE: { auto* v = (retro_variable*)d; auto i = g_var.find(v->key); v->value = i == g_var.end() ? nullptr : i->second.c_str(); return v->value != nullptr; }
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool*)d = g_dirty; g_dirty = false; return true;
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((retro_log_callback*)d)->log = on_log; return true;
        case RETRO_ENVIRONMENT_GET_PERF_INTERFACE: *(retro_perf_callback*)d = {now_us, cpu_features, ticks, perf_none, perf_none, perf_none, perf_log}; return true;
        case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE: ((retro_rumble_interface*)d)->set_rumble_state = on_rumble; return true;
        case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *(unsigned*)d = 2; return true;
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2: case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL: {
            const auto* o = c == RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2 ? (retro_core_options_v2*)d : ((retro_core_options_v2_intl*)d)->us; for (auto* q = o->definitions; q->key; q++) g_var.emplace(q->key, q->default_value ? q->default_value : q->values[0].value); return true; }
        case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool*)d = true; return true;
        case 0x800003: /* GET_CLEAR_ALL_THREAD_WAITS_CB */ *(retro_environment_t*)d = [](unsigned, void*) { return true; }; return true;
        case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS: case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO & ~RETRO_ENVIRONMENT_EXPERIMENTAL: case RETRO_ENVIRONMENT_SET_MEMORY_MAPS & ~RETRO_ENVIRONMENT_EXPERIMENTAL: return true;
        case RETRO_ENVIRONMENT_GET_LANGUAGE: *(unsigned*)d = RETRO_LANGUAGE_ENGLISH; return true;
    }
    return false;
}
// ---- 세이브 ----
static std::vector<uint8_t> g_saved, g_seen; static double g_changed = -1; static std::string save_path() { return plat_dir() + "/game.srm"; }   // RetroArch의 .srm과 같은 모양
static void load_save() {
    const size_t n = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM); auto* m = (uint8_t*)retro_get_memory_data(RETRO_MEMORY_SAVE_RAM); if (!n || !m) return;
    if (FILE* f = fopen(save_path().c_str(), "rb")) { std::vector<uint8_t> b(n); const size_t k = fread(b.data(), 1, n, f); fclose(f); if (k == n) memcpy(m, b.data(), n); printf("[세이브] %s (%zu/%zu)\n", k == n ? "불러옴" : "크기가 달라 쓰지 않음", k, n); }
    g_saved.assign(m, m + n); g_seen = g_saved;
}
static void check_save(bool now) {   // 바뀐 뒤 0.7초 동안 조용하면 쓴다
    if (g_saved.empty()) return; auto* m = (uint8_t*)retro_get_memory_data(RETRO_MEMORY_SAVE_RAM); const double t = ob_now(); static double last; if (!now && t - last < 0.35) return; last = t;
    if (memcmp(m, g_seen.data(), g_seen.size())) { memcpy(g_seen.data(), m, g_seen.size()); g_changed = t; }
    if (g_changed >= 0 && (now || t - g_changed > 0.7)) { g_changed = -1; if (g_seen != g_saved) { g_saved = g_seen; ob_write_later(save_path(), std::string((const char*)g_saved.data(), g_saved.size())); printf("[%.1f][세이브] 저장\n", t); } }
}
// ---- 목록에 없는 롬 (한글 패치 등): 게임 번호로 세이브 종류와 팩을 정한다 ----
struct Game { char id[4]; uint8_t save, pak, cpo; uint16_t si; uint8_t noext; }; static const Game games[] = {
#include "games.inc"
};
static void know_game() {
    enum { E4 = 0, E16, SRAM, FLASH, CPAK, NONE }; static const uint8_t kind[] = {NONE, E4, E16, SRAM, FLASH}; auto& S = ROM_SETTINGS; const auto* h = (const uint8_t*)&ROM_HEADER; const char id[4] = {(char)h[0x3B], (char)h[0x3C], (char)h[0x3D], 0}; const char r = (char)h[0x3E]; const int ver = h[0x3F]; const bool jp = r == 'J';
    bool unknown = strstr(S.goodname, "(unknown rom)"); const char* how = unknown ? "모르는 롬" : "목록";
    if (unknown) { auto put = [&](int s, int p, int c = 0, int si = 0, int x = 0) { S.savetype = kind[s]; S.mempak = p & 1; S.rumble = p >> 1 & 1; S.transferpak = p >> 2 & 1; if (c) S.countperop = c; if (si) S.sidmaduration = si; S.disableextramem = x; how = "게임 번호"; }; const std::string k = id;
        if (k == "NSM") put(1, jp && ver == 3 ? 2 : 0); else if (k == "NWR") put(1, jp && ver == 2 ? 3 : 1); else if (k == "NK4") put(jp && ver < 2 ? 3 : 2, 2, 0); else if (k == "ND3" || k == "ND4") jp ? put(2, 2) : put(0, 1); else if (k == "N3H") jp ? put(3, 2) : put(0, 3); else if (k == "NDK") put(jp ? 1 : 0, 0); else if (k == "NWT") jp ? put(1, 0) : put(0, 1);
        else for (auto& g : games) if (k == g.id) { put(g.save, g.pak, g.cpo, g.si, g.noext); break; } }
    const std::string c = conf("save", "auto"); if (c != "auto") { S.savetype = c == "eeprom4k" ? E4 : c == "eeprom16k" ? E16 : c == "sram" ? SRAM : c == "flash" ? FLASH : NONE; how = "직접 고름"; }
    static const char* n[] = {"EEPROM 4K", "EEPROM 16K", "SRAM", "플래시", "컨트롤러팩", "없음"}; printf("[롬] %.20s %s%c v%d / %s / 세이브 %s, 메모리팩 %d, 진동 %d (%s)\n", (const char*)ROM_HEADER.Name, id, r ? r : '-', ver, S.goodname, n[S.savetype < 6 ? S.savetype : 5], S.mempak, S.rumble, how);
}
static void keep_shaders() {   // 만든 셰이더를 저장해 두면 다음에 켤 때 끊김이 준다
    if (g_var["mupen64plus-ThreadedRenderer"] == "True") return; const double t = ob_now(); if (const unsigned n = nx_save_shaders()) { plat_commit(plat_data()); printf("[%.1f][셰이더] %u개 저장 (%.0fms)\n", t, n, (ob_now() - t) * 1000); }
}
// ---- 처음과 끝 ----
static bool load_rom(std::vector<uint8_t>& r) {
    FILE* f = fopen(plat_rom().c_str(), "rb"); if (!f) return false; fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET); if (n < 0x1000 || n > 128 << 20) { fclose(f); return false; }
    r.resize(n); const size_t k = fread(r.data(), 1, n, f); fclose(f); return k == (size_t)n;
}
int main() {
    plat_init(); read_config(); if (!plat_window() || !ob_video_init()) { plat_fatal("화면을 준비하지 못했습니다."); plat_exit(); }
    retro_set_environment(on_env); retro_set_video_refresh(on_video); retro_set_audio_sample(on_sample); retro_set_audio_sample_batch(on_audio); retro_set_input_poll(on_poll); retro_set_input_state(on_input);
    g_hack = conf("wide") == "1"; const std::string res = conf("res", "720"); g_h = res == "480" ? 480 : res == "1080" ? 1080 : 720; g_w = g_hack ? (g_h == 480 ? 960 : g_h * 16 / 9) : g_h * 4 / 3; if (g_hack && g_h == 480) g_h = 540;
    var("aspect", g_hack ? "16:9 adjusted" : "4:3"); var(g_hack ? "169screensize" : "43screensize", std::to_string(g_w) + "x" + std::to_string(g_h));
    var("EnableShadersStorage", "True"); var("FrameDuping", "False"); g_range = 80.f * atoi(conf("stick", "100").c_str()) / 100;
    for (auto& [k, v] : g_conf) if (!k.compare(0, 5, "core:")) var(k.c_str() + 5, v);
    if (!make_target()) { plat_fatal("화면 버퍼를 만들지 못했습니다."); plat_exit(); }
    retro_init(); std::vector<uint8_t> rom; if (!load_rom(rom)) { plat_fatal("게임 롬을 읽지 못했습니다."); plat_exit(); }
    retro_game_info gi{"game.z64", rom.data(), rom.size(), nullptr}; if (!retro_load_game(&gi)) { plat_fatal("이 롬은 실행할 수 없습니다.\nN64 롬이 맞는지 확인해 주세요."); plat_exit(); } rom = {};
    know_game();
    { const std::string p = conf("pak", "auto"); int k = p == "memory" ? 0 : p == "rumble" ? 1 : ROM_SETTINGS.rumble && !ROM_SETTINGS.mempak ? 1 : 0; if (FILE* f = fopen((plat_dir() + "/pak.txt").c_str(), "r")) { k = fgetc(f) == '1'; fclose(f); } for (int i = 0; i < 4; i++) set_pak(i, k); printf("[컨트롤러] %s\n", k ? "진동팩" : "메모리팩"); }
    load_save(); retro_system_av_info av{}; retro_get_system_av_info(&av); const double fps = av.timing.fps > 0 ? av.timing.fps : 60; printf("[화면] %dx%d, 초당 %.2f\n", g_w, g_h, fps);
    Pad p0[4]; plat_pump(); plat_pads(p0); for (int i = 0; i < 4; i++) retro_set_controller_port_device(i, i == 0 || p0[i].on ? RETRO_DEVICE_JOYPAD : RETRO_DEVICE_NONE);
    g_hw.context_reset(); double next = ob_now(), stat = next; uint32_t late = 0; double busy = 0, worst = 0; const int fast = atoi(conf("fast", "3").c_str());
    while (plat_pump()) {
        plat_pads(p0); static bool had[4] = {true, p0[1].on, p0[2].on, p0[3].on}; for (int i = 1; i < 4; i++) if (had[i] != p0[i].on) { had[i] = p0[i].on; retro_set_controller_port_device(i, had[i] ? RETRO_DEVICE_JOYPAD : RETRO_DEVICE_NONE); }
        const double a = ob_now(); const bool ff = plat_fast(); g_fresh = false; for (int i = 0, n = ff ? fast : 1; i < n; i++) { g_mute = ff && i; retro_run(); n_run++; } const double b = ob_now(); busy += b - a; if (b - a > worst) worst = b - a;
        if (g_fresh) present(); check_save(false); static double shader = ob_now() + 40; if (ob_now() > shader) { keep_shaders(); shader = ob_now() + 180; }
        // 박자: 소리가 60ms쯤 쌓여 있도록 맞춘다
        next += 1 / fps; double t = ob_now(); const double left = plat_audio_left(); if (left >= 0) next += (left - 0.060) * 0.02; if (next < t - 0.1) { late++; next = t; }
        if (next > t) std::this_thread::sleep_for(std::chrono::duration<double>(next - t));
        if (t - stat > 10) { printf("[%.1f][상태] 그림 %.1f장/초, 진행 %.1f/초, 계산 평균 %.1fms 최대 %.0fms, 밀림 %u%s\n", t, n_new / (t - stat), n_run / (t - stat), busy / n_run * 1000, worst * 1000, late, plat_stat().c_str()); n_new = n_run = late = 0; busy = worst = 0; stat = t; }
    }
    check_save(true); keep_shaders(); plat_exit();
}
