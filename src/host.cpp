// 오우거배틀 64 한글판 네이티브 엔진. 게임 코드는 들어 있지 않고 실행할 때 모듈로 불러온다.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cfenv>
#include <atomic>
#include <thread>
#include <filesystem>
#include <memory>
#include <vector>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/overlays.hpp"
#include "librecomp/rsp.hpp"
#include "ultramodern/ultramodern.hpp"
#include "ultramodern/renderer_context.hpp"
#include "module_loader.hpp"
#include "plat.hpp"
uint32_t ob_n_dl, ob_n_vi, ob_n_audio; uint8_t* ob_rdram;
static const ObModule* g_mod;
static std::vector<std::vector<recomp::overlays::BankFunctionEntry>> g_bank_funcs;
static constexpr uint32_t SCENE = 0x800E7E7E, AUDIO_UCODE = 0x8009DE10, NJPEG_UCODE = 0x8009EB40;
std::unique_ptr<ultramodern::renderer::RendererContext> ob_create_gl(uint8_t*);
void ob_on_dl(const OSTask*) { ob_n_dl++; }
void ob_on_vi() { ob_n_vi++; }
double ob_now() { return std::chrono::duration<double>(ultramodern::time_since_start()).count(); }
uint16_t ob_scene() { uint8_t* rdram = ob_rdram; return rdram ? (uint16_t)MEM_HU(0, (gpr)(int32_t)SCENE) : 0xffff; }
extern "C" {
void ogre_input_repeat_begin(uint8_t*, uint64_t*) {}
void ogre_input_repeat_end(uint8_t*) {}
void ogre_sync_framebuffers() {}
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
static bool pick_rom(std::u8string id, const std::string& dir) {
    recomp::check_all_stored_roms(); if (recomp::is_rom_valid(id)) return true;
    std::error_code ec; bool any = false;
    for (auto& f : std::filesystem::directory_iterator(dir, ec)) {
        std::string x = f.path().extension().string(); for (auto& c : x) c = tolower(c);
        if (x != ".z64" && x != ".n64" && x != ".v64") continue;
        any = true; auto r = recomp::select_rom(f.path(), id); printf("[rom] %s -> %d\n", f.path().c_str(), (int)r);
        if (r == recomp::RomValidationError::Good) return true;
    }
    plat_fatal(any ? "이 폴더의 롬은 지원하는 한글판이 아닙니다.\n오우거배틀 64 한글판(NOBJ Rev 1, 40MB)이 필요합니다." : "롬 파일이 없습니다.\n한글판 롬(.z64)을 switch/ob64kr 폴더에 넣어 주세요.");
    return false;
}
int main(int argc, char** argv) {
    plat_init(); const std::string dir = plat_dir(); std::string err;
    g_mod = ob_load_module((dir + "/ob64kr_game.bin").c_str(), err);
    if (!g_mod) { plat_fatal(err + "\nob64kr_game.bin 을 switch/ob64kr 폴더에 넣어 주세요."); plat_exit(); }
    recomp::register_config_path(dir);
    static std::vector<FuncEntry> mf; for (uint64_t i = 0; i < g_mod->main_count; i++) mf.push_back({(recomp_func_t*)g_mod->main_funcs[i].func, g_mod->main_funcs[i].offset, g_mod->main_funcs[i].size});
    static FuncEntry entry[] = {{(recomp_func_t*)g_mod->entrypoint, 0, 0x3C}};
    static SectionTableEntry sec[2] = {{.rom_addr = 0x1000, .ram_addr = 0x80070C00, .size = 0x3C, .funcs = entry, .num_funcs = 1, .relocs = nullptr, .num_relocs = 0, .index = 0},
        {.rom_addr = g_mod->main_rom, .ram_addr = g_mod->main_ram, .size = g_mod->main_size, .funcs = mf.data(), .num_funcs = mf.size(), .relocs = nullptr, .num_relocs = 0, .index = 1}};
    static int none[] = {-1};
    recomp::overlays::register_overlays({.code_sections = sec, .num_code_sections = 2, .total_num_sections = 2}, {.table = none, .len = 1});
    for (uint64_t i = 0; i < g_mod->bank_count; i++) { auto& v = g_bank_funcs.emplace_back(); for (uint64_t k = 0; k < g_mod->banks[i].count; k++) v.push_back({g_mod->banks[i].funcs[k].ram, (recomp_func_t*)g_mod->banks[i].funcs[k].func, g_mod->banks[i].funcs[k].size}); }
    static std::u8string id = u8"ob64-kr";
    recomp::GameEntry e{}; e.rom_hash = g_mod->rom_hash; e.internal_name = "OgreBattle64"; e.display_name = "Ogre Battle 64 KR"; e.game_id = id;
    e.entrypoint_address = 0x80070C00; e.entrypoint = (recomp_func_t*)g_mod->entrypoint; e.save_type = recomp::SaveType::Sram; e.is_enabled = true; e.has_compressed_code = false;
    e.on_init_callback = [](uint8_t* r, recomp_context*) { ob_rdram = r; recomp::overlays::set_streamed_dma_hook(on_dma); };
    recomp::register_game(e);
    if (!pick_rom(id, dir)) plat_exit();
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
        if (++k % 200 == 0) { printf("[%.2f][stat] 10초 동안 화면 %u, VI %u, 소리 %u\n", ob_now(), ob_n_dl - d0, ob_n_vi - v0, ob_n_audio - a0); d0 = ob_n_dl; v0 = ob_n_vi; a0 = ob_n_audio; } } }).detach();
    recomp::start(c); plat_exit();
}
