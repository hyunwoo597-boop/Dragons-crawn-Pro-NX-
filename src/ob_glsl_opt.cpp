// GLideN64가 만든 픽셀 셰이더를 같은 결과가 나오는 가벼운 계산으로 바꾼다.
//  - 텍스처: 반복·반사·끝 고정을 그래픽 칩의 기본 기능으로 표현할 수 있으면 4번 읽기 대신 1번 읽기
//  - 섞기: 픽셀마다 고르던 섞기 방식을 미리 계산한 상수로
//  - 값이 0~1을 벗어날 수 없는 곳의 되감기 계산 제거
#include <string>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <memory>
#include "Config.h"
#include "gDP.h"
#include "gSP.h"
#include "Textures.h"
#include "DisplayWindow.h"
#include "GraphicsDrawer.h"
#include "Graphics/Context.h"
#include "Graphics/OpenGLContext/GLSL/glsl_CombinerProgramUniformFactoryCommon.h"
#include "ob_glsl_opt.h"

static bool ob_opt_on(char what) {
#ifndef __SWITCH__
    static const char* e = getenv("OB_NOOPT"); return !(e && (strchr(e, what) || strchr(e, '*')));   // 시험용: t 텍스처, b 섞기, w 되감기, f 채우기, o 불투명
#else
    (void)what; return true;
#endif
}
bool ob_opt_enabled(char what) { return ob_opt_on(what); }

// ---- 텍스처를 그래픽 칩 기능으로 읽을 수 있는지 ----
static int axis(u32 size, u32 mask, u32 mirror, u32 clamp, s32 c) {   // 0 안 됨, 1 끝 고정, 2 반복, 3 반사
    const bool en = mask == 0 || clamp != 0;
    if (size == 0 || (en && c < 0)) return 0;
    if (mask != 0 && size == (1u << mask)) return mirror ? 3 : 2;
    if (en && u32(c) < size && (mask == 0 || u32(c) < (1u << mask))) return 1;
    return 0;
}
bool ob_tex_modes(const CachedTexture* t, const gDPTile* tile, int m[2]) {
    m[0] = m[1] = 0;
    if (!t || !tile || !ob_opt_on('t') || gDP.otherMode.cycleType >= G_CYC_COPY || t->frameBufferTexture != CachedTexture::fbNone || tile->textureMode != TEXTUREMODE_NORMAL || t->bHDTexture || t->max_level != 0
        || t->hdRatioS != 1.0f || t->hdRatioT != 1.0f || t->offsetS != 0.0f || t->offsetT != 0.0f || config.texture.anisotropy > 1 || config.video.multisampling != 0 || config.texture.bilinearMode == BILINEAR_3POINT) return false;
    m[0] = axis(t->width, tile->masks, tile->mirrors, tile->clamps, s32(tile->lrs) - s32(tile->uls)); m[1] = axis(t->height, tile->maskt, tile->mirrort, tile->clampt, s32(tile->lrt) - s32(tile->ult));
    return m[0] && m[1];
}
void ob_tex_params(u32 t, const CachedTexture* tex, graphics::Context::TexParameters& p) {
    using namespace graphics; int m[2]; if (!ob_tex_modes(tex, gSP.textureTile[t], m)) return;
    auto w = [](int k) { return k == 1 ? textureParameters::WRAP_CLAMP_TO_EDGE : k == 2 ? textureParameters::WRAP_REPEAT : textureParameters::WRAP_MIRRORED_REPEAT; };
    p.minFilter = p.magFilter = textureParameters::FILTER_LINEAR; p.wrapS = w(m[0]); p.wrapT = w(m[1]);
}

