// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "video_core/renderer_opengl/odin_resolution.h"
#include "video_core/renderer_opengl/odin_perf.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>
#include <cstdio>
#include <string>
#include <string_view>
#include <SDL3/SDL.h>

#include "core/libraries/videoout/buffer.h"
#include "dcp_graphics.h"
#include "dcp_overlay.h"
#include "dcp_present.h"
#include "dcp_renderer.h"
#include "dcp_settings.h"
#include "dcp_toggles.h"
#include "dcp_ultrawide_sides.h"
#include "sdl_window.h"
#include "video_core/amdgpu/liverpool.h"
#ifdef _WIN32
#include "video_core/renderer_opengl/gl_angle.h"
#endif
#include "video_core/renderer_opengl/gl_capabilities.h"
#include "video_core/renderer_opengl/gl_presenter.h"
#include "video_core/renderer_opengl/gl_rasterizer.h"

extern "C" void runtime_log_flush(void);
#ifdef __SWITCH__
#include <unistd.h>
extern "C" void nx_platform_trace(const char* format, ...);
extern "C" void runtime_file_stats(uint64_t* out_reads, uint64_t* out_bytes);
extern "C" void nx_platform_heap_info(uint64_t* heap_total, uint64_t* heap_free);
extern "C" int nx_platform_cpu_report_str(char* buf, size_t size);
extern "C" void nx_large_arena_stats(uint64_t* used_bytes, uint64_t* free_bytes, uint64_t* largest_free, int* nalloc, int* nfree);
#endif

#ifdef DCP_SWITCH_OPENGL_ONLY
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "../../../../installer/source/third_party/stb_image.h"
#include "video_core/renderer_opengl/intro_clip.h"
extern "C" {
void nx_platform_use_core(int core);
int nx_audio_clip_start(const int16_t* samples, size_t frames);
void nx_audio_clip_end(void);
const char* nx_platform_root(void);
extern const unsigned char dcp_splash_4[], dcp_splash_5[], dcp_splash_6[];
extern const unsigned int dcp_splash_size_4, dcp_splash_size_5, dcp_splash_size_6;
}
#endif

