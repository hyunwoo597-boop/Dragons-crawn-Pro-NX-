// GLideN64용 최소 코어 (설정 저장 + 화면 확장). DK64Recomp-NX의 core_switch.cpp를 바탕으로 함 (GPL-3.0)
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include "m64p_config.h"
#include "m64p_types.h"
#include "m64p_vidext.h"
#include "video.hpp"
#include "game.hpp"
static std::string& data_dir() {   // 셰이더 저장분 등을 두는 곳. 설치형이면 plat_init이 바꾼다
#ifdef __SWITCH__
    static std::string d = std::string("sdmc:/switch/") + game.folder;
#else
    static std::string d = "data";
#endif
    return d;
}
void ob_set_data_dir(const std::string& d) { data_dir() = d; }
namespace {
    struct Param {
        m64p_type type = M64TYPE_INT;
        int int_value = 0;
        float float_value = 0.0f;
        std::string string_value;
    };
    using Section = std::map<std::string, Param>;

    std::map<std::string, Section>& sections() {
        static std::map<std::string, Section> store;
        return store;
    }

    Section* as_section(m64p_handle handle) {
        return static_cast<Section*>(handle);
    }

    const Param* find_param(m64p_handle handle, const char* name) {
        Section* section = as_section(handle);
        auto it = section->find(name);
        return it == section->end() ? nullptr : &it->second;
    }

    void set_param(m64p_handle handle, const char* name, const Param& param, bool only_if_absent) {
        Section* section = as_section(handle);
        if (only_if_absent && section->count(name) != 0) {
            return;
        }
        (*section)[name] = param;
    }

    Param int_param(int value) { Param p; p.type = M64TYPE_INT; p.int_value = value; return p; }
    Param bool_param(bool value) { Param p; p.type = M64TYPE_BOOL; p.int_value = value ? 1 : 0; return p; }

}

