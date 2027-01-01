// ultramodern 렌더러 <-> GLideN64 연결. DK64Recomp-NX의 render_gliden64.cpp를 바탕으로 함 (GPL-3.0)
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>
#include "m64p_common.h"
#include "m64p_plugin.h"
#include "librecomp/addresses.hpp"
#include "ultramodern/renderer_context.hpp"
#include "video.hpp"
#include "prof.h"
#include "replay_linux.hpp"
void ob_prof_stop();
#ifndef __SWITCH__
std::string ob_cap_name; std::atomic<bool> ob_cap_want;
#endif
#ifdef __SWITCH__
extern "C" unsigned ob_bo_created, ob_bo_reused, ob_bo_live, ob_bo_failed;
#endif
ObProf ob_prof; bool ob_yuv_seen; double ob_now();
extern "C" { m64p_error PluginStartup(m64p_dynlib_handle, void*, void (*)(void*, int, const char*)); int InitiateGFX(GFX_INFO); int RomOpen(void); void RomClosed(void); void ProcessDList(void); void UpdateScreen(void); }
unsigned ob_fb_addr, ob_fb_size;
#ifndef __SWITCH__
void ob_fbwatch_begin(); void ob_fbwatch_end(uint32_t, uint32_t);
#else
static void ob_fbwatch_begin() {} static void ob_fbwatch_end(uint32_t, uint32_t) {}
#endif
void ob_on_dl(const OSTask*); void ob_on_vi();
#include "writer.h"
#include "game.hpp"
void ob_set_aspect(int); std::string plat_dir();   // 고른 값은 세이브와 같은 곳에 둔다
static std::atomic<int> g_wide{-1};   // -1 아직 안 읽음, 0 원래 비율, 1 꽉 찬 화면
static int wide() { int w = g_wide; if (w < 0) { w = game_option("wide") == "1"; if (FILE* f = fopen((plat_dir() + "/screen.txt").c_str(), "r")) { w = fgetc(f) == '1'; fclose(f); } g_wide = w; } return w; }
bool ob_is_wide() { return wide(); }
void ob_toggle_wide() { const int w = !wide(); g_wide = w; ob_write_later(plat_dir() + "/screen.txt", w ? "1\n" : "0\n"); printf("[화면] %s\n", w ? "꽉 찬 화면" : "원래 비율 4:3"); }
namespace {
uint8_t dmem[0x1000], imem[0x1000], rom_header[0x40];
unsigned mi_intr_reg, sp_status_reg, dpc_start_reg, dpc_end_reg, dpc_current_reg, dpc_status_reg, dpc_clock_reg, dpc_bufbusy_reg, dpc_pipebusy_reg, dpc_tmem_reg;
const unsigned rdram_size = 0x800000;  // 게임이 쓰는 실제 메모리
void check_interrupts() {}
void log_cb(void*, int l, const char* m) { if (l <= 2) fprintf(stderr, "[GLideN64] %s\n", m); }
uint32_t phys(uint32_t a) { return a & 0x1FFFFFFF; }
struct Ctx final : ultramodern::renderer::RendererContext {
    bool opened = false; double sum = 0, worst = 0; unsigned n = 0, slow = 0; ObProf at0{}; double next = 10, vi_sum = 0, vi_worst = 0; unsigned vi_n = 0;
    // 한 화면이 60ms를 넘으면 내용을 기록 (10초에 3번까지), 10초마다 평균
    void report(const ObProf& a, double ms) {
        const ObProf& b = ob_prof; n++; sum += ms; if (ms > worst) worst = ms;
        if (ms > 60 && slow++ < 3) printf("[%.2f][느림] %.0fms 삼각형 %u 사각형 %u 텍스처 %u(%.0fms) 셰이더 %u(%.0fms) 새버퍼 %u 되읽기 %u+%u(%.0fms) 올리기 %u(%.0fms)\n", ob_now(), ms, b.draws - a.draws, b.rects - a.rects, b.tex - a.tex, b.ms_tex - a.ms_tex, b.shaders - a.shaders, b.ms_shader - a.ms_shader, b.fbnew - a.fbnew, b.copy_sync - a.copy_sync, b.copy_async - a.copy_async, b.ms_copy - a.ms_copy, b.from - a.from, b.ms_from - a.ms_from);
        if (ob_now() < next) return;
        printf("[%.2f][그리기] 평균 %.1fms 최대 %.0fms | 화면당 삼각형 %.0f 사각형 %.0f 텍스처 %.1f 새버퍼 %.1f 되읽기 %.1f+%.1f(%.1fms) 올리기 %.1f(%.1fms) 셰이더 %u | 화면 표시 평균 %.1fms 최대 %.0fms\n", ob_now(), sum / n, worst, double(b.draws - at0.draws) / n, double(b.rects - at0.rects) / n, double(b.tex - at0.tex) / n, double(b.fbnew - at0.fbnew) / n, double(b.copy_sync - at0.copy_sync) / n, double(b.copy_async - at0.copy_async) / n, (b.ms_copy - at0.ms_copy) / n, double(b.from - at0.from) / n, (b.ms_from - at0.ms_from) / n, b.shaders - at0.shaders, vi_n ? vi_sum / vi_n : 0, vi_worst); vi_sum = vi_worst = 0; vi_n = 0;
#ifdef __SWITCH__
        static unsigned c0, r0; printf("[GPU메모리] 새로 %u 재활용 %u 사용중 %u 실패 %u\n", ob_bo_created - c0, ob_bo_reused - r0, ob_bo_live, ob_bo_failed); c0 = ob_bo_created; r0 = ob_bo_reused;
#endif
        next = ob_now() + 10; n = slow = 0; sum = worst = 0; at0 = b;
    }
    uint8_t* rd;
    explicit Ctx(uint8_t* rdram) : rd(rdram) {
#ifndef __SWITCH__
        if (getenv("OB_REPLAY")) rd = rdram = (uint8_t*)calloc(1, 0x4000000);   // 게임이 건드리지 않는 따로 둔 메모리
#endif
        chosen_api = ultramodern::renderer::GraphicsApi::Auto; ob_seed_config();
        for (int i = 0; i < 20; i++) rom_header[(0x20 + i) ^ 3] = (size_t)i < strlen(game.rom_title) ? game.rom_title[i] : ' '; for (int i = 0; i < 4; i++) rom_header[(0x3B + i) ^ 3] = game.rom_code[i];
        setup_result = ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
        if (PluginStartup(nullptr, nullptr, log_cb) != M64ERR_SUCCESS) return;
            auto* vi = ultramodern::renderer::get_vi_regs();
            GFX_INFO info{};
            info.HEADER = rom_header;
            info.RDRAM = rdram;
            info.DMEM = dmem;
            info.IMEM = imem;
            info.MI_INTR_REG = &mi_intr_reg;
            info.DPC_START_REG = &dpc_start_reg;
            info.DPC_END_REG = &dpc_end_reg;
            info.DPC_CURRENT_REG = &dpc_current_reg;
            info.DPC_STATUS_REG = &dpc_status_reg;
            info.DPC_CLOCK_REG = &dpc_clock_reg;
            info.DPC_BUFBUSY_REG = &dpc_bufbusy_reg;
            info.DPC_PIPEBUSY_REG = &dpc_pipebusy_reg;
            info.DPC_TMEM_REG = &dpc_tmem_reg;
            info.VI_STATUS_REG = &vi->VI_STATUS_REG;
            info.VI_ORIGIN_REG = &vi->VI_ORIGIN_REG;
            info.VI_WIDTH_REG = &vi->VI_WIDTH_REG;
            info.VI_INTR_REG = &vi->VI_INTR_REG;
            info.VI_V_CURRENT_LINE_REG = &vi->VI_V_CURRENT_LINE_REG;
            info.VI_TIMING_REG = &vi->VI_TIMING_REG;
            info.VI_V_SYNC_REG = &vi->VI_V_SYNC_REG;
            info.VI_H_SYNC_REG = &vi->VI_H_SYNC_REG;
            info.VI_LEAP_REG = &vi->VI_LEAP_REG;
            info.VI_H_START_REG = &vi->VI_H_START_REG;
            info.VI_V_START_REG = &vi->VI_V_START_REG;
            info.VI_V_BURST_REG = &vi->VI_V_BURST_REG;
            info.VI_X_SCALE_REG = &vi->VI_X_SCALE_REG;
            info.VI_Y_SCALE_REG = &vi->VI_Y_SCALE_REG;
            info.CheckInterrupts = check_interrupts;
            info.version = 2;
            info.SP_STATUS_REG = &sp_status_reg;
            info.RDRAM_SIZE = &rdram_size;


            if (!InitiateGFX(info) || !RomOpen()) return;
        setup_result = ultramodern::renderer::SetupResult::Success; opened = true;
#ifndef __SWITCH__
        if (getenv("OB_REPLAY")) { auto* v = ultramodern::renderer::get_vi_regs(); v->VI_STATUS_REG = 0x311E; v->VI_ORIGIN_REG = 0x280; v->VI_WIDTH_REG = 320; v->VI_V_SYNC_REG = 0x20D; v->VI_H_SYNC_REG = 0xC15; v->VI_H_START_REG = 0x6C02EC; v->VI_V_START_REG = 0x2501FF; v->VI_X_SCALE_REG = 0x200; v->VI_Y_SCALE_REG = 0x400; UpdateScreen(); }
        ob_replay(rdram, dmem, [] { sp_status_reg = 0x0203; ProcessDList(); });
#endif
    }
    bool valid() override { return opened; }
    bool update_config(const ultramodern::renderer::GraphicsConfig&, const ultramodern::renderer::GraphicsConfig&) override { return true; }
    void enable_instant_present() override {}
    void send_dl(const OSTask* task) override {
        ob_on_dl(task); const OSTask_s& t = task->t;
        const uint32_t w[16] = {t.type, t.flags, phys(t.ucode_boot), t.ucode_boot_size, phys(t.ucode), t.ucode_size, phys(t.ucode_data), t.ucode_data_size, phys(t.dram_stack), t.dram_stack_size, phys(t.output_buff), t.output_buff_size, phys(t.data_ptr), t.data_size, phys(t.yield_data_ptr), t.yield_data_size};
        memcpy(&dmem[0xFC0], w, sizeof w); sp_status_reg = 0x0203;
#ifndef __SWITCH__
        ob_capture(rd, w);
#endif
        const ObProf a = ob_prof; double ms = 0; ob_fbwatch_begin(); { ObTimer tm(ms); ProcessDList(); } ob_fbwatch_end(ob_fb_addr, ob_fb_size);
#ifndef __SWITCH__
        if (int d = ob_env("OB_DLMS", 0)) if (int(ob_now() / 40) % 2) { const double want = d - ms; if (want > 0) std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(want)); }  // 느린 그래픽칩 흉내 (40초마다 번갈아)
#endif
        report(a, ms);
    }
    void send_dummy_workload(uint32_t) override {}
    int shown = 0;
    void update_screen() override { ob_on_vi(); if (const int w = wide(); w != shown) { shown = w; ob_set_aspect(w ? 0 : 1); } double ms = 0; ob_fbwatch_begin(); { ObTimer tm(ms); UpdateScreen(); } ob_fbwatch_end(0, 0); vi_n++; vi_sum += ms; if (ms > vi_worst) vi_worst = ms; }
    void shutdown() override { if (opened) { RomClosed(); opened = false; } }
    uint32_t get_display_framerate() const override { return 60; }
    float get_resolution_scale() const override { return 1.f; }
};
}
std::unique_ptr<ultramodern::renderer::RendererContext> ob_create_gl(uint8_t* r) { return std::make_unique<Ctx>(r); }
