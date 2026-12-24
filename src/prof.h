// 느린 구간을 찾기 위한 횟수/시간 기록 (그래픽 스레드에서만 쓴다)
#pragma once
#include <chrono>
struct ObProf { unsigned draws, rects, tex, shaders, fbnew, copy_sync, copy_async, from; double ms_copy, ms_from, ms_shader, ms_tex; };
extern bool ob_yuv_seen; extern ObProf ob_prof; extern unsigned ob_fb_addr, ob_fb_size;
struct ObTimer { double& d; std::chrono::steady_clock::time_point t = std::chrono::steady_clock::now(); explicit ObTimer(double& x) : d(x) {} ~ObTimer() { d += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); } };
