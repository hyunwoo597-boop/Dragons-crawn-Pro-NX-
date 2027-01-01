// 화면을 내보내기 직전에 그리는 효과들이 함께 쓰는 것: GL 함수와, 바꾼 값 되돌리기 (GLideN64는 제가 켜 둔 값을 기억하고 있다)
#pragma once
#include "GL/glcorearb.h"
void* ob_gl_proc(const char*);
struct Gl {
#define F(T, n) T n = (T)ob_gl_proc("gl" #n)
    F(PFNGLCREATESHADERPROC, CreateShader); F(PFNGLSHADERSOURCEPROC, ShaderSource); F(PFNGLCOMPILESHADERPROC, CompileShader); F(PFNGLGETSHADERIVPROC, GetShaderiv); F(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog); F(PFNGLDELETESHADERPROC, DeleteShader);
    F(PFNGLCREATEPROGRAMPROC, CreateProgram); F(PFNGLATTACHSHADERPROC, AttachShader); F(PFNGLBINDATTRIBLOCATIONPROC, BindAttribLocation); F(PFNGLLINKPROGRAMPROC, LinkProgram); F(PFNGLGETPROGRAMIVPROC, GetProgramiv); F(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog); F(PFNGLDELETEPROGRAMPROC, DeleteProgram); F(PFNGLUSEPROGRAMPROC, UseProgram);
    F(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation); F(PFNGLUNIFORM1IPROC, Uniform1i); F(PFNGLUNIFORM1FPROC, Uniform1f); F(PFNGLUNIFORM2FPROC, Uniform2f); F(PFNGLUNIFORM3FPROC, Uniform3f); F(PFNGLUNIFORMMATRIX4FVPROC, UniformMatrix4fv);
    F(PFNGLGENTEXTURESPROC, GenTextures); F(PFNGLBINDTEXTUREPROC, BindTexture); F(PFNGLACTIVETEXTUREPROC, ActiveTexture); F(PFNGLTEXIMAGE2DPROC, TexImage2D); F(PFNGLTEXPARAMETERIPROC, TexParameteri); F(PFNGLCOPYTEXSUBIMAGE2DPROC, CopyTexSubImage2D); F(PFNGLBINDSAMPLERPROC, BindSampler);
    F(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays); F(PFNGLBINDVERTEXARRAYPROC, BindVertexArray); F(PFNGLGENBUFFERSPROC, GenBuffers); F(PFNGLBINDBUFFERPROC, BindBuffer); F(PFNGLBUFFERDATAPROC, BufferData); F(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray); F(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer);
    F(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers); F(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer); F(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D); F(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus); F(PFNGLVIEWPORTPROC, Viewport); F(PFNGLDRAWARRAYSPROC, DrawArrays);
    F(PFNGLENABLEPROC, Enable); F(PFNGLDISABLEPROC, Disable); F(PFNGLISENABLEDPROC, IsEnabled); F(PFNGLGETINTEGERVPROC, GetIntegerv); F(PFNGLGETBOOLEANVPROC, GetBooleanv); F(PFNGLCOLORMASKPROC, ColorMask);
#undef F
    static Gl& get() { static Gl g; return g; }
    GLuint texture(int unit, GLenum format, int w, int h, GLenum filter, GLenum wrap) {
        GLuint t; GenTextures(1, &t); ActiveTexture(GL_TEXTURE0 + unit); BindTexture(GL_TEXTURE_2D, t); TexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter); TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter); TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap); TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap); return t;
    }
    GLuint program(const char* const* vs, int nv, const char* const* fs, int nf, std::string& why) {   // 실패하면 0과 까닭
        const GLuint p = CreateProgram(); GLuint s[2] = {CreateShader(GL_VERTEX_SHADER), CreateShader(GL_FRAGMENT_SHADER)}; GLint ok = 0; char e[600] = "";
        for (int i = 0; i < 2; i++) { ShaderSource(s[i], i ? nf : nv, i ? fs : vs, nullptr); CompileShader(s[i]); GetShaderiv(s[i], GL_COMPILE_STATUS, &ok); if (!ok) { GetShaderInfoLog(s[i], sizeof e, nullptr, e); why += e; } AttachShader(p, s[i]); }
        for (GLuint i = 0; i < 3; i++) BindAttribLocation(p, i, i == 0 ? "VertexCoord" : i == 1 ? "TexCoord" : "COLOR");
        LinkProgram(p); GetProgramiv(p, GL_LINK_STATUS, &ok); if (!ok && why.empty()) { GetProgramInfoLog(p, sizeof e, nullptr, e); why = e; } for (GLuint q : s) DeleteShader(q); if (ok) return p; DeleteProgram(p); return 0;
    }
};
struct GlKeep {   // 만들 때 기억하고 사라질 때 되돌린다. UNIT부터 N개의 텍스처 자리를 빌려 쓴다
    static constexpr int N = 4, UNIT = 12; Gl& g = Gl::get(); GLboolean on[6], mask[4]; GLint prog, unit, vao, buf, pbo, rd, dr, vp[4], tex[N], smp[N];
    static constexpr GLenum caps[6] = {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_FRAMEBUFFER_SRGB};
    GlKeep() {
        for (int i = 0; i < 6; i++) if ((on[i] = g.IsEnabled(caps[i]))) g.Disable(caps[i]);
        g.GetIntegerv(GL_CURRENT_PROGRAM, &prog); g.GetIntegerv(GL_ACTIVE_TEXTURE, &unit); g.GetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao); g.GetIntegerv(GL_ARRAY_BUFFER_BINDING, &buf); g.GetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &pbo); g.GetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rd); g.GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dr); g.GetIntegerv(GL_VIEWPORT, vp); g.GetBooleanv(GL_COLOR_WRITEMASK, mask);
        for (int i = 0; i < N; i++) { g.ActiveTexture(GL_TEXTURE0 + UNIT + i); g.GetIntegerv(GL_TEXTURE_BINDING_2D, &tex[i]); g.GetIntegerv(GL_SAMPLER_BINDING, &smp[i]); if (smp[i]) g.BindSampler(UNIT + i, 0); }
        if (pbo) g.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0); g.ColorMask(1, 1, 1, 1);
    }
    ~GlKeep() {
        for (int i = 0; i < N; i++) { g.ActiveTexture(GL_TEXTURE0 + UNIT + i); g.BindTexture(GL_TEXTURE_2D, tex[i]); if (smp[i]) g.BindSampler(UNIT + i, smp[i]); }
        g.ActiveTexture(unit); g.UseProgram(prog); g.BindVertexArray(vao); g.BindBuffer(GL_ARRAY_BUFFER, buf); if (pbo) g.BindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo); g.BindFramebuffer(GL_READ_FRAMEBUFFER, rd); g.BindFramebuffer(GL_DRAW_FRAMEBUFFER, dr);
        g.Viewport(vp[0], vp[1], vp[2], vp[3]); g.ColorMask(mask[0], mask[1], mask[2], mask[3]); for (int i = 0; i < 6; i++) if (on[i]) g.Enable(caps[i]);
    }
};
