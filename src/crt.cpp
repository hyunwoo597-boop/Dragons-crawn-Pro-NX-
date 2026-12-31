// 브라운관(CRT) 화면 효과. 다 그린 화면을 내보내기 직전에 한 번 거친다. 이 프로젝트에서 새로 만든 필터다 (다른 필터의 코드를 쓰지 않았다).
// 원래 240줄에 맞춘 주사선, 살짝 볼록한 화면, 빛 번짐, 좌우 색 어긋남, 가장자리 어둡게. 0 끔, 1 켬, 2 켬 + 주사선이 천천히 흐름
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>
#include "plat.hpp"
#include "video.hpp"
#include "writer.h"
#include "GL/glcorearb.h"
double ob_now();
static std::atomic<int> g_mode{-1};
static int mode() { int m = g_mode; if (m < 0) { m = 0; if (FILE* f = fopen((plat_dir() + "/crt.txt").c_str(), "r")) { const int c = fgetc(f); if (c == '1' || c == '2') m = c - '0'; fclose(f); } g_mode = m; } return m; }
void ob_crt_next() { const int m = (mode() + 1) % 3; g_mode = m; ob_write_later(plat_dir() + "/crt.txt", std::string(1, char('0' + m)) + "\n"); printf("[화면] CRT 효과 %s\n", m == 0 ? "끔" : m == 1 ? "켬" : "켬 (주사선 흐름)"); }

static const char* VS = R"(#version 330 core
out vec2 uv; void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); })";
// 셰이더 안의 차례: 볼록한 유리 -> 붉은빛·푸른빛을 좌우로 조금 어긋나게 -> 밝은 곳 둘레의 번짐 -> 주사선(밝은 곳에서는 옅게) -> 세로 빨강·초록·파랑 점 -> 가장자리 -> 밝기 보정.
// one은 원래 화면의 한 점, at은 색을 빛의 세기로 바꿔 읽는다
static const char* FS = R"(#version 330 core
in vec2 uv; out vec4 color; uniform sampler2D pic; uniform vec2 size; uniform float roll;
vec3 at(vec2 p) { vec3 c = texture(pic, p).rgb; return c * c; }
void main() {
    vec2 c = uv * 2.0 - 1.0; c *= 1.0 + vec2(0.022, 0.030) * c.yx * c.yx; c *= 1.0 / 1.004;
    vec2 p = c * 0.5 + 0.5, px = 1.0 / size, one = vec2(size.y / 240.0) * px;
    float dx = 0.30 * one.x;
    vec3 s = vec3(at(p - vec2(dx, 0.0)).r, at(p).g, at(p + vec2(dx, 0.0)).b);
    s = s * 0.70 + (at(p + vec2(-0.55, 0.0) * one) + at(p + vec2(0.55, 0.0) * one)) * 0.15;
    vec2 g = 2.1 * one;
    vec3 b = at(p + vec2(g.x, 0.0)) + at(p - vec2(g.x, 0.0)) + at(p + vec2(0.0, g.y)) + at(p - vec2(0.0, g.y))
           + 0.7 * (at(p + g) + at(p - g) + at(p + vec2(g.x, -g.y)) + at(p + vec2(-g.x, g.y))); b /= 6.8;
    vec3 l = s * 0.86 + b * 0.22;
    float w = 0.5 + 0.5 * cos(6.2831853 * (p.y * 240.0 + 0.5 + roll)), y = dot(l, vec3(0.3, 0.6, 0.1));
    l *= 1.0 - mix(0.52, 0.24, sqrt(clamp(y, 0.0, 1.0))) * w;
    float m = mod(gl_FragCoord.x, 3.0); l *= mix(vec3(0.90), vec3(1.16), vec3(m < 1.0, m >= 1.0 && m < 2.0, m >= 2.0));
    vec2 e = p * (1.0 - p); l *= 0.62 + 0.38 * pow(clamp(18.0 * e.x * e.y, 0.0, 1.0), 0.35);
    l *= vec3(1.36, 1.42, 1.34);
    vec2 d = min(p, 1.0 - p) * size; l *= clamp(min(d.x, d.y) * 0.5 + 0.5, 0.0, 1.0);
    l = l / (1.0 + 0.10 * l * l); color = vec4(sqrt(clamp(l, 0.0, 1.0)), 1.0);
})";

