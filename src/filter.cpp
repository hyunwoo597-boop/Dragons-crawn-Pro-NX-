// 사용자가 넣은 레트로아크용 화면 필터(.glsl, 한 단계짜리)를 돌린다. 필터 자체는 이 저장소에 없고, 제작기가 NSP에 넣거나 SD카드의 switch/ob64kr/filter.glsl 에서 읽는다.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "plat.hpp"
#include "video.hpp"
#include "game.hpp"
#include "gl_keep.hpp"
double ob_now();
struct FilterSlot { char mark[16]; unsigned cap, len; char text[32768]; };
extern "C" volatile FilterSlot ob_filter_slot;
struct Param { std::string name; float value; };
struct FilterText { std::string body; std::vector<Param> param; bool fast = false; };

static std::string load() {
    for (const std::string& p : {plat_dir() + "/filter.glsl", std::string("sdmc:/switch/") + game.folder + "/filter.glsl"}) if (FILE* f = fopen(p.c_str(), "rb")) { std::string s(65536, 0); s.resize(fread(&s[0], 1, s.size(), f)); fclose(f); if (!s.empty()) { printf("[화면] 필터 파일 %s (%zu바이트)\n", p.c_str(), s.size()); return s; } }
    const unsigned n = ob_filter_slot.len; std::string s; if (n && n <= sizeof ob_filter_slot.text) { s.resize(n); for (unsigned i = 0; i < n; i++) s[i] = ob_filter_slot.text[i]; printf("[화면] 들어 있는 필터 (%u바이트)\n", n); } return s;
}
// 5x5 가우스 번짐(blur 함수)을 쓰는 필터는 한 점에 수백 번씩 읽어 스위치에서 너무 무겁다. 같은 번짐을 미리 세 단계(퍼짐 1.2, 2.25, 7)로 만들어 두고 거기서 읽게 바꾼다
static const char* FAST = R"(
uniform sampler2D ob_b0, ob_b1, ob_b2;
vec3 blur(sampler2D tex, vec2 tc, float offs) {
    float v = offs * offs; const float a = 1.44, b = 5.0625, c = 49.0;
    if (v <= 1.6) return texture(ob_b0, tc).rgb;
    if (v <= b) return mix(texture(ob_b0, tc).rgb, texture(ob_b1, tc).rgb, (v - a) / (b - a));
    return mix(texture(ob_b1, tc).rgb, texture(ob_b2, tc).rgb, min((v - b) / (c - b), 1.0));
}
)";
static const FilterText& text() {
    static const FilterText T = [] {
        FilterText t; const std::string s = load(); size_t i = 0;
        while (i < s.size()) {   // 줄마다: 설정값 줄은 기억하고 빼고, 버전 줄도 뺀다 (앞에 새로 붙인다)
            size_t e = s.find('\n', i); if (e == std::string::npos) e = s.size(); std::string l = s.substr(i, e - i); i = e + 1; if (!l.empty() && l.back() == '\r') l.pop_back();
            char n[64]; float v; if (sscanf(l.c_str(), " #pragma parameter %63s \"%*[^\"]\" %f", n, &v) == 2) { t.param.push_back({n, v}); l.clear(); } else if (l.find("#version") != std::string::npos || l.find("#pragma parameter") != std::string::npos) l.clear();
            t.body += l; t.body += '\n';
        }
        const char* sig = "vec3 blur(sampler2D tex, vec2 tc, float offs)"; const size_t p = t.body.find(sig);
        if (p != std::string::npos && !getenv("OB_FILTER_SLOW")) { t.body.replace(p, strlen("vec3 blur("), "vec3 blur_full("); t.body.insert(p, FAST); t.fast = true; }
        return t;
    }();
    return T;
}
static bool g_bad;
bool ob_filter_have() { return !g_bad && !text().body.empty(); }

