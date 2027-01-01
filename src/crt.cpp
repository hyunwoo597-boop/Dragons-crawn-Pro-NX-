// 브라운관(CRT) 화면 효과. 다 그린 화면을 내보내기 직전에 한 번 거친다. 이 프로젝트에서 새로 만든 필터다 (다른 필터의 코드를 쓰지 않았다).
// 원래 240줄에 맞춘 주사선, 살짝 볼록한 화면, 빛 번짐, 좌우 색 어긋남, 가장자리 어둡게
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>
#include "plat.hpp"
#include "video.hpp"
#include "writer.h"
#include "gl_keep.hpp"
double ob_now(); std::string game_option(const char* name);
bool ob_filter_have(); bool ob_filter_draw(bool wide);   // filter.cpp: 사용자가 넣은 필터
// 0 끔, 1 CRT, 2 CRT + 주사선 흐름, 3 사용자가 넣은 필터. 넣은 필터가 있으면 끔 -> 넣은 필터 -> CRT, 없으면 끔 -> CRT -> 흐름
static std::atomic<int> g_mode{-1};
static int mode() { int m = g_mode; if (m < 0) { m = 0; if (FILE* f = fopen((plat_dir() + "/crt.txt").c_str(), "r")) { const int c = fgetc(f); if (c >= '1' && c <= '3') m = c - '0'; fclose(f); } else if (game_option("fx") == "1") m = 3;      // 한 번도 바꾼 적이 없으면 제작기에서 고른 대로
    if (m == 3 && !ob_filter_have()) m = 1; g_mode = m; } return m; }
void ob_crt_next() {
    const int m = mode(), n = ob_filter_have() ? (m == 0 ? 3 : m == 3 ? 1 : 0) : (m + 1) % 3; g_mode = n; ob_write_later(plat_dir() + "/crt.txt", std::string(1, char('0' + n)) + "\n"); static const char* name[] = {"끔", "CRT", "CRT (주사선 흐름)", "넣은 필터"}; printf("[화면] 효과: %s\n", name[n]); }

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

static void own(bool wide, int m) {
    static GLuint prog, tex, vao; static int tw, th; static bool dead; static GLint uSize, uRoll; if (dead) return;
    GlKeep keep; Gl& g = keep.g; constexpr int U = GlKeep::UNIT; const int w = ob_width(), h = ob_height(), pw = wide ? w : h * 4 / 3, x0 = (w - pw) / 2;
    if (!prog) { const double t = ob_now(); std::string why; prog = g.program(&VS, 1, &FS, 1, why); if (!prog) { printf("[화면] CRT 효과를 쓸 수 없음: %s\n", why.c_str()); dead = true; return; } g.GenVertexArrays(1, &vao); uSize = g.GetUniformLocation(prog, "size"); uRoll = g.GetUniformLocation(prog, "roll"); g.UseProgram(prog); g.Uniform1i(g.GetUniformLocation(prog, "pic"), U); printf("[화면] CRT 효과 준비 %.0fms\n", (ob_now() - t) * 1000); }
    if (!tex) tex = g.texture(U, GL_RGBA8, tw = pw, th = h, GL_LINEAR, GL_CLAMP_TO_EDGE); g.ActiveTexture(GL_TEXTURE0 + U); g.BindTexture(GL_TEXTURE_2D, tex); if (tw != pw || th != h) g.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw = pw, th = h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    g.BindFramebuffer(GL_FRAMEBUFFER, 0); g.CopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, x0, 0, pw, h);
    g.Viewport(x0, 0, pw, h); g.UseProgram(prog); g.BindVertexArray(vao); g.Uniform2f(uSize, pw, h); g.Uniform1f(uRoll, m == 2 ? (float)std::fmod(ob_now() * 1.5, 1.0) : 0.f); g.DrawArrays(GL_TRIANGLES, 0, 3);
}
void ob_crt_draw(bool wide) { const int m = mode(); if (!m) return; if (m == 3 && ob_filter_draw(wide)) return; own(wide, m); }