extern "C" {

m64p_error nx_ConfigOpenSection(const char* name, m64p_handle* handle) {
    *handle = &sections()[name];
    return M64ERR_SUCCESS;
}

// Clearing (not erasing) keeps handles GLideN64 already holds valid.
m64p_error nx_ConfigDeleteSection(const char* name) {
    sections()[name].clear();
    return M64ERR_SUCCESS;
}

m64p_error nx_ConfigSaveSection(const char*) { return M64ERR_SUCCESS; }
m64p_error nx_ConfigSaveFile(void) { return M64ERR_SUCCESS; }

m64p_error nx_ConfigSetDefaultInt(m64p_handle handle, const char* name, int value, const char*) {
    set_param(handle, name, int_param(value), true);
    return M64ERR_SUCCESS;
}

m64p_error nx_ConfigSetDefaultFloat(m64p_handle handle, const char* name, float value, const char*) {
    Param p;
    p.type = M64TYPE_FLOAT;
    p.float_value = value;
    set_param(handle, name, p, true);
    return M64ERR_SUCCESS;
}

m64p_error nx_ConfigSetDefaultBool(m64p_handle handle, const char* name, int value, const char*) {
    set_param(handle, name, bool_param(value != 0), true);
    return M64ERR_SUCCESS;
}

m64p_error nx_ConfigSetDefaultString(m64p_handle handle, const char* name, const char* value, const char*) {
    Param p;
    p.type = M64TYPE_STRING;
    p.string_value = value;
    set_param(handle, name, p, true);
    return M64ERR_SUCCESS;
}

int nx_ConfigGetParamInt(m64p_handle handle, const char* name) {
    const Param* p = find_param(handle, name);
    return p == nullptr ? 0 : (p->type == M64TYPE_FLOAT ? static_cast<int>(p->float_value) : p->int_value);
}

float nx_ConfigGetParamFloat(m64p_handle handle, const char* name) {
    const Param* p = find_param(handle, name);
    return p == nullptr ? 0.0f : (p->type == M64TYPE_FLOAT ? p->float_value : static_cast<float>(p->int_value));
}

int nx_ConfigGetParamBool(m64p_handle handle, const char* name) {
    return nx_ConfigGetParamInt(handle, name) != 0;
}

const char* nx_ConfigGetParamString(m64p_handle handle, const char* name) {
    const Param* p = find_param(handle, name);
    return p == nullptr ? "" : p->string_value.c_str();
}

m64p_error nx_ConfigSetParameter(m64p_handle handle, const char* name, m64p_type type, const void* value) {
    Param p;
    p.type = type;
    if (type == M64TYPE_FLOAT) p.float_value = *static_cast<const float*>(value);
    else if (type == M64TYPE_STRING) p.string_value = static_cast<const char*>(value);
    else p.int_value = *static_cast<const int*>(value);
    set_param(handle, name, p, false);
    return M64ERR_SUCCESS;
}

m64p_error nx_ConfigGetParameter(m64p_handle handle, const char* name, m64p_type type, void* value, int max_size) {
    const Param* p = find_param(handle, name);
    if (p == nullptr) return M64ERR_INPUT_NOT_FOUND;
    if (type == M64TYPE_FLOAT) *static_cast<float*>(value) = p->float_value;
    else if (type == M64TYPE_STRING) {
        strncpy(static_cast<char*>(value), p->string_value.c_str(), max_size - 1);
        static_cast<char*>(value)[max_size - 1] = '\0';
    }
    else *static_cast<int*>(value) = p->int_value;
    return M64ERR_SUCCESS;
}

const char* nx_ConfigGetParameterHelp(m64p_handle, const char*) { return ""; }

// No per-game GLideN64.custom.ini on Switch: the overrides below are DK64-specific already.
m64p_error nx_ConfigExternalOpen(const char*, m64p_handle*) { return M64ERR_FILES; }
m64p_error nx_ConfigExternalClose(m64p_handle) { return M64ERR_SUCCESS; }
m64p_error nx_ConfigExternalGetParameter(m64p_handle, const char*, const char*, char*, int) { return M64ERR_INPUT_NOT_FOUND; }

const char* nx_ConfigGetSharedDataFilepath(const char*) { return data_dir().c_str(); }
const char* nx_ConfigGetUserConfigPath(void) { return data_dir().c_str(); }
const char* nx_ConfigGetUserDataPath(void) { return data_dir().c_str(); }
const char* nx_ConfigGetUserCachePath(void) { return data_dir().c_str(); }

m64p_error nx_VidExt_Init(void) { return M64ERR_SUCCESS; }
m64p_error nx_VidExt_Quit(void) { ob_video_quit(); return M64ERR_SUCCESS; }
m64p_error nx_VidExt_ListFullscreenModes(m64p_2d_size* m, int* n) { if (*n >= 1) { m[0].uiWidth = ob_width(); m[0].uiHeight = ob_height(); *n = 1; } return M64ERR_SUCCESS; }
m64p_error nx_VidExt_ListFullscreenRates(m64p_2d_size, int* n, int* r) { if (*n >= 1) { r[0] = 60; *n = 1; } return M64ERR_SUCCESS; }
m64p_error nx_VidExt_SetVideoMode(int, int, int, m64p_video_mode, m64p_video_flags) { return ob_video_init() ? M64ERR_SUCCESS : M64ERR_SYSTEM_FAIL; }
m64p_error nx_VidExt_SetVideoModeWithRate(int w, int h, int, int b, m64p_video_mode m, m64p_video_flags f) { return nx_VidExt_SetVideoMode(w, h, b, m, f); }
m64p_error nx_VidExt_ResizeWindow(int, int) { return M64ERR_SUCCESS; }
m64p_error nx_VidExt_SetCaption(const char*) { return M64ERR_SUCCESS; }
m64p_error nx_VidExt_ToggleFullScreen(void) { return M64ERR_SUCCESS; }
m64p_function nx_VidExt_GL_GetProcAddress(const char* n) { return (m64p_function)ob_gl_proc(n); }
#ifdef __SWITCH__
#include <SDL.h>
m64p_error nx_VidExt_GL_SetAttribute(m64p_GLattr a, int v) {
    if (a == M64P_GL_CONTEXT_MAJOR_VERSION) SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, v);
    else if (a == M64P_GL_CONTEXT_MINOR_VERSION) SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, v);
    else if (a == M64P_GL_CONTEXT_PROFILE_MASK) SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, v == M64P_GL_CONTEXT_PROFILE_COMPATIBILITY ? SDL_GL_CONTEXT_PROFILE_COMPATIBILITY : SDL_GL_CONTEXT_PROFILE_CORE);
    else if (a == M64P_GL_DEPTH_SIZE) SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, v);
    return M64ERR_SUCCESS;
}
#else
m64p_error nx_VidExt_GL_SetAttribute(m64p_GLattr, int) { return M64ERR_SUCCESS; }
#endif
m64p_error nx_VidExt_GL_GetAttribute(m64p_GLattr, int* v) { *v = 0; return M64ERR_SUCCESS; }
m64p_error nx_VidExt_GL_SwapBuffers(void) { ob_crt_draw(ob_is_wide()); ob_video_swap(); return M64ERR_SUCCESS; }
uint32_t nx_VidExt_GL_GetDefaultFramebuffer(void) { return 0; }

m64p_error CorePluginGetVersion(m64p_plugin_type* type, int* version, int* api_version, const char** name, int* caps) {
    if (type) *type = M64PLUGIN_CORE;
    if (version) *version = 0x020600;
    if (api_version) *api_version = 0x020001;
    if (name) *name = "N64NX core";
    if (caps) *caps = 0;
    return M64ERR_SUCCESS;
}