namespace OpenGL {
namespace {

#ifdef DCP_SWITCH_OPENGL_ONLY
/* Splash: an image of the player's own, shown from the moment the window exists until the game has drawn for a few
 * seconds. Looked for as splash.png / splash.jpg in the game's folder (sdmc:/switch/ps4nx/<title>/), then in
 * sdmc:/switch/ps4nx/, then in the romfs. */
constexpr auto SplashMinimum = std::chrono::seconds(4);
GLuint splash_texture = 0;
int splash_width = 0, splash_height = 0;
std::chrono::steady_clock::time_point splash_until{};

bool ReadWhole(const std::string& path, std::vector<u8>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    bool ok = size > 0 && size < 64 * 1024 * 1024;
    if (ok) {
        out.resize(size_t(size));
        ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    }
    std::fclose(f);
    return ok;
}

bool FileExists(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f) {
        std::fclose(f);
    }
    return f != nullptr;
}

/* The player's own clip, before the pictures: intro/intro.mjpg (and intro.wav) in the game's folder or in
 * sdmc:/switch/ps4nx/. The port brings none. `draw` shows splash_texture and swaps. */
template <typename Draw>
void PlayIntro(GlState& state, Draw&& draw) {
    const std::string root = nx_platform_root() ? nx_platform_root() : "sdmc:/switch/ps4nx";
    std::vector<u8> file, sound;
    std::string folder;
    for (const std::string& dir : {root, std::string("sdmc:/switch/ps4nx")}) {
        if (ReadWhole(dir + "/intro/intro.mjpg", file)) {
            folder = dir + "/intro";
            break;
        }
    }
    if (folder.empty()) return;
    const auto pictures = dcp::intro::SplitPictures(file);
    int w = 0, h = 0, channels = 0;
    if (pictures.empty() || !stbi_info_from_memory(file.data() + pictures[0].first, int(pictures[0].second), &w, &h, &channels) ||
        w <= 0 || h <= 0 || w > 1920 || h > 1080) {
        nx_platform_trace("Intro: %s/intro.mjpg could not be read (JPEG pictures up to 1920x1080)\n", folder.c_str());
        return;
    }
    std::vector<int16_t> samples;
    if (ReadWhole(folder + "/intro.wav", sound)) {
        samples = dcp::intro::WavSamples(sound);
        if (samples.empty()) nx_platform_trace("Intro: intro.wav is not 48 kHz stereo 16-bit, no sound\n");
    }
    gl::GenTextures(1, &splash_texture);
    state.BindForEdit(GL_TEXTURE_2D, splash_texture);
    gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    splash_width = w;
    splash_height = h;
    splash_until = std::chrono::steady_clock::time_point::max();
    unsigned shown = 0;
    {
        // The game waits meanwhile: cores 0, 1 and 3 are free for the pictures.
        dcp::intro::Decoder decoder(
            pictures.size(), 3,
            [&](size_t i) -> u8* {
                int pw = 0, ph = 0, pc = 0;
                u8* pixels = stbi_load_from_memory(file.data() + pictures[i].first, int(pictures[i].second), &pw, &ph, &pc, 4);
                if (pixels && (pw != w || ph != h)) {
                    stbi_image_free(pixels);
                    pixels = nullptr;
                }
                return pixels;
            },
            [](u8* pixels) { stbi_image_free(pixels); }, [](int k) { nx_platform_use_core(k == 2 ? 3 : k); });
        decoder.WaitAhead();
        const double length = std::max(double(pictures.size()) / dcp::intro::kFramesPerSecond, double(samples.size() / 2) / 48000.0);
        if (!samples.empty()) nx_audio_clip_start(samples.data(), samples.size() / 2);
        const auto start = std::chrono::steady_clock::now();
        while (true) {
            const double at = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            if (at >= length) break;
            if (u8* pixels = decoder.Take(size_t(at * dcp::intro::kFramesPerSecond))) {
                gl::PixelStorei(GL_UNPACK_ALIGNMENT, 4);
                gl::PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                state.BindForEdit(GL_TEXTURE_2D, splash_texture);
                gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
                stbi_image_free(pixels);
                draw();
                ++shown;
            } else {
                SDL_Delay(2);
            }
        }
    }
    if (!samples.empty()) nx_audio_clip_end();
    gl::DeleteTextures(1, &splash_texture);
    splash_texture = 0;
    state.Invalidate();
    nx_platform_trace("Intro: %s, %u of %zu pictures shown (%dx%d)%s\n", folder.c_str(), shown, pictures.size(), w, h,
                      samples.empty() ? "" : ", with sound");
}

struct SplashSource {
    std::string path;
    const u8* data = nullptr;
    unsigned int size = 0;
};

extern "C" int runtime_file_translate(const char* guest, char* out, size_t size);

/* SD overrides take priority. The RomFS set can be completed by art shipped with the runtime. PS4NX: another title
 * than Dragon's Crown Pro (Odin Sphere ...) shows no Dragon's Crown art: only a splash in its own folder, else the
 * game's own PS4 background picture (sce_sys/pic1.png, pic0.png). */
void LoadSplash(GlState& state) {
    const std::string root = nx_platform_root() ? nx_platform_root() : "sdmc:/switch/ps4nx";
    const bool dcp_title = (OdinPerf::DcpTitle()) != 0;
    std::vector<std::string> folders{root};
    if (dcp_title) {
        folders.push_back("sdmc:/switch/ps4nx");
        folders.push_back("romfs:");
    }
    const SplashSource bundled[] = {
        {"splash_4.jpg", dcp_splash_4, dcp_splash_size_4},
        {"splash_5.jpg", dcp_splash_5, dcp_splash_size_5},
        {"splash_6.jpg", dcp_splash_6, dcp_splash_size_6},
    };
    std::vector<SplashSource> found;
    for (const std::string& dir : folders) {
        for (int i = 0; i <= 8; ++i) {
            const size_t before = found.size();
            for (const char* ext : {"png", "jpg"}) {
                const std::string path =
                    i == 0 ? dir + "/splash." + ext : dir + "/splash_" + std::to_string(i) + "." + ext;
                if (FileExists(path)) {
                    found.push_back({path});
                }
            }
            if (dir == "romfs:" && i >= 4 && i <= 6 && found.size() == before) {
                found.push_back(bundled[i - 4]);
            }
        }
        if (!found.empty()) {
            break;
        }
    }
    if (found.empty() && !dcp_title) {
        for (const char* guest : {"/app0/sce_sys/pic1.png", "/app0/sce_sys/pic0.png"}) {
            char host[1024];
            if (runtime_file_translate(guest, host, sizeof host) == 0 && FileExists(host)) {
                found.push_back({host});
                break;
            }
        }
    }
    if (found.empty()) {
        return;
    }
    // In turn: the picture after the one shown last time (1, 2, ... 6, 1, ...), the first on the first start.
    const std::string last_path = root + "/user/splash_last.txt";
    size_t last = found.size();
    if (FILE* f = std::fopen(last_path.c_str(), "rb")) {
        unsigned value = 0;
        if (std::fscanf(f, "%u", &value) == 1) {
            last = value;
        }
        std::fclose(f);
    }
    const size_t first = last < found.size() ? (last + 1) % found.size() : 0;
    if (FILE* f = std::fopen(last_path.c_str(), "wb")) {
        std::fprintf(f, "%u\n", unsigned(first));
        std::fclose(f);
    }
    std::vector<u8> file;
    for (size_t n = 0; n < found.size(); ++n) {
        const auto& source = found[(first + n) % found.size()];
        const auto& path = source.path;
        if (!source.data && !ReadWhole(path, file)) {
            continue;
        }
        const auto* bytes = source.data ? source.data : file.data();
        const int size = source.data ? int(source.size) : int(file.size());
        int w = 0, h = 0, channels = 0;
        stbi_uc* pixels = stbi_load_from_memory(bytes, size, &w, &h, &channels, 4);
        if (!pixels || w <= 0 || h <= 0 || w > 4096 || h > 4096) {
            nx_platform_trace("Splash: %s could not be read (PNG or JPEG, up to 4096x4096)\n", path.c_str());
            stbi_image_free(pixels);
            continue;
        }
        gl::GenTextures(1, &splash_texture);
        state.BindForEdit(GL_TEXTURE_2D, splash_texture);
        gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        stbi_image_free(pixels);
        splash_width = w;
        splash_height = h;
        nx_platform_trace("Splash: %s (%dx%d, 1 of %zu)\n", path.c_str(), w, h, found.size());
        return;
    }
}

/* Draws the splash over whatever is in the back buffer; false once it is over. */
bool DrawSplash(GlState& state, GLuint program, GLuint vertex_array, GLuint sampler, int window_width,
                int window_height);
#endif

using PixelFormat = Libraries::VideoOut::PixelFormat;

constexpr u32 MaxPendingShows = 2;

constexpr const char* DesktopVersion = "#version 330 core\n";
constexpr const char* GlesVersion = "#version 300 es\nprecision highp float;\nprecision highp int;\n";

constexpr const char* FullscreenVertex = R"(
out vec2 uv;
uniform float flip_v;
void main() {
    vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    uv = vec2(corner.x, flip_v != 0.0 ? 1.0 - corner.y : corner.y);
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

// post_process.frag without HDR, which has no OpenGL path here.
constexpr const char* PrepareFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D source;
uniform float gamma;
uniform bool swap_red_blue;
uniform bool decode_input;
const float cutoff = 0.0031308, a = 1.055, b = 0.055, d = 12.92;
vec3 encode(vec3 rgb) {
    return mix(a * pow(rgb, vec3(1.0 / (2.4 + 1.0 - gamma))) - b, d * rgb / gamma,
               lessThan(rgb, vec3(cutoff)));
}
vec3 decode(vec3 rgb) {
    return mix(pow(max(rgb + b, 0.0) / a, vec3(2.4)), rgb / d, lessThan(rgb, vec3(d * cutoff)));
}
void main() {
    vec4 texel = texture(source, uv);
    if (swap_red_blue) texel = texel.bgra;
    if (decode_input) texel.rgb = decode(texel.rgb);
    color = vec4(encode(texel.rgb), 1.0);
}
)";

#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
// Odin KO boot notice only. Estimate a scanline from the empty margins.
// Reject one-sided edges and wide bands. Keep foreground above the estimated
// line, restoring clipped strokes from vertically adjacent pixels.
constexpr const char* OdinNoticeFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D source;
vec3 atRow(float x, float y) {
    return textureLod(source, vec2(x, y), 0.0).rgb;
}
float peak(vec3 c) { return max(c.r, max(c.g, c.b)); }
void main() {
    vec3 c = atRow(uv.x, uv.y);
    color = vec4(c, 1.0);
    if (abs(uv.y - 0.5) > 0.31) return;
    float dy = 5.0 / float(textureSize(source, 0).y);
    float l = 0.035, r = 0.965;
    vec3 left = atRow(l, uv.y), right = atRow(r, uv.y);
    if (peak(abs(left-right)) > 0.075 || peak(left) < 0.024) return;
    vec3 a = atRow(l, uv.y-dy), b = atRow(l, uv.y+dy);
    vec3 d = atRow(r, uv.y-dy), e = atRow(r, uv.y+dy);
    if (peak(max(max(a,b), max(d,e))) > 0.12) return;
    vec3 line = min(left-max(a,b), right-max(d,e));
    if (min(line.r, min(line.g, line.b)) < 0.018) return;
    if (peak(abs(atRow(0.075,uv.y)-left)) > 0.08 ||
        peak(abs(atRow(0.925,uv.y)-right)) > 0.08) return;
    vec3 nearLo = atRow(uv.x, uv.y - dy * 0.6);
    vec3 nearHi = atRow(uv.x, uv.y + dy * 0.6);
    vec3 floorColor = min(c, min(nearLo, nearHi));
    color.rgb = max(floorColor, c - line);
}
)";
#endif

