// PC 시험용: 화면 한 장을 그리는 명령과 메모리를 저장해 두고(OB_CTL의 "d 이름", OB_CAPS=시각들) 나중에 똑같이 다시 그린다(OB_REPLAY=폴더)
#pragma once
#ifndef __SWITCH__
#include <atomic>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <sys/resource.h>
#include "GL/glcorearb.h"
extern std::string ob_cap_name; extern std::atomic<bool> ob_cap_want; double ob_gtime(); void* ob_gl_proc(const char*); int ob_current_fbo(int* w, int* h); void ob_replay_reset();
inline void ob_capture(const uint8_t* rdram, const uint32_t* w) {
    static std::vector<double> at; static size_t next; static bool init;
    if (!init) { init = true; if (const char* e = getenv("OB_CAPS")) while (*e) { char* q; at.push_back(strtod(e, &q)); e = *q ? q + 1 : q; } }
    std::string n; if (ob_cap_want) n = ob_cap_name; else if (next < at.size() && ob_gtime() >= at[next]) { char b[32]; snprintf(b, 32, "t%05d", (int)(at[next++] * 10)); n = b; } else return;
    std::filesystem::create_directories("caps"); FILE* f = fopen(("caps/" + n + ".dl").c_str(), "wb"); fwrite(w, 4, 16, f); fwrite(rdram, 1, 0x800000, f); fclose(f); ob_cap_want = false;
}
inline double cpu_ms() { rusage r; getrusage(RUSAGE_SELF, &r); return (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1e3 + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e3; }
inline double thr_ms() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
template <class F> void ob_replay(uint8_t* rdram, uint8_t* dmem, F draw) {
    const char* dir = getenv("OB_REPLAY"); if (!dir) return; const int reps = getenv("OB_REPS") ? atoi(getenv("OB_REPS")) : 6; const char* out = getenv("OB_REPLAY_OUT");
    std::vector<std::filesystem::path> fs; for (auto& e : std::filesystem::directory_iterator(dir)) if (e.path().extension() == ".dl") fs.push_back(e.path()); std::sort(fs.begin(), fs.end());
    auto genq = (PFNGLGENQUERIESPROC)ob_gl_proc("glGenQueries"); auto bq = (PFNGLBEGINQUERYPROC)ob_gl_proc("glBeginQuery"); auto eq = (PFNGLENDQUERYPROC)ob_gl_proc("glEndQuery"); auto gq = (PFNGLGETQUERYOBJECTUI64VPROC)ob_gl_proc("glGetQueryObjectui64v"); auto fin = (PFNGLFINISHPROC)ob_gl_proc("glFinish");
    auto rp = (PFNGLREADPIXELSPROC)ob_gl_proc("glReadPixels"); auto bf = (PFNGLBINDFRAMEBUFFERPROC)ob_gl_proc("glBindFramebuffer"); auto ps = (PFNGLPIXELSTOREIPROC)ob_gl_proc("glPixelStorei"); GLuint q[2]; genq(2, q);
    std::vector<uint8_t> mem(0x800000); double tg = 0, tt = 0; for (auto& p : fs) {
        FILE* f = fopen(p.c_str(), "rb"); uint32_t w[16]; if (fread(w, 4, 16, f) != 16 || fread(mem.data(), 1, mem.size(), f) != mem.size()) { fclose(f); continue; } fclose(f);
        double c0 = 0, h0 = 0; uint64_t fr = 0, pass = 0; for (int i = 0; i <= reps; i++) {
            memcpy(rdram, mem.data(), mem.size()); memcpy(&dmem[0xFC0], w, 64); fin(); if (i == 1) { c0 = cpu_ms(); h0 = thr_ms(); }
            
            if (i == 0) { bq(0x82F4 /*FRAGMENT_SHADER_INVOCATIONS*/, q[0]); bq(GL_SAMPLES_PASSED, q[1]); } draw(); if (i == 0) { eq(0x82F4); eq(GL_SAMPLES_PASSED); gq(q[0], GL_QUERY_RESULT, &fr); gq(q[1], GL_QUERY_RESULT, &pass); } }
        fin(); double c = (cpu_ms() - c0) / reps, h = (thr_ms() - h0) / reps; int W = 0, H = 0, fbo = ob_current_fbo(&W, &H); tg += c - h; tt += h;
        printf("[다시그리기] %-14s 점 계산 %.1f겹 통과 %.1f겹 | 그리기 스레드 %.2fms, 픽셀 계산 %.2fms (%dx%d)\n", p.stem().c_str(), W ? double(fr) / (W * H) : 0, W ? double(pass) / (W * H) : 0, h, c - h, W, H);
        if (out && W) { std::vector<uint8_t> b(W * H * 3); bf(GL_READ_FRAMEBUFFER, fbo); ps(GL_PACK_ALIGNMENT, 1); rp(0, 0, W, H, GL_RGB, GL_UNSIGNED_BYTE, b.data()); std::filesystem::create_directories(out); FILE* o = fopen((std::string(out) + "/" + p.stem().string() + ".ppm").c_str(), "wb"); fprintf(o, "P6 %d %d 255\n", W, H); for (int y = 0; y < H; y++) fwrite(&b[y * W * 3], 1, W * 3, o); fclose(o); ob_replay_reset(); }
    }
    printf("[다시그리기] 합계 그리기 스레드 %.1fms, 픽셀 계산 %.1fms\n", tt, tg); fflush(stdout); void ob_prof_stop(); ob_prof_stop(); _Exit(0);
}
#endif