void* ob_dlsym(void*, const char* name) {
    struct Entry { const char* name; void* fn; };
    static const Entry table[] = {
#define CORE_FN(fn) {#fn, reinterpret_cast<void*>(&nx_##fn)}
        CORE_FN(ConfigOpenSection), CORE_FN(ConfigDeleteSection), CORE_FN(ConfigSaveSection),
        CORE_FN(ConfigSaveFile), CORE_FN(ConfigSetDefaultInt), CORE_FN(ConfigSetDefaultFloat),
        CORE_FN(ConfigSetDefaultBool), CORE_FN(ConfigSetDefaultString), CORE_FN(ConfigGetParamInt),
        CORE_FN(ConfigGetParamFloat), CORE_FN(ConfigGetParamBool), CORE_FN(ConfigGetParamString),
        CORE_FN(ConfigSetParameter), CORE_FN(ConfigGetParameter), CORE_FN(ConfigGetParameterHelp),
        CORE_FN(ConfigExternalOpen), CORE_FN(ConfigExternalClose), CORE_FN(ConfigExternalGetParameter),
        CORE_FN(ConfigGetSharedDataFilepath), CORE_FN(ConfigGetUserConfigPath),
        CORE_FN(ConfigGetUserDataPath), CORE_FN(ConfigGetUserCachePath),
        CORE_FN(VidExt_Init), CORE_FN(VidExt_Quit), CORE_FN(VidExt_ListFullscreenModes),
        CORE_FN(VidExt_ListFullscreenRates), CORE_FN(VidExt_SetVideoMode),
        CORE_FN(VidExt_SetVideoModeWithRate), CORE_FN(VidExt_ResizeWindow), CORE_FN(VidExt_SetCaption),
        CORE_FN(VidExt_ToggleFullScreen), CORE_FN(VidExt_GL_GetProcAddress),
        CORE_FN(VidExt_GL_SetAttribute), CORE_FN(VidExt_GL_GetAttribute),
        CORE_FN(VidExt_GL_SwapBuffers), CORE_FN(VidExt_GL_GetDefaultFramebuffer),
#undef CORE_FN
        {"PluginGetVersion", reinterpret_cast<void*>(&CorePluginGetVersion)},
    };
    for (const Entry& entry : table) {
        if (strcmp(entry.name, name) == 0) {
            return entry.fn;
        }
    }
    fprintf(stderr, "[GL] core symbol not provided: %s\n", name);
    return nullptr;
}

} // extern "C"

std::string ob_data_dir() { return data_dir(); }
void ob_seed_config() {
    // 화면이 비어 보이는 곳이 있으면 폴더에 copy.on 파일을 두어 예전처럼 매번 복사하게 한다
    int copy = 0; if (FILE* f = fopen((ob_data_dir() + "/copy.on").c_str(), "rb")) { fclose(f); copy = 2; printf("[설정] copy.on: 화면을 매번 메모리로 복사\n"); }
    m64p_handle g, v; nx_ConfigOpenSection("Video-General", &g); nx_ConfigOpenSection("Video-GLideN64", &v);
    set_param(g, "Fullscreen", bool_param(true), false);
    set_param(g, "ScreenWidth", int_param(ob_width()), false);
    set_param(g, "ScreenHeight", int_param(ob_height()), false);
    set_param(g, "VerticalSync", bool_param(true), false);
    set_param(v, "UseNativeResolutionFactor", int_param(ob_env("OB_RES", game_option("res") == "480" ? 2 : 3)), false);
    set_param(v, "AspectRatio", int_param(1), false);
    set_param(v, "ThreadedVideo", bool_param(false), false);
    set_param(v, "EnableCopyColorToRDRAM", int_param(ob_env("OB_COPY", copy)), false);
    set_param(v, "EnableCopyAuxiliaryToRDRAM", bool_param(ob_env("OB_AUX", 1)), false);
    set_param(v, "EnableCopyColorFromRDRAM", bool_param(ob_env("OB_FROM", 0)), false);
    set_param(v, "EnableCopyDepthToRDRAM", int_param(0), false);
    set_param(v, "EnableShadersStorage", bool_param(ob_env("OB_SHADERS", 1)), false);
    set_param(v, "txHiresEnable", bool_param(false), false);
    set_param(v, "EnableTexCoordBounds", int_param(ob_env("OB_BOUNDS", 1)), false);   // 그림 조각 가장자리에 옆 칸 색이 줄로 나오지 않게
    set_param(v, "ShowFPS", bool_param(false), false);
#ifndef __SWITCH__
    // PC 시험용: OB_SET="이름=값,이름=값" (b=켜고 끄는 값은 이름 앞에 !)
    if (const char* e = getenv("OB_SET")) { std::string t(e); size_t i = 0; while (i < t.size()) { size_t c = t.find(',', i); if (c == t.npos) c = t.size(); std::string kv = t.substr(i, c - i); size_t q = kv.find('='); bool b = kv[0] == '!'; int n = atoi(kv.c_str() + q + 1); std::string k = kv.substr(b, q - b); set_param(v, k.c_str(), b ? bool_param(n) : int_param(n), false); printf("[시험] %s=%d\n", k.c_str(), n); i = c + 1; } }
#endif
}