static const char* VS = "#version 330 core\nout vec2 uv; void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }";
static const char* COPY = "#version 330 core\nin vec2 uv; out vec4 c; uniform sampler2D pic; uniform float power; void main() { vec3 v = texture(pic, vec2(uv.x, 1.0 - uv.y)).rgb; c = vec4(power == 1.0 ? v : pow(v, vec3(power)), 1.0); }";
// 세 번만 읽는 번짐: 가운데와 양옆. 점과 점 사이를 읽어(선형 보간) 다섯 점 가우스와 같은 퍼짐을 낸다
static const char* BLUR = "#version 330 core\nin vec2 uv; out vec4 c; uniform sampler2D pic; uniform vec3 k; void main() { c = vec4(texture(pic, uv).rgb * k.z + (texture(pic, uv + k.xy).rgb + texture(pic, uv - k.xy).rgb) * (0.5 - 0.5 * k.z), 1.0); }";
// 단계마다 (양옆까지의 거리, 가운데 무게). 원본 필터의 번짐과 가장 가깝게 맞춘 값
static const float K[3][2] = {{1.375f, 0.405f}, {1.10f, 0.48f}, {2.00f, 0.40f}};

bool ob_filter_draw(bool wide) {   // 그렸으면 true
    if (!ob_filter_have()) return false;
    GlKeep keep; Gl& g = keep.g; const FilterText& T = text(); constexpr int U = GlKeep::UNIT; const int w = ob_width(), h = ob_height(), pw = wide ? w : h * 4 / 3, x0 = (w - pw) / 2;
    static GLuint prog, copy, blur, none, vao, vbo; static int tw, th; struct Pic { GLuint tex = 0, fbo = 0; int w = 0, h = 0; }; static Pic raw, src, lin, b0, t1, b1, t2, b2, t0;
    static GLint uCount, uSize[3], cPower, bK;
    if (!prog) {
        const double t = ob_now(); std::string why; const char* v[] = {"#version 330 core\n#define VERTEX\n#define PARAMETER_UNIFORM\n", T.body.c_str()}; const char* f[] = {"#version 330 core\n#define FRAGMENT\n#define PARAMETER_UNIFORM\n", T.body.c_str()};
        prog = g.program(v, 2, f, 2, why); if (prog) { copy = g.program(&VS, 1, &COPY, 1, why); blur = g.program(&VS, 1, &BLUR, 1, why); }
        if (!prog || !copy || !blur) { printf("[화면] 넣은 필터를 쓸 수 없음: %s\n", why.c_str()); g_bad = true; return false; }
        g.UseProgram(copy); g.Uniform1i(g.GetUniformLocation(copy, "pic"), U); cPower = g.GetUniformLocation(copy, "power"); g.UseProgram(blur); g.Uniform1i(g.GetUniformLocation(blur, "pic"), U); bK = g.GetUniformLocation(blur, "k");
        g.UseProgram(prog); auto loc = [&](const char* n) { return g.GetUniformLocation(prog, n); }; g.Uniform1i(loc("Texture"), U); g.Uniform1i(loc("ob_b0"), U + 1); g.Uniform1i(loc("ob_b1"), U + 2); g.Uniform1i(loc("ob_b2"), U + 3); g.Uniform1i(loc("FrameDirection"), 1); uCount = loc("FrameCount"); uSize[0] = loc("OutputSize"); uSize[1] = loc("TextureSize"); uSize[2] = loc("InputSize");
        for (auto& p : T.param) g.Uniform1f(loc(p.name.c_str()), p.value); const float m[16] = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, -1, 0, -1, -1, 0, 1}; g.UniformMatrix4fv(loc("MVPMatrix"), 1, 0, m);
        static const float q[4][12] = {{0, 0, 0, 1, 0, 1, 0, 0, 1, 1, 1, 1}, {1, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1}, {0, 1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1}, {1, 1, 0, 1, 1, 0, 0, 0, 1, 1, 1, 1}};   // 자리, 그림 좌표(위가 0), 색
        g.GenVertexArrays(1, &none); g.GenVertexArrays(1, &vao); g.BindVertexArray(vao); g.GenBuffers(1, &vbo); g.BindBuffer(GL_ARRAY_BUFFER, vbo); g.BufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STATIC_DRAW); for (GLuint i = 0; i < 3; i++) { g.EnableVertexAttribArray(i); g.VertexAttribPointer(i, 4, GL_FLOAT, 0, 48, (void*)(size_t)(i * 16)); }
        printf("[화면] 넣은 필터 준비 %.0fms%s\n", (ob_now() - t) * 1000, T.fast ? " (번짐은 미리 계산)" : "");
    }
    auto make = [&](Pic& p, GLenum format, int pw, int ph, GLenum filter) { static_assert(sizeof(GLuint) == 4); if (p.w == pw && p.h == ph) return; if (p.tex) { static auto del = (PFNGLDELETETEXTURESPROC)ob_gl_proc("glDeleteTextures"); del(1, &p.tex); } p.w = pw; p.h = ph; p.tex = g.texture(U, format, pw, ph, filter, GL_CLAMP_TO_BORDER); if (!p.fbo) g.GenFramebuffers(1, &p.fbo); g.BindFramebuffer(GL_FRAMEBUFFER, p.fbo); g.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p.tex, 0); if (g.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { printf("[화면] 필터용 화면 버퍼 실패 %dx%d\n", pw, ph); g_bad = true; } };
    if (tw != pw || th != h) { tw = pw; th = h; make(raw, GL_RGBA8, pw, h, GL_NEAREST); make(src, GL_RGBA8, pw, h, GL_NEAREST); if (T.fast) { const int a = pw / 2, b = h / 2, c = pw / 4, d = h / 4; static constexpr GLenum F = GL_SRGB8_ALPHA8; make(lin, F, pw, h, GL_LINEAR); make(t0, F, pw, h, GL_LINEAR); make(b0, F, pw, h, GL_LINEAR); make(t1, F, a, b, GL_LINEAR); make(b1, F, a, b, GL_LINEAR); make(t2, F, c, d, GL_LINEAR); make(b2, F, c, d, GL_LINEAR); } if (g_bad) return false; }
    auto bind = [&](int u, GLuint t) { g.ActiveTexture(GL_TEXTURE0 + u); g.BindTexture(GL_TEXTURE_2D, t); };
    auto pass = [&](GLuint from, const Pic& to) { bind(U, from); g.BindFramebuffer(GL_FRAMEBUFFER, to.fbo); g.Viewport(0, 0, to.w, to.h); g.DrawArrays(GL_TRIANGLES, 0, 3); };
    double t_begin = 0; if (static const bool t = getenv("OB_FILTER_TIME"); t) { ((PFNGLFINISHPROC)ob_gl_proc("glFinish"))(); t_begin = ob_now(); }   // 시험용 시간 재기
    g.BindFramebuffer(GL_FRAMEBUFFER, 0); bind(U, raw.tex); g.CopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, x0, 0, pw, h);
    g.BindVertexArray(none); g.UseProgram(copy);
    if (T.fast) {
        g.Enable(GL_FRAMEBUFFER_SRGB);      // 32비트에 담되 어두운 쪽도 곱게: 쓸 때 부호화, 읽을 때 풀기는 그래픽 칩이 거저 해 준다
        g.Uniform1f(cPower, 2.2f); pass(raw.tex, lin); g.UseProgram(blur); auto two = [&](GLuint from, Pic& tmp, Pic& to, const float* k) { g.Uniform3f(bK, k[0] / tmp.w, 0, k[1]); pass(from, tmp); g.Uniform3f(bK, 0, k[0] / to.h, k[1]); pass(tmp.tex, to); };
        two(lin.tex, t0, b0, K[0]); two(b0.tex, t1, b1, K[1]); two(b1.tex, t2, b2, K[2]); g.Disable(GL_FRAMEBUFFER_SRGB);
    } else { g.Uniform1f(cPower, 1.f); pass(raw.tex, src); }
    g.BindFramebuffer(GL_FRAMEBUFFER, 0); g.Viewport(x0, 0, pw, h); g.UseProgram(prog); bind(U, T.fast ? raw.tex : src.tex); if (T.fast) { bind(U + 1, b0.tex); bind(U + 2, b1.tex); bind(U + 3, b2.tex); }
    static const bool still = getenv("OB_FILTER_STILL"); g.Uniform1i(uCount, still ? 100 : (int)std::fmod(ob_now() * 60, 216000)); for (GLint u : uSize) g.Uniform2f(u, pw, h);
    g.BindVertexArray(vao); g.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    if (static const bool t = getenv("OB_FILTER_TIME"); t) { static auto fin = (PFNGLFINISHPROC)ob_gl_proc("glFinish"); static double sum; static int n; fin(); sum += ob_now() - t_begin; if (++n % 30 == 0) printf("[화면] 필터 시간 %.1fms\n", sum / n * 1000); }
    return true;
}
