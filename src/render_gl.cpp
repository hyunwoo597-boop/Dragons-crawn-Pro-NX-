// ultramodern 렌더러 <-> GLideN64 연결. DK64Recomp-NX의 render_gliden64.cpp를 바탕으로 함 (GPL-3.0)
#include <cstdio>
#include <cstring>
#include <memory>
#include "m64p_common.h"
#include "m64p_plugin.h"
#include "librecomp/addresses.hpp"
#include "ultramodern/renderer_context.hpp"
#include "video.hpp"
extern "C" { m64p_error PluginStartup(m64p_dynlib_handle, void*, void (*)(void*, int, const char*)); int InitiateGFX(GFX_INFO); int RomOpen(void); void RomClosed(void); void ProcessDList(void); void UpdateScreen(void); }
void ob_on_dl(const OSTask*); void ob_on_vi();
namespace {
uint8_t dmem[0x1000], imem[0x1000], rom_header[0x40];
unsigned mi_intr_reg, sp_status_reg, dpc_start_reg, dpc_end_reg, dpc_current_reg, dpc_status_reg, dpc_clock_reg, dpc_bufbusy_reg, dpc_pipebusy_reg, dpc_tmem_reg;
const unsigned rdram_size = 0x800000;  // 게임이 쓰는 실제 메모리
void check_interrupts() {}
void log_cb(void*, int l, const char* m) { if (l <= 2) fprintf(stderr, "[GLideN64] %s\n", m); }
uint32_t phys(uint32_t a) { return a & 0x1FFFFFFF; }
struct Ctx final : ultramodern::renderer::RendererContext {
    bool opened = false;
    explicit Ctx(uint8_t* rdram) {
        chosen_api = ultramodern::renderer::GraphicsApi::Auto; ob_seed_config();
        static const char nm[] = "OgreBattle64        "; for (int i = 0; i < 20; i++) rom_header[(0x20 + i) ^ 3] = nm[i];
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
    }
    bool valid() override { return opened; }
    bool update_config(const ultramodern::renderer::GraphicsConfig&, const ultramodern::renderer::GraphicsConfig&) override { return true; }
    void enable_instant_present() override {}
    void send_dl(const OSTask* task) override {
        ob_on_dl(task); const OSTask_s& t = task->t;
        const uint32_t w[16] = {t.type, t.flags, phys(t.ucode_boot), t.ucode_boot_size, phys(t.ucode), t.ucode_size, phys(t.ucode_data), t.ucode_data_size, phys(t.dram_stack), t.dram_stack_size, phys(t.output_buff), t.output_buff_size, phys(t.data_ptr), t.data_size, phys(t.yield_data_ptr), t.yield_data_size};
        memcpy(&dmem[0xFC0], w, sizeof w); sp_status_reg = 0x0203; ProcessDList();
    }
    void send_dummy_workload(uint32_t) override {}
    void update_screen() override { ob_on_vi(); UpdateScreen(); }
    void shutdown() override { if (opened) { RomClosed(); opened = false; } }
    uint32_t get_display_framerate() const override { return 60; }
    float get_resolution_scale() const override { return 1.f; }
};
}
std::unique_ptr<ultramodern::renderer::RendererContext> ob_create_gl(uint8_t* r) { return std::make_unique<Ctx>(r); }