constexpr const char* ShowFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D source;
void main() {
    color = vec4(texture(source, uv).rgb, 1.0);
}
)";

bool RunsOnGles() {
#ifdef DCP_SWITCH_OPENGL_ONLY
    const char* gl_mode = std::getenv("DCP_GL_MODE");
    return gl_mode && !std::strcmp(gl_mode, "gles");
#else
    return DcpRenderer::Active() == DcpRenderer::Backend::Direct3D11;
#endif
}

[[noreturn]] void Fatal(const std::string& message) {
    const std::string name = RunsOnGles() ? "Direct3D 11" : "OpenGL";
    std::printf("%s: %s\n", name.c_str(), message.c_str());
    std::fflush(stdout);
    runtime_log_flush();
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dragon's Crown Pro",
                             ("The " + name + " renderer could not start.\n\n" + message).c_str(),
                             nullptr);
    std::_Exit(1);
}

GLuint BuildProgram(const char* vertex_source, const char* fragment_source) {
    const auto compile = [](GLenum type, const char* body) {
        const GLuint shader = gl::CreateShader(type);
        const std::string text = std::string{RunsOnGles() ? GlesVersion : DesktopVersion} + body;
        const char* source = text.c_str();
        gl::ShaderSource(shader, 1, &source, nullptr);
        gl::CompileShader(shader);
        GLint compiled = GL_FALSE;
        gl::GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (!compiled) {
            std::array<GLchar, 1024> log{};
            gl::GetShaderInfoLog(shader, GLsizei(log.size()), nullptr, log.data());
            Fatal(std::string{"a presentation shader did not compile: "} + log.data());
        }
        return shader;
    };
    const GLuint vertex = compile(GL_VERTEX_SHADER, vertex_source);
    const GLuint fragment = compile(GL_FRAGMENT_SHADER, fragment_source);
    const GLuint program = gl::CreateProgram();
    gl::AttachShader(program, vertex);
    gl::AttachShader(program, fragment);
    gl::LinkProgram(program);
    gl::DeleteShader(vertex);
    gl::DeleteShader(fragment);
    GLint linked = GL_FALSE;
    gl::GetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        std::array<GLchar, 1024> log{};
        gl::GetProgramInfoLog(program, GLsizei(log.size()), nullptr, log.data());
        Fatal(std::string{"a presentation shader did not link: "} + log.data());
    }
    return program;
}

