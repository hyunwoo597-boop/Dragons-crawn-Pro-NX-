#include <mutex>
// 리눅스 시험용
#include <cstdio>
#include <thread>
#include <atomic>
#include <cstring>
#include <vector>
#include "plat.hpp"
#include "game.hpp"
#include "video.hpp"
static std::vector<std::pair<double, int>> ev; static double limit;
void ob_prof_start(); void ob_prof_stop();
void plat_init() { ob_prof_start(); setvbuf(stdout, nullptr, _IOLBF, 0); limit = getenv("OB_SECS") ? atof(getenv("OB_SECS")) : 30; if (const char* p = getenv("OB_KEYS")) while (*p) { char* q; double t = strtod(p, &q); int b = strtol(q + 1, &q, 16); ev.push_back({t, b}); p = *q ? q + 1 : q; } }
std::string plat_dir() { return getenv("OB_SAVEDIR") ? getenv("OB_SAVEDIR") : "data"; }
std::string plat_asset_dir() { return "data"; }
bool plat_installed() { return false; }
void plat_commit(const std::string&) {}
double ob_gtime() { return ob_now() * ultramodern::get_speed_multiplier(); }  // 게임 안의 시간 (OGRE_SPEED 배속)
void plat_fatal(const std::string& m) { fprintf(stderr, "[오류] %s\n", m.c_str()); }
ultramodern::renderer::WindowHandle plat_window() { return {}; }
// OB_CTL=파일: 줄마다 "p 16진버튼 밀리초" | "s 배속" | "c 이름"(화면 저장) | "w 밀리초". 파일을 새로 쓰면 이어서 실행
static std::atomic<uint32_t> ctl_btn; static std::atomic<float> ctl_x, ctl_y; extern std::string ob_shot_name; extern std::atomic<bool> ob_shot_want;
static void ctl_thread(std::string path) {
    long pos = 0; char l[256]; for (;;) { FILE* f = fopen(path.c_str(), "r"); if (f) { fseek(f, pos, SEEK_SET); while (fgets(l, sizeof l, f)) { if (!strchr(l, '\n')) break; pos = ftell(f); unsigned b = 0; int ms = 0; char nm[128];
        auto zz = [](double m) { std::this_thread::sleep_for(std::chrono::microseconds(int64_t(m * 1000 / ultramodern::get_speed_multiplier()))); };
        if (sscanf(l, "p %x %d", &b, &ms) == 2) { ctl_btn = b; zz(ms); ctl_btn = 0; zz(120); } else if (float sx, sy; sscanf(l, "j %f %f %d", &sx, &sy, &ms) == 3) { ctl_x = sx; ctl_y = sy; zz(ms); ctl_x = ctl_y = 0; zz(60); } else if (sscanf(l, "w %d", &ms) == 1) zz(ms); else if (sscanf(l, "s %d", &ms) == 1) ultramodern::set_speed_multiplier(ms);
        else if (sscanf(l, "c %127s", nm) == 1) { ob_shot_name = nm; ob_shot_want = true; while (ob_shot_want) std::this_thread::sleep_for(std::chrono::milliseconds(5)); } else if (sscanf(l, "d %127s", nm) == 1) { extern std::string ob_cap_name; extern std::atomic<bool> ob_cap_want; ob_cap_name = nm; ob_cap_want = true; for (int k = 0; k < 400 && ob_cap_want; k++) std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        else if (sscanf(l, "m %127s", nm) == 1) { FILE* o = fopen(nm, "wb"); fwrite(ob_rdram, 1, 8 << 20, o); fclose(o); }
        else if (unsigned a = 0, n = 0, v = 0; sscanf(l, "k %x %u %x", &a, &n, &v) == 3) { a &= 0x7fffff; if (n == 4) *(uint32_t*)(ob_rdram + a) = v; else if (n == 2) *(uint16_t*)(ob_rdram + (a ^ 2)) = v; else ob_rdram[a ^ 3] = v; }
        else if (l[0] == 'f') ob_toggle_wide(); else if (l[0] == 'r') ob_crt_next(); else if (l[0] == 'z') game_key(l[2] - '0', l[4] == '1'); else if (l[0] == 'q') plat_exit();
    } fclose(f); } std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
}
void plat_pump() { static bool once = [] { if (const char* c = getenv("OB_CTL")) std::thread(ctl_thread, std::string(c)).detach(); return true; }(); (void)once; std::this_thread::sleep_for(std::chrono::milliseconds(5)); if (ob_gtime() > limit) { printf("[end] DL=%u VI=%u audio=%u\n", ob_n_dl, ob_n_vi, ob_n_audio); plat_exit(); } }
// 소리 장치 흉내: 넣은 만큼 쌓이고 재생 속도대로 줄어든다 (스위치의 plat_audio_left와 같은 셈)
static std::mutex am; static double aq = 0, at0 = 0; static uint32_t arate = 32000; static uint64_t agap = 0;
static void adrain() { const double t = ob_gtime(); aq -= (t - at0) * arate; at0 = t; if (aq < 0) { aq = 0; agap++; } }
void plat_audio(int16_t* s, size_t n) { { std::lock_guard l(am); adrain(); aq += n / 2; } static FILE* f = getenv("OB_PCM") ? fopen(getenv("OB_PCM"), "wb") : nullptr; if (f) for (size_t i = 0; i + 1 < n; i += 2) { fwrite(&s[i + 1], 2, 1, f); fwrite(&s[i], 2, 1, f); } }
size_t plat_audio_left() { std::lock_guard l(am); adrain(); const double one = arate / 60.; return aq > one ? size_t(aq - one) : 0; }
void plat_audio_rate(uint32_t hz) { std::lock_guard l(am); arate = hz; printf("[소리] %u Hz\n", hz); }
bool plat_pad(uint16_t* b, float* x, float* y) { double t = ob_gtime(); *b |= ctl_btn.load(); *x = ctl_x; *y = ctl_y; for (auto& v : ev) if (t >= v.first && t < v.first + 0.2) *b |= v.second; return true; }
void plat_rumble(bool on) { static int n = 0; if (on && n++ < 20) printf("[%.2f][진동] %d번째\n", ob_now(), n); }
void plat_exit() { ob_prof_stop(); fflush(nullptr); _Exit(0); }
extern "C" bool dk64nx_wait_vsync() { return false; }

std::string plat_cpu() { std::lock_guard l(am); char t[48]; snprintf(t, sizeof t, ", 소리 끊김 %llu", (unsigned long long)agap); agap = 0; return t; }
