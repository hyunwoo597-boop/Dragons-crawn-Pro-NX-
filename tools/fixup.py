#!/usr/bin/env python3
"""N64ModernRuntime을 한글판 주소와 스위치(64MB 메모리)에 맞게 고친다. 인자: 런타임 폴더, 단계(addr|nx)"""
import re,sys,glob,os
rt,stage=sys.argv[1:3]; here=os.path.dirname(os.path.abspath(__file__))
def rd(p): return open(os.path.join(rt,p),encoding='utf-8',errors='surrogateescape').read()
def wr(p,s): open(os.path.join(rt,p),'w',encoding='utf-8',errors='surrogateescape').write(s)
def sub(p,a,b,n=1):
    s=rd(p)
    if a not in s: sys.exit('fixup: %s 에서 못 찾음: %r'%(p,a[:70]))
    wr(p,s.replace(a,b) if n==0 else s.replace(a,b,n))
if stage=='addr':
    m={l.split()[0].upper():l.split()[1] for l in open(here+'/addr_us_to_kr.txt') if l.strip()}
    n=0
    for f in glob.glob(rt+'/librecomp/**/*.?pp',recursive=True)+glob.glob(rt+'/ultramodern/**/*.?pp',recursive=True):
        p=os.path.relpath(f,rt); s=rd(p)
        def r(x):
            global n
            k=x[1].upper()
            if k in m: n+=1; return '0x'+m[k]
            return x[0]
        t=re.sub(r'0x(80[0-9A-Fa-f]{6})\b',r,s)
        if t!=s: wr(p,t)
    print('주소',n); sys.exit()
wh='ultramodern/include/ultramodern/renderer_context.hpp'
sub(wh,'#elif defined(__linux__) || defined(__ANDROID__)\n','#elif defined(__linux__) || defined(__ANDROID__) || defined(__SWITCH__)\n')
ad='librecomp/include/librecomp/addresses.hpp'; s=rd(ad); wr(ad,s.replace('#ifdef __SWITCH__','#ifdef OB_NX',1))
sub('librecomp/src/heap.cpp','constexpr size_t MMIO_SCRATCH_SIZE = 0x800000U;','''#ifdef OB_NX
    constexpr size_t MMIO_SCRATCH_SIZE = 0x900000U;  // + 메시지 배달 스레드용 1MB
#else
    constexpr size_t MMIO_SCRATCH_SIZE = 0x800000U;
#endif''')
for a,b in (('0x8E000000','0x83700000'),('0x8E001000','0x83701000'),('0x8E010000','0x83710000')):
    sub('librecomp/src/recomp.cpp',a,b)
sub('librecomp/src/pi.cpp','(int32_t)0x9F800000','(int32_t)0x83800000'); sub('librecomp/src/pi.cpp','(int32_t)0x9F800020','(int32_t)0x83800020')
rh='N64Recomp/include/recomp.h'
sub(rh,'#define MMIO_SCRATCH_OFFSET 0x1F800000u','#define MMIO_SCRATCH_OFFSET 0x03800000u')
sub(rh,'    return a - 0x80000000u;\n','    return (a - 0x80000000u) & 0x03FFFFFFu;  // 64MB 밖으로 나가지 않게\n')
ov='librecomp/src/overlays.cpp'
sub(ov,'#include <execinfo.h>','#ifndef __SWITCH__\n#include <execinfo.h>\n#endif')
sub(ov,'#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)\n    // Temporary: dump the host','#if !defined(__EMSCRIPTEN__) && !defined(_WIN32) && !defined(__SWITCH__)\n    // Temporary: dump the host')
# 함수 찾기를 배열로 (주소 -> 함수), 해시맵은 원본 그대로 유지
s=rd(ov)
s=s.replace('extern "C" recomp_func_t * get_function(int32_t addr) {\n','''struct FastFunc { int32_t addr; recomp_func_t* func; };
static FastFunc fast_funcs[0x2000];
static std::atomic<uint32_t> fast_epoch{1};
static uint32_t fast_seen = 0;
void ob_functions_changed() { fast_epoch.fetch_add(1, std::memory_order_release); }

extern "C" recomp_func_t * get_function(int32_t addr) {
    const uint32_t epoch = fast_epoch.load(std::memory_order_acquire);
    if (epoch != fast_seen) { memset(fast_funcs, 0, sizeof fast_funcs); fast_seen = epoch; }
    FastFunc& slot = fast_funcs[((uint32_t)addr >> 2) & 0x1FFF];
    if (slot.addr == addr && slot.func != nullptr) return slot.func;
''',1).replace('''    if (func_find != func_map.end()) {
        return func_find->second;''','''    if (func_find != func_map.end()) {
        slot = { addr, func_find->second };
        return func_find->second;''',1)