bool HasExtension(std::string_view name) {
    GLint count = 0;
    gl::GetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        const auto* extension = reinterpret_cast<const char*>(gl::GetStringi(GL_EXTENSIONS, GLuint(i)));
        if (extension && name == extension) {
            return true;
        }
    }
    return false;
}

const char* Text(GLenum name) {
    const auto* text = reinterpret_cast<const char*>(gl::GetString(name));
    return text ? text : "unknown";
}

bool DisplayStoresBlueFirst(PixelFormat format) {
    return format != PixelFormat::A8B8G8R8Srgb;
}

bool DisplayIsSrgb(PixelFormat format) {
    return format == PixelFormat::A8B8G8R8Srgb || format == PixelFormat::A8R8G8B8Srgb ||
           format == PixelFormat::A2R10G10B10Srgb;
}

SDL_Rect FitInside(u32 picture_width, u32 picture_height, int window_width, int window_height) {
    const float picture_aspect = float(picture_width) / float(picture_height);
    const float window_aspect = float(window_width) / float(window_height);
    int width = window_width, height = window_height;
    if (picture_aspect > window_aspect) {
        height = int(float(window_width) / picture_aspect);
    } else {
        width = int(float(window_height) * picture_aspect);
    }
    return {(window_width - width) / 2, (window_height - height) / 2, width, height};
}

Capabilities QueryGlesCapabilities() {
    Capabilities capabilities;
    capabilities.gles = true;
    gl::GetIntegerv(GL_MAJOR_VERSION, &capabilities.major);
    gl::GetIntegerv(GL_MINOR_VERSION, &capabilities.minor);
    capabilities.s3tc = HasExtension("GL_EXT_texture_compression_s3tc") ||
                        (HasExtension("GL_EXT_texture_compression_dxt1") &&
                         HasExtension("GL_ANGLE_texture_compression_dxt3") &&
                         HasExtension("GL_ANGLE_texture_compression_dxt5"));
    capabilities.s3tc_srgb = HasExtension("GL_EXT_texture_compression_s3tc_srgb");
    capabilities.rgtc = HasExtension("GL_EXT_texture_compression_rgtc");
    capabilities.bptc = HasExtension("GL_EXT_texture_compression_bptc");
    capabilities.norm16 = HasExtension("GL_EXT_texture_norm16");
    capabilities.anisotropy = HasExtension("GL_EXT_texture_filter_anisotropic");
    capabilities.depth_clamp = HasExtension("GL_EXT_depth_clamp");
#ifdef __SWITCH__
    // nx.ini NX_PERSISTENT_RING=0 keeps the per-draw mapped / client-memory rings.
    const char* persistent = std::getenv("DCP_NX_PERSISTENT_RING");
    capabilities.buffer_storage = gl::BufferStorage && HasExtension("GL_EXT_buffer_storage") &&
                                  !(persistent && !std::strcmp(persistent, "0"));
#endif
    capabilities.draw_buffers_blend =
        gl::Enablei && gl::Disablei && gl::ColorMaski && gl::BlendFuncSeparatei && gl::BlendEquationSeparatei;
    gl::GetIntegerv(GL_MAX_TEXTURE_SIZE, &capabilities.max_texture_size);
    return capabilities;
}

void LogGlesDevice(const Capabilities& capabilities) {
    std::printf("OpenGL ES: vendor %s, renderer %s, version %s, GLSL ES %s\n", Text(GL_VENDOR),
                Text(GL_RENDERER), Text(GL_VERSION), Text(GL_SHADING_LANGUAGE_VERSION));
#ifdef _WIN32
    std::printf("OpenGL ES: %s\n", AngleDeviceDescription().c_str());
#endif
    const auto yes_no = [](bool value) { return value ? "yes" : "no"; };
    std::printf("OpenGL ES: BC4/BC5 %s, BC6/BC7 %s, sRGB BC1-BC3 %s, 16-bit normalized %s, anisotropy %s, "
                "depth clamp %s, provoking vertex %s, polygon mode %s, largest texture %d\n",
                yes_no(capabilities.rgtc), yes_no(capabilities.bptc), yes_no(capabilities.s3tc_srgb),
                yes_no(capabilities.norm16), yes_no(capabilities.anisotropy), yes_no(capabilities.depth_clamp),
                yes_no(gl::ProvokingVertex != nullptr), yes_no(gl::PolygonMode != nullptr),
                capabilities.max_texture_size);
}

#ifdef DCP_SWITCH_OPENGL_ONLY
bool DrawSplash(GlState& state, GLuint program, GLuint vertex_array, GLuint sampler, int window_width,
                int window_height) {
    if (!splash_texture) {
        return false;
    }
    if (std::chrono::steady_clock::now() >= splash_until) {
        gl::DeleteTextures(1, &splash_texture);
        splash_texture = 0;
        nx_platform_trace("Splash: done\n");
        return false;
    }
    state.Viewport(0, 0, window_width, window_height);
    gl::ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    gl::Clear(GL_COLOR_BUFFER_BIT);
    const SDL_Rect area = FitInside(u32(splash_width), u32(splash_height), window_width, window_height);
    state.Viewport(area.x, area.y, area.w, area.h);
    state.BindVertexArray(vertex_array);
    state.UseProgram(program);
    state.BindTexture(0, GL_TEXTURE_2D, splash_texture);
    state.BindSampler(0, sampler);
    gl::DrawArrays(GL_TRIANGLES, 0, 3);
    state.Viewport(0, 0, window_width, window_height);
    return true;
}
#endif

} // namespace

