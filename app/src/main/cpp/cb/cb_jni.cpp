// 자연스러운 한국어 엔진: codec.cpp의 Chatterbox를 Java에 잇는다. 소리는 모두 24kHz mono.
#include <jni.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "tts_runner.h"

using namespace codec_common;

namespace {
std::atomic<bool> g_cancel{false};
std::atomic<int> g_done{0};   // 지금 문장에서 만든 칸 수(1초에 25칸)

std::string str(JNIEnv * env, jbyteArray a) {
    std::string s((size_t) env->GetArrayLength(a), '\0');
    env->GetByteArrayRegion(a, 0, (jsize) s.size(), reinterpret_cast<jbyte *>(&s[0]));
    return s;
}
void fail(JNIEnv * env, const std::string & m) {
    env->ThrowNew(env->FindClass("java/io/IOException"), m.empty() ? "Chatterbox engine error" : m.c_str());
}
void quiet(enum codec_log_level, const char * s, void *) {
    static const bool show = std::getenv("HQ_LOG") != nullptr;   // 빌드 서버에서 재어 볼 때만
    if (show) std::fprintf(stderr, "%s", s);
}
}

extern "C" {

JNIEXPORT jlong JNICALL Java_kr_voicecloneai_CbNative_open(JNIEnv * env, jclass, jbyteArray lm, jbyteArray codec, jint threads, jint steps, jfloat prompt) {
    codec_log_set(quiet, nullptr);
    try {
        tts_runner_params p;
        p.codec_path = str(env, codec);
        p.backbone_path = str(env, lm);
        p.n_threads = threads;
        p.max_frames = 700;
        p.n_ctx = 2048;      // 두 갈래가 1024칸씩. 기본값(4096)은 메모리를 0.5GB나 쓴다
        p.n_ubatch = 256;
        codec_model_kv_override o{};   // 소리를 다듬는 횟수와, 원본 소리를 몇 초 들려줄지. 줄이면 빨라진다
        if (steps > 0) {
            o.tag = CODEC_KV_OVERRIDE_TYPE_INT;
            std::snprintf(o.key, sizeof o.key, "chatterbox_s3g.flow.n_timesteps");
            o.val_i64 = steps;
            p.kv_overrides.push_back(o);
        }
        if (prompt > 0) {
            o.tag = CODEC_KV_OVERRIDE_TYPE_FLOAT;
            std::snprintf(o.key, sizeof o.key, "chatterbox_s3g.flow.max_prompt_s");
            o.val_f64 = prompt;
            p.kv_overrides.push_back(o);
        }
        std::string err;
        tts_runner_session * s = tts_runner_load(p, &err);
        if (!s) fail(env, err);
        return reinterpret_cast<jlong>(s);
    } catch (const std::exception & e) { fail(env, e.what()); return 0; } catch (...) { fail(env, ""); return 0; }
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_CbNative_close(JNIEnv *, jclass, jlong h) { tts_runner_free(reinterpret_cast<tts_runner_session *>(h)); }

JNIEXPORT void JNICALL Java_kr_voicecloneai_CbNative_cancel(JNIEnv *, jclass, jboolean on) { g_cancel = on == JNI_TRUE; }

JNIEXPORT jint JNICALL Java_kr_voicecloneai_CbNative_done(JNIEnv *, jclass) { return g_done; }

// 녹음에서 목소리를 뽑아 파일로 저장한다.
JNIEXPORT void JNICALL Java_kr_voicecloneai_CbNative_voice(JNIEnv * env, jclass, jlong h, jfloatArray pcm, jint rate, jbyteArray path) {
    try {
        std::vector<float> x((size_t) env->GetArrayLength(pcm));
        env->GetFloatArrayRegion(pcm, 0, (jsize) x.size(), x.data());
        const std::string to = str(env, path);
        std::string err;
        tts_runner_with_audio_lm(reinterpret_cast<tts_runner_session *>(h), [&](codec_audio_lm * a) {
            codec_speaker * v = codec_audio_lm_create_voice(a, x.data(), (int32_t) x.size(), rate, nullptr);
            if (!v || !codec_audio_lm_save_voice(a, v, to.c_str(), "voice")) err = codec_audio_lm_last_error(a);
            if (v) codec_speaker_free(v);
            else if (err.empty()) err = "voice";
        });
        if (!err.empty()) fail(env, err);
    } catch (const std::exception & e) { fail(env, e.what()); } catch (...) { fail(env, ""); }
}

// 저장해 둔 목소리(음색)는 그대로 두고, 말투만 다른 소리에서 뽑아 바꾼다. 두 소리 모두 6초보다 길어야 한다.
JNIEXPORT void JNICALL Java_kr_voicecloneai_CbNative_style(JNIEnv * env, jclass, jlong h, jbyteArray voice, jfloatArray pcm, jint rate, jbyteArray path) {
    try {
        std::vector<float> x((size_t) env->GetArrayLength(pcm));
        env->GetFloatArrayRegion(pcm, 0, (jsize) x.size(), x.data());
        const std::string from = str(env, voice), to = str(env, path);
        std::string err;
        tts_runner_with_audio_lm(reinterpret_cast<tts_runner_session *>(h), [&](codec_audio_lm * a) {
            codec_speaker * v = codec_audio_lm_load_voice(a, from.c_str(), nullptr);
            codec_speaker * s = v ? codec_audio_lm_create_voice(a, x.data(), (int32_t) x.size(), rate, nullptr) : nullptr;
            if (!v || !s) err = codec_audio_lm_last_error(a);
            else {
                codec_speaker_slot_type t1, t2;
                int64_t n1[4], n2[4];
                const void * d1 = nullptr, * d2 = nullptr;
                if (!codec_speaker_get_slot(v, "t3_cond_tokens", &t1, n1, &d1) || !codec_speaker_get_slot(s, "t3_cond_tokens", &t2, n2, &d2)
                    || t1 != CODEC_SPEAKER_SLOT_I32 || t2 != t1 || n1[0] != n2[0]) err = "style";
                else {
                    std::memcpy(const_cast<void *>(d1), d2, (size_t) n1[0] * sizeof(int32_t));   // 방금 읽어 온 사본이라 고쳐도 된다
                    if (!codec_audio_lm_save_voice(a, v, to.c_str(), "voice")) err = codec_audio_lm_last_error(a);
                }
            }
            if (s) codec_speaker_free(s);
            if (v) codec_speaker_free(v);
        });
        if (!err.empty()) fail(env, err);
    } catch (const std::exception & e) { fail(env, e.what()); } catch (...) { fail(env, ""); }
}

// 말한 그대로 두고 목소리만 바꾼다. 한 번에 10초까지.
JNIEXPORT jfloatArray JNICALL Java_kr_voicecloneai_CbNative_convert(JNIEnv * env, jclass, jlong h, jbyteArray voice, jfloatArray pcm, jint rate) {
    std::vector<float> y;
    try {
        std::vector<float> x((size_t) env->GetArrayLength(pcm));
        env->GetFloatArrayRegion(pcm, 0, (jsize) x.size(), x.data());
        const std::string from = str(env, voice);
        std::string err;
        tts_runner_with_audio_lm(reinterpret_cast<tts_runner_session *>(h), [&](codec_audio_lm * a) {
            codec_speaker * v = codec_audio_lm_load_voice(a, from.c_str(), nullptr);
            codec_speaker * s = v ? codec_audio_lm_create_voice(a, x.data(), (int32_t) x.size(), rate, nullptr) : nullptr;
            if (!v || !s) err = codec_audio_lm_last_error(a);
            else {
                codec_speaker_slot_type t;
                int64_t n[4];
                const void * d = nullptr;
                if (!codec_speaker_get_slot(s, "prompt_token", &t, n, &d) || t != CODEC_SPEAKER_SLOT_I32) err = "convert";
                else {
                    std::vector<int32_t> tok(static_cast<const int32_t *>(d), static_cast<const int32_t *>(d) + n[0]);
                    codec_token_buffer b{};
                    b.data = tok.data();
                    b.n_tokens = b.n_frames = (int32_t) tok.size();
                    b.n_q = 1;
                    codec_decode_params p = codec_decode_default_params();
                    p.speaker = v;
                    codec_pcm_buffer o{};
                    if (codec_decode(codec_audio_lm_codec(a), &b, &o, p) != CODEC_STATUS_SUCCESS || !o.data) err = "convert decode";
                    else y.assign(o.data, o.data + o.n_samples);
                    codec_pcm_buffer_free(&o);
                }
            }
            if (s) codec_speaker_free(s);
            if (v) codec_speaker_free(v);
        });
        if (!err.empty()) { fail(env, err); return nullptr; }
    } catch (const std::exception & e) { fail(env, e.what()); return nullptr; } catch (...) { fail(env, ""); return nullptr; }
    jfloatArray o = env->NewFloatArray((jsize) y.size());
    if (o) env->SetFloatArrayRegion(o, 0, (jsize) y.size(), y.data());
    return o;
}

// 취소하면 null.
JNIEXPORT jfloatArray JNICALL Java_kr_voicecloneai_CbNative_speak(JNIEnv * env, jclass, jlong h, jbyteArray voice, jbyteArray text, jfloat guide,
                                                                  jfloat emotion, jlong seed, jint frames) {
    tts_runner_result r;
    try {
        tts_runner_params p;
        p.speaker_file = str(env, voice);
        p.text = str(env, text);
        p.lm_guidance = guide;
        p.emotion = emotion;
        p.sampling.seed = (uint32_t) (seed & 0x3fffffff);
        p.max_frames = frames;
        p.on_frame = [](int32_t n) { g_done = n; return !g_cancel.load(); };
        g_done = 0;
        const bool ok = tts_runner_run(reinterpret_cast<tts_runner_session *>(h), p, &r);
        if (g_cancel.load()) return nullptr;
        if (!ok) { fail(env, r.error); return nullptr; }
    } catch (const std::exception & e) { fail(env, e.what()); return nullptr; } catch (...) { fail(env, ""); return nullptr; }
    static const bool show = std::getenv("HQ_LOG") != nullptr;
    if (show) std::fprintf(stderr, "CB frames %d stop %s speaker %.0fms decode %.0fms total %.0fms\n", r.n_frames, r.stop_reason.c_str(), r.speaker_ms, r.decode_ms, r.total_ms);
    jfloatArray o = env->NewFloatArray((jsize) r.pcm.size());
    if (o) env->SetFloatArrayRegion(o, 0, (jsize) r.pcm.size(), r.pcm.data());
    return o;
}

}
