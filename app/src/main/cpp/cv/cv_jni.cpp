// 감정 연기 엔진: cosyvoice.cpp(CosyVoice 3)를 Java에 잇는다. 만든 소리는 24kHz mono.
#include <jni.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "cosyvoice.h"
#include "cosyvoice-frontend.h"
#include "cosyvoice-lowlevel.h"
#include "ggml.h"

extern std::atomic<bool> vccv_stop;   // tools/cosyvoice_phone.patch가 엔진 안에 넣는다

namespace {
std::mutex g_mu;
std::string g_error;

std::string str(JNIEnv * env, jbyteArray a) {
    std::string s((size_t) env->GetArrayLength(a), '\0');
    env->GetByteArrayRegion(a, 0, (jsize) s.size(), reinterpret_cast<jbyte *>(&s[0]));
    return s;
}
std::vector<float> floats(JNIEnv * env, jfloatArray a) {
    std::vector<float> x((size_t) env->GetArrayLength(a));
    env->GetFloatArrayRegion(a, 0, (jsize) x.size(), x.data());
    return x;
}
void log(enum ggml_log_level l, const char * s, void *) {
    static const bool show = std::getenv("HQ_LOG") != nullptr;
    if (show) std::fprintf(stderr, "%s", s);
    if (l != GGML_LOG_LEVEL_ERROR) return;
    std::lock_guard<std::mutex> k(g_mu);
    if (g_error.size() < 400) g_error += s;
}
void clear() { std::lock_guard<std::mutex> k(g_mu); g_error.clear(); }
void fail(JNIEnv * env, const char * what) {
    std::string m;
    { std::lock_guard<std::mutex> k(g_mu); m = std::string("CosyVoice ") + what + (g_error.empty() ? "" : ": ") + g_error; }
    env->ThrowNew(env->FindClass("java/io/IOException"), m.c_str());
}
void runtime() {
    static bool once = false;
    if (once) return;
    cosyvoice_runtime_params_t r{};
    r.backend_path = COSYVOICE_BACKEND_PATH_SKIP;   // CPU 엔진은 이 파일 안에 들어 있다
    once = cosyvoice_init_runtime(&r, sizeof r);
    ggml_log_set(log, nullptr);
}
struct Session {
    cosyvoice_context_t ctx = nullptr;
    cosyvoice_prompt_t prompt = nullptr;
    cosyvoice_tts_context_t tts = nullptr;
    std::string voice;
    void drop() {
        if (tts) cosyvoice_tts_context_free(tts);
        if (prompt) cosyvoice_prompt_free(prompt);
        tts = nullptr;
        prompt = nullptr;
        voice.clear();
    }
    ~Session() {
        drop();
        if (ctx) cosyvoice_free(ctx);
    }
};
}

extern "C" {

JNIEXPORT jlong JNICALL Java_kr_voicecloneai_CvNative_open(JNIEnv * env, jclass, jbyteArray model, jint threads, jint steps) {
    try {
        runtime();
        clear();
        cosyvoice_model_params_t p;
        if (!cosyvoice_init_default_model_params(&p, sizeof p)) { fail(env, "params"); return 0; }
        p.n_max_seq = 2048;
        p.diffusion_steps = steps;
        p.inference_buffer_policy = COSYVOICE_INFERENCE_BUFFER_POLICY_BALANCED;
        p.seed = 1;
        auto s = std::make_unique<Session>();
        s->ctx = cosyvoice_load_model_ext(str(env, model).c_str(), &p, sizeof p, nullptr, (uint32_t) threads);
        if (!s->ctx) { fail(env, "open"); return 0; }
        return reinterpret_cast<jlong>(s.release());
    } catch (const std::exception & e) { fail(env, e.what()); } catch (...) { fail(env, "open"); }
    return 0;
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_CvNative_close(JNIEnv *, jclass, jlong h) { delete reinterpret_cast<Session *>(h); }

JNIEXPORT void JNICALL Java_kr_voicecloneai_CvNative_cancel(JNIEnv *, jclass, jboolean on) { vccv_stop = on == JNI_TRUE; }

// 녹음에서 목소리를 뽑아 파일로 저장한다. 이때만 분석 모델 두 개를 연다.
JNIEXPORT void JNICALL Java_kr_voicecloneai_CvNative_voice(JNIEnv * env, jclass, jbyteArray tokens, jbyteArray speaker, jfloatArray pcm16, jfloatArray pcm24,
                                                           jbyteArray said, jbyteArray path) {
    try {
        runtime();
        clear();
        std::unique_ptr<cosyvoice_frontend_context, void (*)(cosyvoice_frontend_context_t)> f(
            cosyvoice_frontend_load_from_files(str(env, tokens).c_str(), str(env, speaker).c_str()), cosyvoice_frontend_free);
        if (!f) { fail(env, "voice model"); return; }
        std::vector<float> a = floats(env, pcm16), b = floats(env, pcm24);
        cosyvoice_prompt_speech_t v = cosyvoice_frontend_prompt_speech_direct(f.get(), a.data(), (uint32_t) a.size(), b.data(), (uint32_t) b.size(), str(env, said).c_str());
        if (!v) { fail(env, "voice"); return; }
        const bool ok = cosyvoice_prompt_speech_save_to_file(v, str(env, path).c_str());
        cosyvoice_prompt_speech_free(v);
        if (!ok) fail(env, "voice save");
    } catch (const std::exception & e) { fail(env, e.what()); } catch (...) { fail(env, "voice"); }
}

// instruct는 어떤 감정으로 읽을지 적은 영어 지시. 취소하면 null.
JNIEXPORT jfloatArray JNICALL Java_kr_voicecloneai_CvNative_speak(JNIEnv * env, jclass, jlong h, jbyteArray voice, jbyteArray text, jbyteArray instruct, jint seed) {
    Session * s = reinterpret_cast<Session *>(h);
    try {
        clear();
        const std::string from = str(env, voice), t = str(env, text), how = str(env, instruct);
        if (from != s->voice) {
            s->drop();
            cosyvoice_prompt_speech_t v = cosyvoice_prompt_speech_load_from_file(from.c_str());
            if (!v) { fail(env, "voice load"); return nullptr; }
            s->prompt = cosyvoice_prompt_init_from_prompt_speech(s->ctx, v);
            cosyvoice_prompt_speech_free(v);
            if (!s->prompt) { fail(env, "prompt"); return nullptr; }
            s->tts = cosyvoice_tts_context_new(s->ctx, s->prompt);
            s->voice = from;
        }
        cosyvoice_set_sampler_seed(s->ctx, (uint32_t) seed);
        cosyvoice_generated_speech r{};
        const bool ok = how.empty() ? cosyvoice_tts_cross_lingual(s->tts, t.c_str(), 1.0f, &r) : cosyvoice_tts_instruct(s->tts, t.c_str(), how.c_str(), 1.0f, &r);
        if (vccv_stop) return nullptr;
        if (!ok || !r.data || !r.length) { fail(env, "speak"); return nullptr; }
        jfloatArray o = env->NewFloatArray((jsize) r.length);
        if (o) env->SetFloatArrayRegion(o, 0, (jsize) r.length, r.data);
        return o;
    } catch (const std::exception & e) { fail(env, e.what()); } catch (...) { fail(env, "speak"); }
    return nullptr;
}

}
