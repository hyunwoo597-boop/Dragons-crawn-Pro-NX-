// 오우거배틀 64 한글판 네이티브 엔진. 게임 코드는 들어 있지 않고 실행할 때 모듈로 불러온다.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cfenv>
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
uint32_t ob_n_dl, ob_n_vi, ob_n_audio; uint8_t* ob_rdram;
static const ObModule* g_mod;
static std::vector<std::vector<recomp::overlays::BankFunctionEntry>> g_bank_funcs;
static constexpr uint32_t SCENE = 0x800E7E7E, AUDIO_UCODE = 0x8009DE10, NJPEG_UCODE = 0x8009EB40;
std::unique_ptr<ultramodern::renderer::RendererContext> ob_create_gl(uint8_t*);
void ob_on_dl(const OSTask*) { ob_n_dl++; }
void ob_on_vi() { ob_n_vi++; }
static std::atomic<uint32_t> n_yield, us_yield; extern uintptr_t ob_module_base;
double ob_now() { return std::chrono::duration<double>(ultramodern::time_since_start()).count(); }
uint16_t ob_scene() { uint8_t* rdram = ob_rdram; return rdram ? (uint16_t)MEM_HU(0, (gpr)(int32_t)SCENE) : 0xffff; }
extern "C" {
void ogre_input_repeat_begin(uint8_t*, uint64_t*) {}
void ogre_input_repeat_end(uint8_t*) {}
void ogre_sync_framebuffers() {}
void yield_self(uint8_t*);
void ob_yield_self(uint8_t* rdram) {  // 게임이 다른 스레드를 기다리는 반복문. 자주 불리면 느려지므로 센다
    auto t = std::chrono::steady_clock::now(); yield_self(rdram); n_yield++; us_yield += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t).count();
#ifndef __SWITCH__
    static const bool on = getenv("OB_YIELD"); if (on) { static std::mutex m; static std::map<uintptr_t, uint32_t> c; std::lock_guard l{m}; uint32_t n = ++c[(uintptr_t)__builtin_return_address(0) - ob_module_base]; if (n == 1 || n == 100 || n % 1000 == 0) printf("[%.2f][쉼] 모듈+%lX %u번째 (장면 %04X)\n", ob_now(), (unsigned long)((uintptr_t)__builtin_return_address(0) - ob_module_base), n, ob_scene()); }
#endif
}
void ob_idle_park() { for (;;) std::this_thread::sleep_for(std::chrono::seconds(1)); }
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
static RspExitReason run_audio(uint8_t* r, uint32_t u) { ob_n_audio++; if (((RspUcodeFunc*)g_mod->audio_ucode)(r, u) != RspExitReason::Broke) printf("[rsp] 소리 작업 하나 건너뜀\n"); return RspExitReason::Broke; }
static RspExitReason run_none(uint8_t*, uint32_t) { return RspExitReason::Broke; }
bool ob_pick_rom(const std::string& dir, uint64_t& hash_out, bool any_ver); const std::vector<uint8_t>& ob_rom_ref();
void ob_save_commit() { plat_commit(plat_dir()); }
std::string ob_data_dir(); std::filesystem::path ob_mod_base() { return ob_data_dir(); }
int main(int argc, char** argv) {
    plat_init(); const std::string dir = plat_dir(), assets = argc > 1 && !plat_installed() ? argv[1] : plat_asset_dir(); std::string err;
    uint64_t rom_hash = 0; bool picked = false; const std::string mod = assets + "/ob64kr_game.bin";
    std::error_code ec; if (std::filesystem::exists(mod, ec)) {
        g_mod = ob_load_module(mod.c_str(), err);
        if (!g_mod) { plat_fatal(err + (plat_installed() ? "\nNSP를 다시 만들어 주세요." : "\nob64kr_game.bin 을 다시 넣어 주세요.")); plat_exit(); }
        if (g_mod->rom_hash != OB_ROM_ID) { plat_fatal("ob64kr_game.bin 이 예전 한글판용입니다.\n1.5판용 파일로 바꿔 주세요."); plat_exit(); }
    }
    if (!g_mod || getenv("OB_LIVE")) {      // 변환된 파일이 없으면 롬에서 바로 바꾼다
        if (!ob_pick_rom(assets, rom_hash, true)) plat_exit(); picked = true; auto t = std::chrono::steady_clock::now(); const ObModule* old = g_mod;
        g_mod = live_build(ob_rom_ref().data(), ob_rom_ref().size(), ob_find_import, nullptr, err);
        if (!g_mod) { plat_fatal("게임 코드를 바꾸지 못했습니다.\n" + err); plat_exit(); }
        printf("[live] 걸린 시간 %.2f초\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count());
#ifndef __SWITCH__
        if (old && getenv("OB_RSPCMP")) {   // 시험용: 미리 변환한 것과 결과 견주기
            static const ObModule *a, *b; a = old; b = g_mod; static ObModule mix; mix = *g_mod; g_mod = &mix; static long n[2], bad[2]; static double tm[2][2];
            struct C { static RspExitReason go(uint8_t* r, uint32_t u, int k) { static uint8_t *X = (uint8_t*)calloc(64 << 20, 1), *Y = (uint8_t*)calloc(64 << 20, 1); static uint8_t D[4096], E[4096]; memcpy(X, r, 0x800000); asm volatile("" ::: "memory"); for (int i = 0; i < 0x800000; i += 4) *(volatile uint32_t*)(Y + i) = *(volatile uint32_t*)(X + i); memcpy(D, dmem, 4096);    // 다른 스레드가 끼어들지 않게 사본에서 돌린다
                auto now = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }; double t = now(); auto x = ((RspUcodeFunc*)(k ? a->njpeg_ucode : a->audio_ucode))(X, u); tm[k][0] += now() - t; memcpy(E, dmem, 4096); memcpy(dmem, D, 4096);
                t = now(); auto y = ((RspUcodeFunc*)(k ? b->njpeg_ucode : b->audio_ucode))(Y, u); tm[k][1] += now() - t; n[k]++; if ((x != y || memcmp(X, Y, 0x800000) || memcmp(dmem, E, 4096)) && bad[k]++ < 5) { int c = 0, f = -1, l = 0, dc = 0, df = -1, dl = 0; for (int i = 0; i < 0x800000; i++) if (X[i] != Y[i]) { if (f < 0) f = i; c++; l = i; } for (int i = 0; i < 4096; i++) if (dmem[i] != E[i]) { if (df < 0) df = i; dc++; dl = i; } printf("[rsp견줌] 다름 %d #%ld 끝 %d/%d 램 %d곳 %X~%X, dmem %d곳 %X~%X\n", k, n[k], (int)x, (int)y, c, f, l, dc, df, dl); if (k) { FILE* o = fopen("/tmp/lv/jpg.bin", "wb"); fwrite(D, 1, 4096, o); fwrite(r, 1, 0x800000, o); fclose(o); } }
                if (n[k] % 300 == 1 || k) printf("[rsp견줌] %s %ld개 다름 %ld 시간 %.3f / %.3fms\n", k ? "그림" : "소리", n[k], bad[k], tm[k][0] / n[k] * 1000, tm[k][1] / n[k] * 1000); memcpy(dmem, D, 4096); return ((RspUcodeFunc*)(k ? b->njpeg_ucode : b->audio_ucode))(r, u); } };
            mix.audio_ucode = (void*)+[](uint8_t* r, uint32_t u) { return C::go(r, u, 0); }; mix.njpeg_ucode = (void*)+[](uint8_t* r, uint32_t u) { return C::go(r, u, 1); };
        }
#endif
    }
    recomp::register_config_path(dir);
    static std::vector<FuncEntry> mf; for (uint64_t i = 0; i < g_mod->main_count; i++) mf.push_back({(recomp_func_t*)g_mod->main_funcs[i].func, g_mod->main_funcs[i].offset, g_mod->main_funcs[i].size});
    static FuncEntry entry[] = {{(recomp_func_t*)g_mod->entrypoint, 0, 0x3C}};
    static SectionTableEntry sec[2] = {{.rom_addr = 0x1000, .ram_addr = 0x80070C00, .size = 0x3C, .funcs = entry, .num_funcs = 1, .relocs = nullptr, .num_relocs = 0, .index = 0},
        {.rom_addr = g_mod->main_rom, .ram_addr = g_mod->main_ram, .size = g_mod->main_size, .funcs = mf.data(), .num_funcs = mf.size(), .relocs = nullptr, .num_relocs = 0, .index = 1}};
    static int none[] = {-1};
    recomp::overlays::register_overlays({.code_sections = sec, .num_code_sections = 2, .total_num_sections = 2}, {.table = none, .len = 1});
    for (uint64_t i = 0; i < g_mod->bank_count; i++) { auto& v = g_bank_funcs.emplace_back(); for (uint64_t k = 0; k < g_mod->banks[i].count; k++) v.push_back({g_mod->banks[i].funcs[k].ram, (recomp_func_t*)ob_talk_hook(g_mod->banks[i].name, g_mod->banks[i].funcs[k].ram, ob_turbo_hook(g_mod->banks[i].name, g_mod->banks[i].funcs[k].ram, g_mod->banks[i].funcs[k].func)), g_mod->banks[i].funcs[k].size}); }
    static std::u8string id = u8"ob64-kr";
    if (!picked && !ob_pick_rom(assets, rom_hash, false)) plat_exit();
    recomp::GameEntry e{}; e.rom_hash = rom_hash; e.internal_name = "OgreBattle64"; e.display_name = "Ogre Battle 64 KR"; e.game_id = id;
    e.entrypoint_address = 0x80070C00; e.entrypoint = (recomp_func_t*)g_mod->entrypoint; e.save_type = recomp::SaveType::Sram; e.is_enabled = true; e.has_compressed_code = false;
    e.on_init_callback = [](uint8_t* r, recomp_context*) { ob_rdram = r; recomp::overlays::set_streamed_dma_hook(on_dma); };
    recomp::register_game(e);
    recomp::Configuration c{}; c.project_version = recomp::Version(0, 1, 0);
    c.rsp_callbacks = {.get_rsp_microcode = [](const OSTask* t) -> RspUcodeFunc* { uint32_t u = t->t.ucode; if (u == AUDIO_UCODE) return run_audio; if (u == NJPEG_UCODE) return (RspUcodeFunc*)g_mod->njpeg_ucode; printf("[rsp] 모르는 작업 %u %08X\n", (unsigned)t->t.type, u); return run_none; }};
    c.renderer_callbacks = {.create_render_context = [](uint8_t* r, ultramodern::renderer::WindowHandle, bool) { ob_rdram = r; return ob_create_gl(r); }};
    c.audio_callbacks = {.queue_samples = plat_audio, .get_frames_remaining = plat_audio_left, .set_frequency = plat_audio_rate};
    c.input_callbacks = {.poll_input = []() {}, .get_input = [](int p, uint16_t* b, float* x, float* y) -> bool { *b = 0; *x = *y = 0; return p == 0 && plat_pad(b, x, y); }, .set_rumble = [](int p, bool on) { if (p == 0) plat_rumble(on); },
        .get_connected_device_info = [](int p) { ultramodern::input::connected_device_info_t i{}; i.connected_device = p ? ultramodern::input::Device::None : ultramodern::input::Device::Controller; return i; }};
    c.gfx_callbacks = {.create_gfx = nullptr, .create_window = [](void*) { return plat_window(); }, .update_gfx = [](void*) { plat_pump(); }};
    c.error_handling_callbacks = {.message_box = [](const char* m) { plat_fatal(m); }};
    c.message_queue_control = {.requeue_vi = false};
    std::thread([] { ultramodern::sleep_milliseconds(500); recomp::start_game(id, ""); }).detach();
    std::thread([] { uint16_t last = 0xfffe; int k = 0; uint32_t d0 = 0, v0 = 0, a0 = 0; for (;;) { ultramodern::sleep_milliseconds(50); uint16_t s = ob_scene(); if (s != last && s < 0x1F) { printf("[%.2f][scene] %04X\n", ob_now(), s); last = s; }
        if (++k % 200 == 0) { printf("[%.2f][stat] 10초 동안 화면 %u, VI %u, 소리 %u, 쉼 %u회 %ums%s\n", ob_now(), ob_n_dl - d0, ob_n_vi - v0, ob_n_audio - a0, n_yield.exchange(0), us_yield.exchange(0) / 1000, (ob_turbo_stat() + ob_talk_stat() + plat_cpu()).c_str()); d0 = ob_n_dl; v0 = ob_n_vi; a0 = ob_n_audio; } } }).detach();
    recomp::start(c); plat_exit();
}
