#pragma once
#include <cstdlib>
bool ob_video_init(); void ob_video_quit(); void ob_video_swap(); void* ob_gl_proc(const char*);
inline int ob_env(const char* n, int d) { const char* v = getenv(n); return v ? atoi(v) : d; }
#ifdef __SWITCH__
inline int ob_width() { return 1280; }
inline int ob_height() { return 720; }
#else
inline int ob_width() { return ob_env("OB_W", 1280); }
inline int ob_height() { return ob_env("OB_H", 720); }
#endif
bool ob_is_wide(); void ob_toggle_wide();         // 원래 비율(4:3) <-> 꽉 찬 화면. 고른 값은 저장된다
void ob_crt_draw(bool wide); void ob_crt_next();  // 브라운관 효과: 끔 -> 켬 -> 켬(주사선 흐름)
