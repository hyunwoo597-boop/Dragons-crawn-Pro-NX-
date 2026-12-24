// 리눅스 시험용
#include <cstdio>
#include <thread>
#include <vector>
#include "plat.hpp"
#include "video.hpp"
static std::vector<std::pair<double, int>> ev; static double limit;
void plat_init() { setvbuf(stdout, nullptr, _IOLBF, 0); limit = getenv("OB_SECS") ? atof(getenv("OB_SECS")) : 30; if (const char* p = getenv("OB_KEYS")) while (*p) { char* q; double t = strtod(p, &q); int b = strtol(q + 1, &q, 16); ev.push_back({t, b}); p = *q ? q + 1 : q; } }
std::string plat_dir() { return "data"; }
void plat_fatal(const std::string& m) { fprintf(stderr, "[오류] %s\n", m.c_str()); }
ultramodern::renderer::WindowHandle plat_window() { return {}; }
void plat_pump() { std::this_thread::sleep_for(std::chrono::milliseconds(5)); if (ob_now() > limit) { printf("[end] DL=%u VI=%u audio=%u\n", ob_n_dl, ob_n_vi, ob_n_audio); plat_exit(); } }
void plat_audio(int16_t* s, size_t n) { static FILE* f = getenv("OB_PCM") ? fopen(getenv("OB_PCM"), "wb") : nullptr; if (f) for (size_t i = 0; i + 1 < n; i += 2) { fwrite(&s[i + 1], 2, 1, f); fwrite(&s[i], 2, 1, f); } }
size_t plat_audio_left() { return 0; }
void plat_audio_rate(uint32_t) {}
bool plat_pad(uint16_t* b, float* x, float* y) { double t = ob_now(); for (auto& v : ev) if (t >= v.first && t < v.first + 0.2) *b |= v.second; return true; }
void plat_rumble(bool) {}
void plat_exit() { fflush(nullptr); _Exit(0); }
extern "C" bool dk64nx_wait_vsync() { return false; }

std::string plat_cpu() { return ""; }
