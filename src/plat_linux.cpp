// 리눅스 시험용: 창 없이 돌리고 시간에 맞춰 버튼을 누르고 화면을 저장한다
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include "plat.hpp"
#include "video.hpp"
static std::atomic<uint32_t> g_btn; static std::atomic<float> g_x, g_y; static std::atomic<bool> g_fast, g_quit; static FILE* g_pcm; static double g_end; static unsigned g_n; extern std::string ob_shot_name; extern std::atomic<bool> ob_shot_want;
double ob_gtime() { return ob_now(); }
static void ctl(std::string path) {   // 줄마다: p 버튼(16진) 밀리초 | a x y 밀리초 | w 밀리초 | c 이름 | f | r | k | z 0/1 | q
    FILE* f = fopen(path.c_str(), "r"); if (!f) return; char l[256], nm[128]; auto zz = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
    while (fgets(l, sizeof l, f)) { unsigned b; int ms; float x, y; if (sscanf(l, "p %x %d", &b, &ms) == 2) { g_btn = b; zz(ms); g_btn = 0; zz(120); } else if (sscanf(l, "a %f %f %d", &x, &y, &ms) == 3) { g_x = x; g_y = y; zz(ms); g_x = g_y = 0; } else if (sscanf(l, "w %d", &ms) == 1) zz(ms);
        else if (sscanf(l, "c %127s", nm) == 1) { ob_shot_name = nm; ob_shot_want = true; for (int i = 0; i < 600 && ob_shot_want; i++) zz(5); } else if (l[0] == 'f') ob_toggle_wide(); else if (l[0] == 'r') ob_crt_next(); else if (l[0] == 'k') host_pak_next(); else if (l[0] == 'z') g_fast = l[2] == '1'; else if (l[0] == 'q') g_quit = true; }
}
void plat_init() { setvbuf(stdout, nullptr, _IOLBF, 0); if (const char* c = getenv("OB_CTL")) std::thread(ctl, std::string(c)).detach(); if (const char* p = getenv("OB_PCM")) g_pcm = fopen(p, "wb"); }
std::string plat_dir() { return "save"; } std::string plat_data() { return "cache"; } std::string plat_rom() { const char* r = getenv("ROM"); return r ? r : "rom.z64"; }
void plat_commit(const std::string&) {} void plat_fatal(const std::string& m) { printf("[오류] %s\n", m.c_str()); } bool plat_window() { return true; } bool plat_pump() { return !g_quit; }
void plat_pads(Pad (&p)[4]) { p[0] = {(uint16_t)g_btn.load(), g_x, g_y, true}; for (int i = 1; i < 4; i++) p[i] = {}; } bool plat_fast() { return g_fast; } void plat_rumble(int p, bool on) { printf("[진동] %d %d\n", p, on); }
void plat_audio(const int16_t* s, size_t n, unsigned rate) { if (g_pcm) fwrite(s, 4, n, g_pcm); const double t = ob_now(); if (g_end < t) g_end = t; g_end += double(n) / rate; g_n += n; }
double plat_audio_left() { const double d = g_end - ob_now(); return d > 0 ? d : 0; }
std::string plat_stat() { char b[64]; snprintf(b, sizeof b, ", 소리 %u", g_n); g_n = 0; return b; }
void plat_exit() { fflush(nullptr); _Exit(0); }