s=s.replace('static std::unordered_map<int32_t, recomp_func_t*> func_map{};','''void ob_functions_changed();
struct ObFuncMap : std::unordered_map<int32_t, recomp_func_t*> {
    using Base = std::unordered_map<int32_t, recomp_func_t*>;
    recomp_func_t*& operator[](int32_t a) { ob_functions_changed(); return Base::operator[](a); }
    size_t erase(int32_t a) { ob_functions_changed(); return Base::erase(a); }
    void clear() { ob_functions_changed(); Base::clear(); }
};
static ObFuncMap func_map{};''',1)
s='#include <atomic>\n#include <cstring>\n'+s; wr(ov,s)
ev='ultramodern/src/events.cpp'
th='ultramodern/src/threads.cpp'
sub(th,'#elif defined(__APPLE__)\nvoid ultramodern::set_native_thread_name','''#elif defined(__SWITCH__)
extern "C" void dk64nx_place_thread(const char* name);
extern "C" void dk64nx_set_thread_priority(int level);
void ultramodern::set_native_thread_name(const std::string& name) { dk64nx_place_thread(name.c_str()); }
void ultramodern::set_native_thread_priority(ThreadPriority pri) { dk64nx_set_thread_priority(static_cast<int>(pri)); }
#elif defined(__APPLE__)
void ultramodern::set_native_thread_name''')
sub(th,'void wait_for_resumed(RDRAM_ARG','''static void track_context(UltraThreadContext*) {}
static void untrack_context(UltraThreadContext*) {}
void ultramodern::exit_thread_if_stopping() {}
#if defined(__SWITCH__)
bool ultramodern::stop_thread(std::thread&) { return false; }
#endif

void wait_for_resumed(RDRAM_ARG''')
print('nx 수정 끝')
# RSP 섞기표를 실행 중에 쓰지 않는 상수로 (모듈의 메모리는 읽기 전용)
vu='librecomp/include/librecomp/rsp_vu_impl.hpp'; s=rd(vu)
a=s.index('        static const __m128i shuffle[16] = {'); b=s.index('        };\n',a)
rows=re.findall(r'_mm_set_epi8\(([^)]*)\)',s[a:b]); assert len(rows)==16
t='        alignas(16) static constexpr unsigned char shuffle[16][16] = {\n'+''.join('            {%s},\n'%','.join(reversed([v.strip() for v in r.split(',')])) for r in rows)
s=s[:a]+t+s[b:]; s=s.replace('_mm_shuffle_epi8(v128, shuffle[index])','_mm_shuffle_epi8(v128, _mm_load_si128((const __m128i*)shuffle[index]))',1); wr(vu,s)
# 밀린 화면 표시 요청 건너뛰기를 리눅스 시험판에서도 같게
s=rd(ev); keep='#ifdef __SWITCH__\n#include <switch/types.h>'; assert keep in s
s=s.replace(keep,'@@KEEP@@').replace('#ifdef __SWITCH__','#ifdef OB_NX').replace('@@KEEP@@',keep); wr(ev,s)
# 실행용 사본 이름을 롬과 겹치지 않게 (사용자 롬을 지우는 일이 없도록)
sub('librecomp/src/recomp.cpp','return game_id + u8".z64";','return game_id + u8".cache";')
# 할 일이 없을 때 그림 스레드가 1ms마다 깨지 않게
sub(ev,'wait_dequeue_timed(action, 1ms)','wait_dequeue_timed(action, 8ms)')
# 롬은 엔진이 이미 확인해 메모리에 들고 있으므로 다시 읽지 않는다. 세이브를 쓴 뒤에는 확정(커밋)한다. (설치형은 세이브가 타이틀 세이브 공간에 들어간다)
rc='librecomp/src/recomp.cpp'
sub(rc,'bool check_stored_rom(const recomp::GameEntry& game_entry) {\n','bool ob_have_rom(); bool ob_take_rom(std::vector<uint8_t>&); std::filesystem::path ob_mod_base();\nbool check_stored_rom(const recomp::GameEntry& game_entry) {\n    if (ob_have_rom()) return true;\n')
sub(rc,'    std::vector<uint8_t> stored_rom_data = read_file(config_path / find_it->second.stored_filename());\n','    std::vector<uint8_t> stored_rom_data;\n    if (ob_take_rom(stored_rom_data)) { recomp::set_rom_contents(std::move(stored_rom_data)); return true; }\n    stored_rom_data = read_file(config_path / find_it->second.stored_filename());\n')
sub(rc,'void recomp::mods::initialize_mods() {\n','std::filesystem::path ob_mod_base();\nvoid recomp::mods::initialize_mods() {\n')
s=rd(rc)
for a in ('config_path / mods_directory','config_path / mod_config_directory','config_path / "mods.json"'): s=s.replace(a,a.replace('config_path','ob_mod_base()'))
wr(rc,s)
pi='librecomp/src/pi.cpp'
sub(pi,'        printf("[save] wrote %s (%zu bytes)\\n"','        ob_save_commit();\n        printf("[save] wrote %s (%zu bytes)\\n"')
sub(pi,'void update_save_file() {\n','void ob_save_commit();\nvoid update_save_file() {\n')