Presenter::Presenter(Frontend::WindowSDL& window_, AmdGpu::Liverpool* liverpool_)
    : window{window_}, liverpool{liverpool_}, gles{RunsOnGles()} {
    blank_frame.blank = true;
    SDL_Window* sdl_window = window.GetSDLWindow();
    context = SDL_GL_CreateContext(sdl_window);
    if (!context) {
        Fatal(std::string{gles ? "no OpenGL ES 3.0 context: " : "no OpenGL 3.3 core context: "} +
              SDL_GetError());
    }
    SDL_GL_MakeCurrent(sdl_window, nullptr);
    liverpool->SendCommand<true>([this] { InitializeOnGpuThread(); });
}

Presenter::~Presenter() = default;

void Presenter::InitializeOnGpuThread() {
    SDL_Window* sdl_window = window.GetSDLWindow();
    if (!SDL_GL_MakeCurrent(sdl_window, context)) {
        Fatal(std::string{"the context could not be made current: "} + SDL_GetError());
    }
    std::string missing_function;
    if (!gl::Load(missing_function, gles)) {
        Fatal("the driver does not export " + missing_function);
    }
    if (gles) {
#ifndef DCP_SWITCH_OPENGL_ONLY
        if (!IsAngleDirect3D11(Text(GL_RENDERER))) {
            Fatal(std::string{"ANGLE started on another backend: "} + Text(GL_RENDERER));
        }
#endif
        const Capabilities capabilities = QueryGlesCapabilities();
        LogGlesDevice(capabilities);
        if (const auto missing = MissingRequirement(capabilities); !missing.empty()) {
            Fatal(missing);
        }
        rasterizer = std::make_unique<Rasterizer>(liverpool, capabilities);
        CreatePasses();
        DcpOverlay::InitOpenGL();
        rasterizer->State().Invalidate();
        ApplySwapInterval();
        ShowSplashOnce();
        return;
    }
    Capabilities capabilities;
    gl::GetIntegerv(GL_MAJOR_VERSION, &capabilities.major);
    gl::GetIntegerv(GL_MINOR_VERSION, &capabilities.minor);
    capabilities.s3tc = HasExtension("GL_EXT_texture_compression_s3tc");
    capabilities.bptc = capabilities.major > 4 || (capabilities.major == 4 && capabilities.minor >= 2) ||
                        HasExtension("GL_ARB_texture_compression_bptc");
    capabilities.anisotropy = HasExtension("GL_EXT_texture_filter_anisotropic") ||
                              HasExtension("GL_ARB_texture_filter_anisotropic");
    capabilities.draw_buffers_blend =
        capabilities.major >= 4 && gl::BlendFuncSeparatei && gl::BlendEquationSeparatei;
    capabilities.buffer_storage =
        gl::BufferStorage && ((capabilities.major == 4 && capabilities.minor >= 4) ||
                              capabilities.major > 4 || HasExtension("GL_ARB_buffer_storage"));
    gl::GetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &capabilities.max_texture_buffer_texels);
    std::printf("OpenGL: vendor %s, renderer %s, version %s, GLSL %s\n", Text(GL_VENDOR),
                Text(GL_RENDERER), Text(GL_VERSION), Text(GL_SHADING_LANGUAGE_VERSION));
    std::printf("OpenGL: BC6/BC7 %s, anisotropy %s, per-target blending %s, texture buffer %d "
                "texels\n",
                capabilities.bptc ? "yes" : "no", capabilities.anisotropy ? "yes" : "no",
                capabilities.draw_buffers_blend ? "yes" : "no",
                capabilities.max_texture_buffer_texels);
    if (const auto missing = MissingRequirement(capabilities); !missing.empty()) {
        Fatal(missing);
    }
#ifdef __SWITCH__
    if (const char* gl_dbg = std::getenv("DCP_GL_DEBUG"); gl_dbg && gl_dbg[0] == '1' && gl::DebugMessageCallback) {
        constexpr GLenum kDebugOutput = 0x92E0;
        constexpr GLenum kDebugOutputSync = 0x8242;
        constexpr GLenum kSeverityNotification = 0x826B;
        gl::Enable(kDebugOutput);
        gl::Enable(kDebugOutputSync);
        gl::DebugMessageCallback(
            [](GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei, const GLchar* msg, const void*) {
                if (severity == kSeverityNotification) return;
                static u32 count = 0;
                if (++count <= 64) {
                    nx_platform_trace("GL_DBG[#%u src=0x%x type=0x%x id=0x%x sev=0x%x]: %s\n",
                                      count, source, type, id, severity, msg ? msg : "");
                }
            },
            nullptr);
        nx_platform_trace("OpenGL: KHR_debug callback enabled (sync)\n");
    }
#endif
    rasterizer = std::make_unique<Rasterizer>(liverpool, capabilities);
    CreatePasses();
    DcpOverlay::InitOpenGL();
    rasterizer->State().Invalidate();
    ApplySwapInterval();
    ShowSplashOnce();
}