// ---- 섞기 상수 ----
using namespace glsl;
namespace {
void put(fv4Uniform& u, float a, float b, float c, float d, bool f) { float v[4] = {a, b, c, d}; u.set(v, f); }
class UObFast : public UniformGroup {
public:
    UObFast(GLuint _program, bool t0, bool t1) {
        use[0] = t0; use[1] = t1;
        LocateUniform(uObTex[0]); LocateUniform(uObTex[1]); LocateUniform(uObLim[0]); LocateUniform(uObLim[1]);
        LocateUniform(uObP1); LocateUniform(uObM1); LocateUniform(uObA1); LocateUniform(uObF1); LocateUniform(uObP2); LocateUniform(uObM2); LocateUniform(uObA2); LocateUniform(uObF2); LocateUniform(uObCvg);
    }
    static void mux(fv4Uniform& P, fv4Uniform& M, fv4Uniform& A, fv4Uniform& F, u32 m1a, u32 m1b, u32 m2a, u32 m2b, bool force, bool f) {
        auto color = [&](fv4Uniform& u, u32 k) { const auto& c = k == 2 ? gDP.blendColor : gDP.fogColor; const bool s = k >= 2; put(u, s ? c.r : 0.0f, s ? c.g : 0.0f, s ? c.b : 0.0f, k == 0 ? 1.0f : 0.0f, f); };
        color(P, m1a); color(M, force ? m2a : 1);
        if (!force) { m1b = 4; m2b = 3; }
        put(A, m1b == 0 ? 1.0f : 0.0f, m1b == 2 ? 1.0f : 0.0f, m1b == 1 ? gDP.fogColor.a : m1b == 4 ? 1.0f : 0.0f, m2b == 0 ? -1.0f : 0.0f, f);
        put(F, m1a == 1 ? 1.0f : 0.0f, force && m2a == 1 ? 1.0f : 0.0f, m2b == 3 ? 0.0f : 1.0f, 0.0f, f);
    }
    void update(bool f) override {
        const auto& o = gDP.otherMode; const bool one = o.cycleType == G_CYC_1CYCLE, texrect = dwnd().getDrawer().isTexrectDrawerMode();
        if (o.cycleType <= G_CYC_2CYCLE) {
            const bool noblend = !one && (!graphics::Context::DualSourceBlending || texrect) && ((o.l >> 16) == 0x0040 || (o.l >> 16) == 0x0050);
            mux(uObP1, uObM1, uObA1, uObF1, o.c1_m1a, o.c1_m1b, o.c1_m2a, o.c1_m2b, one ? o.forceBlender != 0 : !noblend, f);
            if (!one) mux(uObP2, uObM2, uObA2, uObF2, o.c2_m1a, o.c2_m1b, o.c2_m2a, o.c2_m2b, o.forceBlender != 0 && !noblend, f);
            if (texrect) put(uObCvg, 0.0f, 0.0f, 0.0f, 1.0f, f);
            else { const u32 d = o.cvgDest; put(uObCvg, d <= 1 ? 1.0f : 0.0f, d == 2 ? 1.0f : 0.0f, d == 0 ? (o.forceBlender ? 1.0f : 0.0f) : d == 2 ? 0.0f : 1.0f, 0.0f, f); }
        }
        for (u32 t = 0; t < 2; t++) if (use[t]) {
            const CachedTexture* c = textureCache().current[t]; const gDPTile* p = gSP.textureTile[t]; int m[2];
            if (!ob_tex_modes(c, p, m)) { put(uObTex[t], 0.0f, 0.0f, 0.0f, 0.0f, f); continue; }
            const float iw = 1.0f / c->width, ih = 1.0f / c->height;
            put(uObTex[t], iw, ih, o.textureFilter == G_TF_POINT ? 1.0f : 0.0f, 0.0f, f);
            const bool cs = p->masks == 0 || p->clamps, ct = p->maskt == 0 || p->clampt;
            put(uObLim[t], cs ? 0.0f : -4096.0f, ct ? 0.0f : -4096.0f, cs ? float(s32(p->lrs) - s32(p->uls)) : 4096.0f, ct ? float(s32(p->lrt) - s32(p->ult)) : 4096.0f, f);
        }
    }
private:
    bool use[2]; fv4Uniform uObTex[2], uObLim[2], uObP1, uObM1, uObA1, uObF1, uObP2, uObM2, uObA2, uObF2, uObCvg;
};
}
void ob_add_uniforms(GLuint program, UniformGroups& g, bool t0, bool t1) { g.emplace_back(new UObFast(program, t0, t1)); }