#define GLF(T, n) static T n = (T)ob_gl_proc("gl" #n)
void ob_crt_draw(bool wide) {
    const int m = mode(); if (!m) return;
    GLF(PFNGLCREATESHADERPROC, CreateShader); GLF(PFNGLSHADERSOURCEPROC, ShaderSource); GLF(PFNGLCOMPILESHADERPROC, CompileShader); GLF(PFNGLCREATEPROGRAMPROC, CreateProgram); GLF(PFNGLATTACHSHADERPROC, AttachShader); GLF(PFNGLLINKPROGRAMPROC, LinkProgram);
    GLF(PFNGLGETPROGRAMIVPROC, GetProgramiv); GLF(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog); GLF(PFNGLDELETESHADERPROC, DeleteShader); GLF(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation); GLF(PFNGLUNIFORM1IPROC, Uniform1i); GLF(PFNGLUNIFORM1FPROC, Uniform1f); GLF(PFNGLUNIFORM2FPROC, Uniform2f);
    GLF(PFNGLUSEPROGRAMPROC, UseProgram); GLF(PFNGLGENTEXTURESPROC, GenTextures); GLF(PFNGLBINDTEXTUREPROC, BindTexture); GLF(PFNGLACTIVETEXTUREPROC, ActiveTexture); GLF(PFNGLTEXIMAGE2DPROC, TexImage2D); GLF(PFNGLTEXPARAMETERIPROC, TexParameteri); GLF(PFNGLCOPYTEXSUBIMAGE2DPROC, CopyTexSubImage2D);
    GLF(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays); GLF(PFNGLBINDVERTEXARRAYPROC, BindVertexArray); GLF(PFNGLBINDSAMPLERPROC, BindSampler); GLF(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer); GLF(PFNGLVIEWPORTPROC, Viewport); GLF(PFNGLDRAWARRAYSPROC, DrawArrays);
    GLF(PFNGLENABLEPROC, Enable); GLF(PFNGLDISABLEPROC, Disable); GLF(PFNGLISENABLEDPROC, IsEnabled); GLF(PFNGLGETINTEGERVPROC, GetIntegerv); GLF(PFNGLGETBOOLEANVPROC, GetBooleanv); GLF(PFNGLCOLORMASKPROC, ColorMask);
    static GLuint prog, tex, vao; static int tw, th; static bool dead; static GLint uSize, uRoll; if (dead) return;
    constexpr int UNIT = 15; const int w = ob_width(), h = ob_height(), pw = wide ? w : h * 4 / 3, x0 = (w - pw) / 2;
    // GLideN64는 제가 켜 둔 값을 기억하고 있으므로 바꾼 것은 모두 되돌린다
    static const GLenum caps[] = {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST}; GLboolean on[5], mask[4]; GLint op, ou, ot, os, ov, ord, odr, vp[4];
    for (int i = 0; i < 5; i++) if ((on[i] = IsEnabled(caps[i]))) Disable(caps[i]);
    GetIntegerv(GL_CURRENT_PROGRAM, &op); GetIntegerv(GL_ACTIVE_TEXTURE, &ou); GetIntegerv(GL_VERTEX_ARRAY_BINDING, &ov); GetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &ord); GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &odr); GetIntegerv(GL_VIEWPORT, vp); GetBooleanv(GL_COLOR_WRITEMASK, mask);
    ActiveTexture(GL_TEXTURE0 + UNIT); GetIntegerv(GL_TEXTURE_BINDING_2D, &ot); GetIntegerv(GL_SAMPLER_BINDING, &os);
    if (!prog) {
        const double t = ob_now(); GLuint s[2] = {CreateShader(GL_VERTEX_SHADER), CreateShader(GL_FRAGMENT_SHADER)}; prog = CreateProgram(); const char* src[2] = {VS, FS}; for (int i = 0; i < 2; i++) { ShaderSource(s[i], 1, &src[i], nullptr); CompileShader(s[i]); AttachShader(prog, s[i]); } LinkProgram(prog);
        GLint ok = 0; GetProgramiv(prog, GL_LINK_STATUS, &ok); if (!ok) { char e[600] = ""; GetProgramInfoLog(prog, sizeof e, nullptr, e); printf("[화면] CRT 효과를 쓸 수 없음: %s\n", e); dead = true; }
        for (GLuint q : s) DeleteShader(q); GenTextures(1, &tex); GenVertexArrays(1, &vao); uSize = GetUniformLocation(prog, "size"); uRoll = GetUniformLocation(prog, "roll"); if (ok) { UseProgram(prog); Uniform1i(GetUniformLocation(prog, "pic"), UNIT); printf("[화면] CRT 효과 준비 %.0fms\n", (ob_now() - t) * 1000); }
    }
    if (!dead) {
        BindTexture(GL_TEXTURE_2D, tex); if (os) BindSampler(UNIT, 0); BindFramebuffer(GL_FRAMEBUFFER, 0);
        if (tw != pw || th != h) { TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw = pw, th = h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); for (GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) TexParameteri(GL_TEXTURE_2D, f, GL_LINEAR); for (GLenum f : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) TexParameteri(GL_TEXTURE_2D, f, GL_CLAMP_TO_EDGE); }
        CopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, x0, 0, pw, h);
        ColorMask(1, 1, 1, 1); Viewport(x0, 0, pw, h); UseProgram(prog); BindVertexArray(vao); Uniform2f(uSize, pw, h); Uniform1f(uRoll, m == 2 ? (float)std::fmod(ob_now() * 1.5, 1.0) : 0.f); DrawArrays(GL_TRIANGLES, 0, 3);
    }
    BindTexture(GL_TEXTURE_2D, ot); if (os) BindSampler(UNIT, os); ActiveTexture(ou); UseProgram(op); BindVertexArray(ov); BindFramebuffer(GL_READ_FRAMEBUFFER, ord); BindFramebuffer(GL_DRAW_FRAMEBUFFER, odr); Viewport(vp[0], vp[1], vp[2], vp[3]); ColorMask(mask[0], mask[1], mask[2], mask[3]);
    for (int i = 0; i < 5; i++) if (on[i]) Enable(caps[i]);
}
