// 셰이더를 준비하는 동안 보여 주는 막대
#include <chrono>
#include "video.hpp"
#include "GL/glcorearb.h"
void ob_progress(unsigned done, unsigned total) {
    static std::chrono::steady_clock::time_point t0, last; static bool shown; auto now = std::chrono::steady_clock::now();
    if (done == 0) { t0 = last = now; shown = false; ob_boost(true); }
    const bool end = done >= total; if (end) ob_boost(false);
    if (!shown && now - t0 < std::chrono::milliseconds(700)) return;  // 금방 끝나면 아예 안 보여 준다
    if (!end && shown && now - last < std::chrono::milliseconds(120)) return;
    shown = true; last = now;
    static auto bind = (PFNGLBINDFRAMEBUFFERPROC)ob_gl_proc("glBindFramebuffer"); static auto en = (PFNGLENABLEPROC)ob_gl_proc("glEnable"), dis = (PFNGLDISABLEPROC)ob_gl_proc("glDisable");
    static auto sc = (PFNGLSCISSORPROC)ob_gl_proc("glScissor"); static auto cc = (PFNGLCLEARCOLORPROC)ob_gl_proc("glClearColor"); static auto cl = (PFNGLCLEARPROC)ob_gl_proc("glClear");
    const int w = ob_width(), h = ob_height(), bw = w * 2 / 5, bh = h / 60, x = (w - bw) / 2, y = h / 2 - bh / 2;
    auto box = [&](int a, int b, int c, int d, float r, float g, float l) { if (c <= 0) return; sc(a, b, c, d); cc(r, g, l, 1); cl(GL_COLOR_BUFFER_BIT); };
    bind(GL_FRAMEBUFFER, 0); dis(GL_SCISSOR_TEST); cc(0, 0, 0, 1); cl(GL_COLOR_BUFFER_BIT);
    if (!end) { en(GL_SCISSOR_TEST); box(x - 3, y - 3, bw + 6, bh + 6, .45f, .38f, .22f); box(x, y, bw, bh, .08f, .07f, .05f); box(x, y, int(bw * (double)done / total), bh, .85f, .72f, .38f); dis(GL_SCISSOR_TEST); }
    sc(0, 0, w, h); cc(0, 0, 0, 0); ob_video_swap();
}