void Presenter::ShowSplashOnce() {
#ifdef DCP_SWITCH_OPENGL_ONLY
    GlState& state = rasterizer->State();
    PlayIntro(state, [&] {
        rasterizer->ResetState();
        DrawSplash(state, show_program, vertex_array, linear_sampler, std::max(window.GetWidth(), 1),
                   std::max(window.GetHeight(), 1));
        state.Invalidate();
        SDL_GL_SwapWindow(window.GetSDLWindow());
    });
    LoadSplash(state);
    if (!splash_texture) {
        return;
    }
    splash_until = std::chrono::steady_clock::now() + SplashMinimum;
    const int window_width = std::max(window.GetWidth(), 1);
    const int window_height = std::max(window.GetHeight(), 1);
    rasterizer->ResetState();
    DrawSplash(state, show_program, vertex_array, linear_sampler, window_width, window_height);
    state.Invalidate();
    SDL_GL_SwapWindow(window.GetSDLWindow()); // stays on screen through the loading until the game's first frame
#endif
}

void Presenter::CreatePasses() {
    gl::GenVertexArrays(1, &vertex_array);
    prepare_program = BuildProgram(FullscreenVertex, PrepareFragment);
    show_program = BuildProgram(FullscreenVertex, ShowFragment);
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    const char* root = nx_platform_root();
    if (root && std::strcmp(root, "sdmc:/switch/ps4nx/CUSA03873") == 0 &&
        !(OdinPerf::DcpTitle())) {
        OdinResolution::enabled = OdinResolution::Requested(root, false, std::getenv("DCP_ODIN_RESOLUTION"));
        nx_platform_trace("Odin: selected %s (restart setting)\n", OdinResolution::enabled ? "720p" : "1080p");
        odin_notice_program = BuildProgram(FullscreenVertex, OdinNoticeFragment);
        rasterizer->State().UseProgram(odin_notice_program);
        gl::Uniform1i(gl::GetUniformLocation(odin_notice_program, "source"), 0);
        gl::Uniform1f(gl::GetUniformLocation(odin_notice_program, "flip_v"), 1.0f);
        odin_notice_frames = 600;
        nx_platform_trace("Odin: notice filter armed for first 600 game frames\n");
    }
#endif
    prepare_gamma = gl::GetUniformLocation(prepare_program, "gamma");
    prepare_swap = gl::GetUniformLocation(prepare_program, "swap_red_blue");
    prepare_decode = gl::GetUniformLocation(prepare_program, "decode_input");
    for (const GLuint program : {prepare_program, show_program}) {
        rasterizer->State().UseProgram(program);
        gl::Uniform1i(gl::GetUniformLocation(program, "source"), 0);
        gl::Uniform1f(gl::GetUniformLocation(program, "flip_v"), program == show_program ? 1.0f : 0.0f);
    }
    gl::GenSamplers(1, &linear_sampler);
    gl::SamplerParameteri(linear_sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl::SamplerParameteri(linear_sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl::SamplerParameteri(linear_sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl::SamplerParameteri(linear_sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    for (Frame& frame : frames) {
        gl::GenFramebuffers(1, &frame.framebuffer);
        gl::GenTextures(1, &frame.texture);
    }
}

void Presenter::ApplySwapInterval() {
#ifdef __SWITCH__
    // PS4NX: always off. The game runs below 60 fps here, and waiting for each vblank turned that into 30/20 fps steps.
    const int wanted = 0;
#else
    const int wanted = DcpSettings::Get().vsync ? 1 : 0;
#endif
    if (wanted != swap_interval) {
        swap_interval = wanted;
        SDL_GL_SetSwapInterval(wanted);
    }
}

Frame* Presenter::PrepareFrame(const Libraries::VideoOut::BufferAttributeGroup& attribute,
                               VAddr cpu_address) {
#ifdef __SWITCH__
    NxProfScope prof{g_nx_prof.present};
#endif
    rasterizer->OnFlip();
    Image* image = rasterizer->GetTextureCache().FindDisplayBuffer(attribute, cpu_address);
    if (!image) {
        return PrepareBlankFrame(false);
    }
    Frame& frame = frames[next_frame];
    next_frame = (next_frame + 1) % u32(frames.size());
    const u32 width = image->odin720 ? 1280u : image->info.size.width;
    const u32 height = image->odin720 ? 720u : image->info.size.height;
    GlState& state = rasterizer->State();
    rasterizer->ResetState();
    state.BindFramebuffer(frame.framebuffer);
    if (frame.width != width || frame.height != height) {
        frame.width = width;
        frame.height = height;
        state.BindForEdit(GL_TEXTURE_2D, frame.texture);
        gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, GLsizei(width), GLsizei(height), 0, GL_RGBA,
                       GL_UNSIGNED_BYTE, nullptr);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, frame.texture,
                                 0);
        const GLenum attachment = GL_COLOR_ATTACHMENT0;
        gl::DrawBuffers(1, &attachment);
    }
    state.Viewport(0, 0, GLsizei(width), GLsizei(height));
    state.BindVertexArray(vertex_array);
    state.UseProgram(prepare_program);
    state.BindTexture(0, GL_TEXTURE_2D, image->handle);
    state.BindSampler(0, linear_sampler);
    rasterizer->GetTextureCache().ApplyView(*image, 0, SampledView{});
    const auto pixel_format = attribute.attrib.pixel_format;
    const bool image_blue_first = StoresBlueFirst(*image->format);
    gl::Uniform1f(prepare_gamma, gamma.load(std::memory_order_relaxed));
    gl::Uniform1i(prepare_swap, DisplayStoresBlueFirst(pixel_format) != image_blue_first);
    gl::Uniform1i(prepare_decode, DisplayIsSrgb(pixel_format) && !image->is_srgb);
    gl::DrawArrays(GL_TRIANGLES, 0, 3);
    state.Enable(GlState::Cap::FramebufferSrgb, true);

    auto& settings = DcpSettings::Get();
    settings.image_width = int(width);
    settings.image_height = int(height);
    settings.window_width = window.GetWidth();
    settings.window_height = window.GetHeight();
    settings.rcas_applied = false;
    if (!first_flip_logged) {
        first_flip_logged = true;
        std::printf("OpenGL: first guest frame presented (%ux%u, display buffer %#llx)\n", width,
                    height, static_cast<unsigned long long>(cpu_address));
    }
    last_frame.store(&frame, std::memory_order_release);
    return &frame;
}

Frame* Presenter::PrepareBlankFrame(bool) {
    return &blank_frame;
}

Frame* Presenter::PrepareLastFrame() {
    return last_frame.load(std::memory_order_acquire);
}

#ifdef __SWITCH__
// PS4NX: where the frame went. Every stage was already being timed and the numbers thrown away; this puts them on
// screen, so a slowdown can be read as the GPU being waited on (swap) or the frame being built on the CPU (the rest).
namespace {
void NxProfilePanel() {
    const char* setting = std::getenv("DCP_NX_PROFILE");
    const bool wanted = setting && *setting && std::strcmp(setting, "0") != 0;
    static bool shown = false;
    if (!wanted) {
        if (shown) {
            DcpOverlay::SetProfileText("");
            shown = false;
        }
        return;
    }
    static NxProfMs avg{};
    static int frames = 0;
    static NxProfReader reader;
    const NxProfMs now = reader.Take();
    const auto mix = [](float& kept, float fresh) { kept = kept == 0.0f ? fresh : kept * 0.9f + fresh * 0.1f; };
    mix(avg.draw, now.draw);
    mix(avg.gl_draw, now.gl_draw);
    mix(avg.shd, now.shd);
    mix(avg.tgt, now.tgt);
    mix(avg.stg, now.stg);
    mix(avg.vtx, now.vtx);
    mix(avg.cmt, now.cmt);
    mix(avg.st, now.st);
    mix(avg.cs, now.cs);
    mix(avg.swap, now.swap);
    avg.cs_count = now.cs_count;
    if (++frames < 15) {
        return;
    }
    frames = 0;
    char text[224];
    std::snprintf(text, sizeof text,
                  "draw %.1f   swap %.1f\ngl %.1f  tgt %.1f  stg %.1f  vtx %.1f\ncmt %.1f  st %.1f  shd %.1f  cs %.1f x%llu",
                  avg.draw, avg.swap, avg.gl_draw, avg.tgt, avg.stg, avg.vtx, avg.cmt, avg.st, avg.shd, avg.cs,
                  (unsigned long long)avg.cs_count);
    DcpOverlay::SetProfileText(text);
    shown = true;
}
} // namespace
#endif

void Presenter::Present(VideoCore::PresentFrame* present_frame, bool, bool is_game_frame) {
    if (pending_shows.load(std::memory_order_relaxed) >= MaxPendingShows) {
        return;
    }
    pending_shows.fetch_add(1, std::memory_order_relaxed);
    auto* frame = static_cast<Frame*>(present_frame);
    liverpool->SendCommand([this, frame, is_game_frame] {
        Show(*frame, is_game_frame);
        pending_shows.fetch_sub(1, std::memory_order_relaxed);
    });
}

void Presenter::Show(const Frame& frame, bool is_game_frame) {
#ifdef __SWITCH__
    NxProfScope prof{g_nx_prof.present};
#endif
    static u32 shown_count = 0;
    static bool first_game_frame_logged = false;
    ++shown_count;
    const bool first_game = !first_game_frame_logged && !frame.blank && is_game_frame;
    if (first_game) {
        first_game_frame_logged = true;
    }
    if (shown_count == 1 || first_game) {
#ifdef __SWITCH__
        nx_platform_trace("Presenter: frame %u (%ux%u, blank=%d, game=%d)\n",
                          shown_count, frame.width, frame.height, frame.blank ? 1 : 0, is_game_frame ? 1 : 0);
        fsync(1);
#else
        std::printf("Presenter: frame %u (%ux%u, blank=%d, game=%d)\n",
                    shown_count, frame.width, frame.height, frame.blank ? 1 : 0, is_game_frame ? 1 : 0);
        std::fflush(stdout);
#endif
    }
    const int window_width = std::max(window.GetWidth(), 1);
    const int window_height = std::max(window.GetHeight(), 1);
    ApplySwapInterval();
    GlState& state = rasterizer->State();
    rasterizer->ResetState();
    state.Viewport(0, 0, window_width, window_height);
    gl::ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    gl::Clear(GL_COLOR_BUFFER_BIT);
    if (!frame.blank && frame.width != 0) {
        const bool stretch = DcpSettings::Get().presentation == DcpGraphics::Stretch;
        const SDL_Rect area = stretch ? SDL_Rect{0, 0, window_width, window_height}
                                      : FitInside(frame.width, frame.height, window_width,
                                                  window_height);
        state.Viewport(area.x, area.y, area.w, area.h);
        auto& progress = DcpPresent::g_progress;
        progress.destination_size = DcpPresent::Pack({u32(area.w), u32(area.h)});
        progress.destination_origin = DcpPresent::Pack({u32(area.x), u32(area.y)});
        progress.destination_surface = DcpPresent::Pack({u32(window_width), u32(window_height)});
        state.BindVertexArray(vertex_array);
        GLuint display = show_program;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (is_game_frame && odin_notice_frames) {
            if ((frame.width == 1920 && frame.height == 1080) ||
                (frame.width == 1280 && frame.height == 720)) display = odin_notice_program;
            if (--odin_notice_frames == 0) {
                nx_platform_trace("Odin: notice filter ended\n");
            }
        }
#endif
        state.UseProgram(display);
        state.BindTexture(0, GL_TEXTURE_2D, frame.texture);
        state.BindSampler(0, linear_sampler);
        gl::DrawArrays(GL_TRIANGLES, 0, 3);
        if (DcpUltrawide::SideMaskWanted()) {
            const auto sides = DcpUltrawide::SidesOf({u32(area.w), u32(area.h)});
            state.Enable(GlState::Cap::ScissorTest, true);
            for (const auto& side : {sides.left, sides.right}) {
                if (!side.Empty()) {
                    state.Scissor(area.x + GLint(side.left), area.y,
                                  GLsizei(side.right - side.left), area.h);
                    gl::Clear(GL_COLOR_BUFFER_BIT);
                }
            }
            state.Enable(GlState::Cap::ScissorTest, false);
        }
    }
    state.Viewport(0, 0, window_width, window_height);
#ifdef DCP_SWITCH_OPENGL_ONLY
    DrawSplash(state, show_program, vertex_array, linear_sampler, window_width, window_height);
#endif
#ifdef __SWITCH__
    // Odin Sphere: how bright the shown frame is, every 300 game frames (Screen: lines), so a black screen
    // shows in the log and can be matched with the draw traces.
    // Reading the screen waits for the GPU, a hitch of its own: only with ODIN_SCREEN=1 in nx.ini.
    static const bool probe_screen = [] {
        const char* v = std::getenv("DCP_ODIN_SCREEN");
        return v && v[0] == '1';
    }();
    if (probe_screen && is_game_frame && OdinPerf::Odin() && gl::ReadPixels) {
        static u32 shown = 0;
        if (++shown % 300 == 0) {
            u64 sum = 0;
            u32 lit = 0, n = 0;
            gl::BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
            for (int gy = 1; gy <= 6; ++gy) {
                for (int gx = 1; gx <= 10; ++gx) {
                    u8 px[4]{};
                    gl::ReadPixels(window_width * gx / 11, window_height * gy / 7, 1, 1, GL_RGBA,
                                   GL_UNSIGNED_BYTE, px);
                    const u32 luma = (u32(px[0]) * 77 + u32(px[1]) * 150 + u32(px[2]) * 29) >> 8;
                    sum += luma;
                    lit += luma > 16;
                    ++n;
                }
            }
            nx_platform_trace("Screen: frame=%u brightness=%llu/255 lit=%u/%u%s\n", shown,
                              (unsigned long long)(sum / n), lit, n, lit == 0 ? " (black)" : "");
        }
    }
#endif
    DcpOverlay::RenderOpenGL(u32(window_width), u32(window_height));
    // ImGui sets state behind the tracker's back.
    state.Invalidate();
#ifdef DCP_SWITCH_OPENGL_ONLY
    {
        DcpOverlay::QuickRect rects[96];
        const int count = DcpOverlay::QuickOverlayRects(u32(window_width), u32(window_height), rects, 96);
        if (count > 0) {
            state.Enable(GlState::Cap::ScissorTest, true);
            for (int i = 0; i < count; ++i) {
                const auto& r = rects[i];
                if (r.w <= 0 || r.h <= 0) continue;
                state.Scissor(r.x, GLint(window_height) - r.y - r.h, r.w, r.h);
                gl::ClearColor(r.r, r.g, r.b, 1.0f);
                gl::Clear(GL_COLOR_BUFFER_BIT);
            }
            state.Enable(GlState::Cap::ScissorTest, false);
            gl::ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        }
    }
#endif
    if (is_game_frame) {
        DcpOverlay::LogPresent();
    }

#ifdef __SWITCH__
    const u64 sw_t0 = NxTick();
#endif
    const bool swapped = SDL_GL_SwapWindow(window.GetSDLWindow());
#ifdef __SWITCH__
    g_nx_prof.swap.fetch_add(NxTick() - sw_t0, std::memory_order_relaxed);
    NxProfilePanel();
    rasterizer->NoteFrameSent();
#endif
    if (gles) {
        CheckSwap(swapped);
    }
    state.Enable(GlState::Cap::FramebufferSrgb, true);
}

void Presenter::CheckSwap(bool swapped) {
    if (swapped) {
        return;
    }
    const std::string error = SDL_GetError();
    if (error.find("EGL_CONTEXT_LOST") != std::string::npos) {
        Fatal("the Direct3D 11 device was lost: " + error);
    }
    if (!swap_failure_logged) {
        swap_failure_logged = true;
        std::printf("Direct3D 11: presenting failed: %s\n", error.c_str());
    }
}

} // namespace OpenGL
