#pragma once
#include <cstdlib>
bool ob_video_init(); void ob_video_quit(); void ob_video_swap(); void* ob_gl_proc(const char*);
void ob_seed_config();
inline int ob_env(const char* n, int d) { const char* v = getenv(n); return v ? atoi(v) : d; }
#ifdef __SWITCH__
inline int ob_width() { return 1280; }
#else
inline int ob_width() { return ob_env("OB_W", 960); }
#endif
inline int ob_height() { return ob_env("OB_H", 720); }
void ob_boost(bool on);  // 준비하는 동안만 CPU를 빠르게
void ob_turbo_mark(bool wide); bool ob_is_wide();
void ob_crt_draw(bool wide); void ob_crt_next();   // 브라운관 효과: 끔 -> 켬 -> 켬(주사선 흐름)
void ob_toggle_wide();    // 원래 비율(4:3) <-> 꽉 찬 화면. 고른 값은 저장된다