// ---- 셰이더 글 고치기 ----
static bool rep(std::string& s, const std::string& a, const std::string& b) { size_t i = s.find(a); if (i == s.npos) return false; s.replace(i, a.size(), b); return true; }
static bool in01(const std::string& t, bool combined) {   // 0~1을 벗어날 수 없는 입력인가
    static const char* ok[] = {"readtex0.rgb","readtex1.rgb","readtex0.a","readtex1.a","vec3(readtex0.a)","vec3(readtex1.a)","uPrimColor.rgb","uPrimColor.a","vec3(uPrimColor.a)","uEnvColor.rgb","uEnvColor.a","vec3(uEnvColor.a)","vec_color.rgb","vec_color.a","vec3(vec_color.a)","uPrimLod","vec3(uPrimLod)","vec3(1.0)","vec3(0.0)","vec3(0.5)","1.0","0.0","0.5"};
    for (auto* o : ok) if (t == o) return true;
    return combined && (t == "combined_color.rgb" || t == "combined_color.a" || t == "vec3(combined_color.a)");
}
static std::string trim(std::string t) { while (!t.empty() && isspace((unsigned char)t.back())) t.pop_back(); size_t i = 0; while (i < t.size() && isspace((unsigned char)t[i])) i++; return t.substr(i); }
static bool expr01(const std::string& s, const char* var, bool combined) {   // "var = 식;" 의 식이 0~1 안인가: a, (a), (a)*b, mix(a,b,c)
    const std::string k = std::string("  ") + var + " = "; size_t i = s.find(k); if (i == s.npos) return false; size_t e = s.find(";\n", i); std::string x = trim(s.substr(i + k.size(), e - i - k.size()));
    if (x == "alpha1" || x == "color1") return combined;
    if (x.compare(0, 4, "mix(") == 0 && x.back() == ')') { x = x.substr(4, x.size() - 5); int d = 0; size_t b = 0; for (size_t n = 0; n <= x.size(); n++) { if (n == x.size() || (x[n] == ',' && !d)) { if (!in01(trim(x.substr(b, n - b)), combined)) return false; b = n + 1; } else d += (x[n] == '(') - (x[n] == ')'); } return true; }
    if (in01(x, combined)) return true;
    if (x[0] != '(') return false;
    int d = 0; size_t n = 0; for (; n < x.size(); n++) { d += (x[n] == '(') - (x[n] == ')'); if (!d) break; }
    if (n >= x.size() || !in01(trim(x.substr(1, n - 1)), combined)) return false; std::string r = trim(x.substr(n + 1));
    return r.empty() || (r[0] == '*' && in01(trim(r.substr(1)), combined));
}
void ob_opt_fragment(std::string& s, unsigned cycle) {
#ifndef __SWITCH__
    static int n; const char* dir = getenv("OB_DUMPSH"); if (dir) { char b[300]; snprintf(b, 300, "%s/%03d_a.frag", dir, n); if (FILE* f = fopen(b, "wb")) { fwrite(s.data(), 1, s.size(), f); fclose(f); } }
#endif
    std::string decl;
    if (cycle <= G_CYC_2CYCLE) {
        if (ob_opt_on('w')) {
            const bool c1 = expr01(s, "color1", false), a1 = expr01(s, "alpha1", false); bool c = c1, a = a1;
            if (c1 && a1) { rep(s, "  color1 = WRAP(color1", "  //"); rep(s, "  alpha1 = WRAP(alpha1", "  //"); rep(s, " color1 = WRAP(color1", " //"); }
            if (cycle == G_CYC_2CYCLE) { c = expr01(s, "color2", c1 && a1); a = expr01(s, "alpha2", c1 && a1); }
            if (c && a) rep(s, "wrappedColor = WRAP(cmbRes, -0.51, 1.51);", "wrappedColor = cmbRes;");
        }
        const char* tail = "} else fragColor.a = clampedColor.a;"; size_t b = s.find("  srcColor1 = vec4(0.0);"), e = s.find(tail);
        if (ob_opt_on('b') && b != s.npos && e != s.npos && s.find("#define LAST_FRAG_COLOR vec4(0.0)") != s.npos) {
            std::string t =
                "  muxa = dot(vec3(clampedColor.a, shadeColor.a, 1.0), uObA1.xyz); muxb = uObA1.w * muxa + uObF1.z;\n"
                "  lowp vec3 obc = clamp((uObP1.w * clampedColor.rgb + uObP1.rgb) * muxa + (uObM1.w * clampedColor.rgb + uObM1.rgb) * muxb, 0.0, 1.0);\n"
                "  lowp float obd = uObF1.x * muxa + uObF1.y * muxb;\n";
            if (cycle == G_CYC_2CYCLE) t +=
                "  muxa = dot(vec3(clampedColor.a, shadeColor.a, 1.0), uObA2.xyz); muxb = uObA2.w * muxa + uObF2.z;\n"
                "  obd = (uObP2.w * obd + uObF2.x) * muxa + (uObM2.w * obd + uObF2.y) * muxb;\n"
                "  obc = clamp((uObP2.w * obc + uObP2.rgb) * muxa + (uObM2.w * obc + uObM2.rgb) * muxb, 0.0, 1.0);\n";
            t += "  fragColor = vec4(obc, uObCvg.x * cvg + uObCvg.y + uObCvg.w * clampedColor.a);\n  fragColor1 = vec4(vec3(obd), uObCvg.z);\n";
            s.replace(b, e + strlen(tail) - b, t); decl += "uniform lowp vec4 uObP1, uObM1, uObA1, uObF1, uObP2, uObM2, uObA2, uObF2, uObCvg;\n";
        }
        if (ob_opt_on('t')) {
            rep(s, "else if (uMaxAnisotropy > 1) TEX_FILTER_ANISO(name, tex, coord, tscale, engine)", ""); bool any = false;
            for (int t = 0; t < 2; t++) {
                const std::string n = std::to_string(t), en = "textureEngine" + n + "(mTexCoord, tcData" + n + ");", rd = "READ_TEX(readtex" + n + ", uTex" + n + ", tcData" + n + ", mTexCoord,";
                size_t i = s.find(rd), q = s.find(en); if (i == s.npos || q == s.npos || q > i) continue; int d = 0; size_t j = i; for (; j < s.size(); j++) { d += (s[j] == '(') - (s[j] == ')'); if (s[j] == ')' && !d) break; }
                s.insert(j + 1, "; }"); s.insert(i, "if (uObTex[" + n + "].x != 0.0) readtex" + n + " = obTex(uTex" + n + ", mTexCoord, uShiftScale[" + n + "], uTexOffset[" + n + "], uObTex[" + n + "], uObLim[" + n + "]); else { " + en + " "); s.erase(q, en.size()); any = true;
            }
            if (any) decl += "uniform highp vec4 uObTex[2], uObLim[2];\n"
                "lowp vec4 obTex(sampler2D t, highp vec2 c, highp vec2 sc, highp vec2 of, highp vec4 k, highp vec4 lim) {\n"
                "  highp vec2 u = c * sc - of; u = u - 2048.0 * floor(u * (1.0 / 2048.0) + 0.5);\n"
                "  if (k.z != 0.0) u = floor(u);\n"
                "  return textureLod(t, (clamp(u, lim.xy, lim.zw) + 0.5) * k.xy, 0.0);\n}\n";
        }
    }
    if (!decl.empty()) { size_t i = s.find("void main()"); s.insert(i, decl); }
#ifndef __SWITCH__
    if (dir) { char b[300]; snprintf(b, 300, "%s/%03d_b.frag", dir, n++); if (FILE* f = fopen(b, "wb")) { fwrite(s.data(), 1, s.size(), f); fclose(f); } }
#endif
}

