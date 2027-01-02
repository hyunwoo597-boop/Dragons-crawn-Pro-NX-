// N64 게임 네이티브 엔진. 게임 코드는 들어 있지 않고, 켤 때 사용자의 롬에 있는 코드를 기계어로 바꾼다. 게임마다 다른 것은 games/ 아래에 있다.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cfenv>
#include <cmath>
#include <atomic>
#include <thread>
#include <filesystem>
#include <memory>
#include <map>
#include <mutex>
#include <vector>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/overlays.hpp"
#include "librecomp/rsp.hpp"
#include "ultramodern/ultramodern.hpp"
#include "ultramodern/renderer_context.hpp"
#include "module_loader.hpp"
#include "live.hpp"
#include "plat.hpp"
#include "game.hpp"
uint32_t ob_n_dl, ob_n_vi, ob_n_audio; uint8_t* ob_rdram;
static const ObModule* g_mod;
static std::vector<std::vector<recomp::overlays::BankFunctionEntry>> g_bank_funcs;
std::unique_ptr<ultramodern::renderer::RendererContext> ob_create_gl(uint8_t*);
void ob_on_dl(const OSTask*) { ob_n_dl++; }
void ob_on_vi() { ob_n_vi++; }
static std::atomic<uint32_t> n_yield, us_yield; extern uintptr_t ob_module_base;
double ob_now() { return std::chrono::duration<double>(ultramodern::time_since_start()).count(); }
uint16_t ob_scene() { uint8_t* rdram = ob_rdram; return rdram && game.state ? (uint16_t)MEM_HU(0, (gpr)(int32_t)game.state) : 0xffff; }
extern "C" {
void ogre_sync_framebuffers() {}
void yield_self(uint8_t*);
void ob_yield_self(uint8_t* rdram) {  // 게임이 다른 스레드를 기다리는 반복문. 자주 불리면 느려지므로 센다
    auto t = std::chrono::steady_clock::now(); yield_self(rdram); n_yield++; us_yield += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t).count();
#ifndef __SWITCH__
    static const bool on = getenv("OB_YIELD"); if (on) { static std::mutex m; static std::map<uintptr_t, uint32_t> c; std::lock_guard l{m}; uint32_t n = ++c[(uintptr_t)__builtin_return_address(0) - ob_module_base]; if (n == 1 || n == 100 || n % 1000 == 0) printf("[%.2f][쉼] 모듈+%lX %u번째 (장면 %04X)\n", ob_now(), (unsigned long)((uintptr_t)__builtin_return_address(0) - ob_module_base), n, ob_scene()); }
#endif
}
extern std::atomic<int> ob_ext_pending; void ob_preempt_now(uint8_t*);
void ob_preempt(uint8_t* rdram) { if (ob_ext_pending.load(std::memory_order_relaxed) > 0) ob_preempt_now(rdram); }
void ob_thread_park(uint8_t* rdram, recomp_context*) {    // 아무도 보내지 않는 줄에서 영원히 기다린다 (다른 스레드에 차례를 넘긴다)
    constexpr int32_t Q = (int32_t)0x83801000; osCreateMesgQueue(rdram, Q, Q + 0x40, 1); for (;;) osRecvMesg(rdram, Q, 0, OS_MESG_BLOCK);
}
void ob_idle_park(uint8_t*, recomp_context*) { for (;;) std::this_thread::sleep_for(std::chrono::seconds(1)); }
int ob_fegetround() { switch (std::fegetround()) { case FE_UPWARD: return 1; case FE_DOWNWARD: return 2; case FE_TOWARDZERO: return 3; default: return 0; } }
int ob_fesetround(int m) { static const int t[] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO}; return std::fesetround(t[m & 3]); }
}
static void on_dma(uint32_t rom, uint32_t ram, uint32_t) {
    for (uint64_t i = 0; i < g_mod->bank_count; i++) {
        const ObBank& b = g_mod->banks[i];
        if (rom < b.rom || rom >= b.rom + b.size || ram != (uint32_t)b.ram + (rom - b.rom)) continue;
        if (recomp::overlays::is_function_bank_loaded(b.rom)) return;
        printf("[%.2f][bank] %s\n", ob_now(), b.name);
        recomp::overlays::load_function_bank(b.rom, b.ram, b.size, g_bank_funcs[i].data(), b.count);
        uint32_t s = (uint32_t)b.ram + b.size, e = (uint32_t)b.ram_end;
        if (e > s) { recomp::overlays::unload_overlapping_overlays((int32_t)s, e - s); memset(ultramodern::get_rdram_base() + (s - 0x80000000u), 0, e - s); }
        return;
    }
}
// 십자 단추로만 움직이는 게임: 왼쪽 스틱도 십자 단추로 친다 (여덟 방향)
__attribute__((weak)) bool game_stick_is_dpad() { return false; }
static void stick_to_dpad(uint16_t* b, float x, float y) { const float m = std::sqrt(x * x + y * y); if (m < .45f) return; x /= m; y /= m; if (x > .38f) *b |= 0x100; if (x < -.38f) *b |= 0x200; if (y < -.38f) *b |= 0x400; if (y > .38f) *b |= 0x800; }
__attribute__((weak)) int ob_game_rdp_vis(uint8_t*) { return -1; }
void ob_load_bank(uint32_t rom) {
    for (uint64_t i = 0; i < g_mod->bank_count; i++) { const ObBank& b = g_mod->banks[i]; if (b.rom != rom || recomp::overlays::is_function_bank_loaded(rom)) continue;
        printf("[%.2f][bank] %s\n", ob_now(), b.name); recomp::overlays::load_function_bank(b.rom, b.ram, b.size, g_bank_funcs[i].data(), b.count); return; }
}
static RspExitReason run_audio(uint8_t* r, uint32_t u) { ob_n_audio++; if (((RspUcodeFunc*)g_mod->audio_ucode)(r, u) != RspExitReason::Broke) printf("[rsp] 소리 작업 하나 건너뜀\n"); return RspExitReason::Broke; }
static RspExitReason run_none(uint8_t*, uint32_t) { return RspExitReason::Broke; }
bool ob_pick_rom(const std::string& dir, uint64_t& hash_out); const std::vector<uint8_t>& ob_code_ref(); void ob_code_free();
void ob_save_commit() { plat_commit(plat_dir()); }
std::string ob_data_dir(); std::filesystem::path ob_mod_base() { return ob_data_dir(); }
int main(int argc, char** argv) {
    plat_init(); const std::string dir = plat_dir(), assets = argc > 1 && !plat_installed() ? argv[1] : plat_asset_dir(); std::string err; uint64_t rom_hash = 0;
    if (!ob_pick_rom(assets, rom_hash)) plat_exit();
    auto t0 = std::chrono::steady_clock::now(); g_mod = live_build(ob_code_ref().data(), ob_code_ref().size(), ob_find_import, nullptr, err); ob_code_free();
    if (!g_mod) { plat_fatal("게임 코드를 바꾸지 못했습니다.\n" + err); plat_exit(); }
    printf("[live] 걸린 시간 %.2f초\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    recomp::register_config_path(dir);
    static std::vector<FuncEntry> mf; for (uint64_t i = 0; i < g_mod->main_count; i++) mf.push_back({(recomp_func_t*)g_mod->main_funcs[i].func, g_mod->main_funcs[i].offset, g_mod->main_funcs[i].size});
    static FuncEntry entry[] = {{(recomp_func_t*)g_mod->entrypoint, 0, game.entry_size}};
    static SectionTableEntry sec[2] = {{.rom_addr = 0x1000, .ram_addr = (int32_t)game.entry, .size = game.entry_size, .funcs = entry, .num_funcs = 1, .relocs = nullptr, .num_relocs = 0, .index = 0},
        {.rom_addr = g_mod->main_rom, .ram_addr = g_mod->main_ram, .size = g_mod->main_size, .funcs = mf.data(), .num_funcs = mf.size(), .relocs = nullptr, .num_relocs = 0, .index = 1}};
    static int none[] = {-1};
    recomp::overlays::register_overlays({.code_sections = sec, .num_code_sections = 2, .total_num_sections = 2}, {.table = none, .len = 1});
    for (uint64_t i = 0; i < g_mod->bank_count; i++) { auto& v = g_bank_funcs.emplace_back(); for (uint64_t k = 0; k < g_mod->banks[i].count; k++) v.push_back({g_mod->banks[i].funcs[k].ram, (recomp_func_t*)g_mod->banks[i].funcs[k].func, g_mod->banks[i].funcs[k].size}); }
    static std::u8string id((const char8_t*)game.id);
    recomp::GameEntry e{}; e.rom_hash = rom_hash; e.internal_name = game.rom_title; e.display_name = game.title; e.game_id = id;
    e.entrypoint_address = game.entry; e.entrypoint = (recomp_func_t*)g_mod->entrypoint; e.save_type = (recomp::SaveType)game.save; e.is_enabled = true; e.has_compressed_code = false;
    e.on_init_callback = [](uint8_t* r, recomp_context*) { ob_rdram = r; recomp::overlays::set_streamed_dma_hook(on_dma); game_init(r); };
    recomp::register_game(e);
    recomp::Configuration c{}; c.project_version = recomp::Version(0, 1, 0);
    c.rsp_callbacks = {.get_rsp_microcode = [](const OSTask* t) -> RspUcodeFunc* { uint32_t u = t->t.ucode; if (u == game.audio_ram) return run_audio; if (game.extra_ram && u == game.extra_ram) return (RspUcodeFunc*)g_mod->njpeg_ucode; printf("[rsp] 모르는 작업 %u %08X\n", (unsigned)t->t.type, u); return run_none; }};
    c.renderer_callbacks = {.create_render_context = [](uint8_t* r, ultramodern::renderer::WindowHandle, bool) { ob_rdram = r; return ob_create_gl(r); }};
    c.audio_callbacks = {.queue_samples = plat_audio, .get_frames_remaining = plat_audio_left, .set_frequency = plat_audio_rate};
    c.input_callbacks = {.poll_input = []() {}, .get_input = [](int p, uint16_t* b, float* x, float* y) -> bool { *b = 0; *x = *y = 0; if (p || !plat_pad(b, x, y)) return false; if (game_stick_is_dpad()) stick_to_dpad(b, *x, *y); game_frame(ob_rdram); return true; }, .set_rumble = [](int p, bool on) { if (p == 0) plat_rumble(on); },
        .get_connected_device_info = [](int p) { ultramodern::input::connected_device_info_t i{}; i.connected_device = p ? ultramodern::input::Device::None : ultramodern::input::Device::Controller; i.connected_pak = p ? ultramodern::input::Pak::None : (ultramodern::input::Pak)game.pak; return i; }};
    c.gfx_callbacks = {.create_gfx = nullptr, .create_window = [](void*) { return plat_window(); }, .update_gfx = [](void*) { plat_pump(); }};
    c.error_handling_callbacks = {.message_box = [](const char* m) { plat_fatal(m); }};
    c.message_queue_control = {.requeue_timer = false, .requeue_vi = false};   // 시계 소식은 원래 기계처럼 줄이 꽉 차 있으면 버린다
    std::thread([] { ultramodern::sleep_milliseconds(500); recomp::start_game(id, ""); }).detach();
    std::thread([] { uint16_t last = 0xfffe; int k = 0; uint32_t d0 = 0, v0 = 0, a0 = 0; for (;;) { ultramodern::sleep_milliseconds(50); uint16_t s = ob_scene(); if (s != last && s < game.states) { printf("[%.2f][scene] %04X\n", ob_now(), s); last = s; }
        if (++k % 200 == 0) { printf("[%.2f][stat] 10초 동안 화면 %u, VI %u, 소리 %u, 쉼 %u회 %ums%s\n", ob_now(), ob_n_dl - d0, ob_n_vi - v0, ob_n_audio - a0, n_yield.exchange(0), us_yield.exchange(0) / 1000, (game_stat() + plat_cpu()).c_str()); d0 = ob_n_dl; v0 = ob_n_vi; a0 = ob_n_audio; } } }).detach();
    recomp::start(c); plat_exit();
}
