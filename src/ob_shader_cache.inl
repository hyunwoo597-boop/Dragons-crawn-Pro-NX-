// 셰이더 저장소. glsl_ShaderStorage.cpp 끝에 포함된다.
// shaders.key : 지금까지 쓴 조합 목록 (한 줄에 하나). 다음 실행 때 미리 만들어 게임 중에 멈추지 않게 한다.
// shaders.bin : 드라이버가 만들어 준 결과물. 같은 빌드, 같은 드라이버일 때만 쓴다.
#include <cstdio>
#include <set>
#include <map>
#include <chrono>
#include "GBI.h"
#include "ob_shader_keys.inc"
#include "writer.h"
void ob_progress(unsigned done, unsigned total); std::string ob_data_dir(); void plat_commit(const std::string&);
namespace {
struct BinHead { char magic[8]; u64 id; }; struct RecHead { u32 magic, len; u64 key, sum; };
u64 fnv(const void* p, size_t n, u64 h = 0xcbf29ce484222325ull) { const u8* b = (const u8*)p; for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001b3ull; return h; }
u64 cache_id() {
    u64 h = fnv(__DATE__ __TIME__, sizeof(__DATE__ __TIME__)); const u32 o = graphics::CombinerProgram::getShaderCombinerOptionsBits(); h = fnv(&o, 4, h);
    for (GLenum e : {GL_RENDERER, GL_VERSION}) if (const char* s = (const char*)glGetString(e)) h = fnv(s, strlen(s), h);
    return h;
}
void commit() { plat_commit(ob_data_dir()); }
std::string path(const char* n) { return ob_data_dir() + "/" + n; }
double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
bool g_ready = false; std::set<u64> g_known;
struct MemBuf : std::streambuf { MemBuf(char* p, size_t n) { setg(p, p, p + n); } };
void add_bin(graphics::CombinerProgram* p) {
    if (!graphics::Context::ShaderProgramBinary) return;
    static int first = 0; const std::string mark = path("shaders.off");  // 드라이버 저장 기능이 죽으면 이 파일이 남아, 다음부터 그 기능을 쓰지 않는다
    if (!first) if (FILE* f = fopen(mark.c_str(), "wb")) { fclose(f); commit(); }
    std::vector<char> d; const bool ok = p->getBinaryForm(d) && !d.empty(); if (!first++) { remove(mark.c_str()); commit(); } if (!ok) return;
    const RecHead r{0x4352424f, (u32)d.size(), p->getKey().getMux(), fnv(d.data(), d.size())}; std::string o((const char*)&r, sizeof r); o.append(d.data(), d.size()); ob_append_later(path("shaders.bin"), std::move(o));
}
}
// 게임 중에 새로 만든 셰이더를 기록
void ob_shader_add(graphics::CombinerProgram* p) {
    if (!g_ready || !g_known.insert(p->getKey().getMux()).second) return;
    char l[24]; snprintf(l, sizeof l, "%016llx\n", (unsigned long long)p->getKey().getMux()); ob_append_later(path("shaders.key"), l);
    add_bin(p);
}
static bool ob_shader_load(graphics::Combiners& out, const opengl::GLInfo& gi, opengl::CachedUseProgram* use) {
    std::vector<u64> keys; std::set<u64> dup; auto want = [&](u64 k) { if (dup.insert(k).second) keys.push_back(k); };
    for (u64 k : ob_shader_keys) want(k);
    if (FILE* f = fopen(path("shaders.key").c_str(), "r")) { char l[64]; unsigned long long k; int n; while (fgets(l, sizeof l, f)) if (sscanf(l, "%llx%n", &k, &n) == 1 && n == 16) want(k); fclose(f); }
    if (FILE* f = fopen(path("shaders.off").c_str(), "rb")) { fclose(f); graphics::Context::ShaderProgramBinary = false; printf("[셰이더] 드라이버 저장 기능 끔 (shaders.off)\n"); }
    // 저장된 결과물 읽기. 지난번에 읽다가 멈췄다면(표시 파일이 남아 있으면) 버리고 새로 만든다.
    std::map<u64, std::vector<char>> bins; const std::string bp = path("shaders.bin"), mark = path("shaders.loading"); const BinHead want_head{{'O','B','S','H','D','R','1',0}, cache_id()}; bool reuse = false;
    bool bad = false; if (FILE* f = fopen(mark.c_str(), "rb")) { fclose(f); bad = true; printf("[셰이더] 지난번에 읽는 도중 멈춤 - 저장분을 버림\n"); }
    if (graphics::Context::ShaderProgramBinary && !bad) if (FILE* f = fopen(bp.c_str(), "rb")) {
        BinHead h; if (fread(&h, sizeof h, 1, f) == 1 && !memcmp(&h, &want_head, sizeof h)) { reuse = true; RecHead r; long good = sizeof h;
            while (fread(&r, sizeof r, 1, f) == 1 && r.magic == 0x4352424f && r.len < 0x400000) { std::vector<char> d(r.len); if (fread(d.data(), 1, r.len, f) != r.len || fnv(d.data(), r.len) != r.sum) { reuse = false; break; } bins[r.key] = std::move(d); good += sizeof r + r.len; }
            fseek(f, 0, SEEK_END); if (ftell(f) != good) reuse = false; }
        fclose(f);
    }
    const bool rewrite = graphics::Context::ShaderProgramBinary && !reuse;
    if (rewrite) if (FILE* f = fopen(bp.c_str(), "wb")) { fwrite(&want_head, sizeof want_head, 1, f); fclose(f); }
    std::unique_ptr<CombinerProgramUniformFactory> uf; if (config.generalEmulation.enableInaccurateTextureCoordinates) uf = std::make_unique<CombinerProgramUniformFactoryFast>(gi); else uf = std::make_unique<CombinerProgramUniformFactoryAccurate>(gi);
    unsigned nb = 0, nc = 0, i = 0; double tb = 0, tc = 0; const bool hwl = GBI.isHWLSupported(); g_ready = true; g_known.clear();
    if (!bins.empty()) if (FILE* f = fopen(mark.c_str(), "wb")) { fclose(f); commit(); }
    for (u64 k : keys) {
        ob_progress(i++, keys.size()); CombinerKey key(k, false); GBI.setHWLSupported(key.isHWLSupported()); graphics::CombinerProgram* p = nullptr; double t = now_ms();
        auto b = bins.find(k);
        if (b != bins.end()) { MemBuf mb(b->second.data(), b->second.size()); std::istream is(&mb); CombinerKey ck; ck.read(is); p = _readCombinerProgramFromStream(is, ck, uf, use); if (p) { nb++; tb += now_ms() - t; } }
        const bool from_bin = p != nullptr; if (!p) { t = now_ms(); p = Combiner_Compile(key); nc++; tc += now_ms() - t; }
        if (!p) continue; p->update(true);
        if (p->getKey().getMux() != k || out.count(p->getKey())) { printf("[셰이더] 이상한 조합 %016llx\n", (unsigned long long)k); delete p; continue; }
        out[p->getKey()] = p; g_known.insert(k); if (rewrite || !bins.count(k)) add_bin(p);
    }
    ob_progress(keys.size(), keys.size()); GBI.setHWLSupported(hwl); remove(mark.c_str()); commit();
    printf("[셰이더] 준비 %zu개: 저장분 %u개 %.0fms, 새로 만듦 %u개 %.0fms (저장 기능 %s)\n", out.size(), nb, tb, nc, tc, graphics::Context::ShaderProgramBinary ? "사용" : "없음");
    while (glGetError() != GL_NO_ERROR) {}
    return !out.empty();
}
bool ShaderStorage::saveShadersStorage(const graphics::Combiners&) const { return true; }
bool ShaderStorage::loadShadersStorage(graphics::Combiners& c) { return ob_shader_load(c, m_glinfo, m_useProgram); }