// ---- 섞기가 필요 없는 불투명 그리기 ----
bool ob_opaque() {   // 화면에 이미 있는 색이 결과에 전혀 들어가지 않으면 참
    if (!ob_opt_on('o')) return false; const auto& o = gDP.otherMode; const bool force = o.forceBlender != 0; bool d;
    auto cyc = [](bool in, u32 m1a, u32 m1b, u32 m2a, u32 m2b, bool f) { const bool p = m1a == 1 || (m1a == 0 && in), m = m2a == 1 || (m2a == 0 && in); return f ? (p && m1b != 3) || (m && m2b != 3) : p; };
    if (o.cycleType == G_CYC_1CYCLE) { if (force && o.c1_m2b == 1) return false; d = cyc(false, o.c1_m1a, o.c1_m1b, o.c1_m2a, o.c1_m2b, force); }
    else { if (force && (o.c1_m2b == 1 || o.c2_m2b == 1)) return false; d = cyc(cyc(false, o.c1_m1a, o.c1_m1b, o.c1_m2a, o.c1_m2b, true), o.c2_m1a, o.c2_m1b, o.c2_m2a, o.c2_m2b, force); }
    if (d) return false;
    return o.cvgDest == 2 || (o.cvgDest == 0 && !force) || (o.cvgDest <= 1 && o.cvgXAlpha == 0);
}
