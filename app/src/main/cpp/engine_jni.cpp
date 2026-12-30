// 앱(Java)과 NeuTTS C API를 잇는다. 문자열은 UTF-8 바이트로 주고받는다(한글, 이모지 안전).
#include <jni.h>
#include <atomic>
#include <string>
#include "neutts.h"

namespace {
std::atomic<bool> g_cancel{false};

struct Bytes {   // byte[] -> std::string
    std::string s;
    bool null;
    Bytes(JNIEnv * env, jbyteArray a) : null(a == nullptr) {
        if (null) return;
        const jsize n = env->GetArrayLength(a);
        s.resize((size_t) n);
        if (n > 0) env->GetByteArrayRegion(a, 0, n, reinterpret_cast<jbyte *>(&s[0]));
    }
    const char * c() const { return null ? nullptr : s.c_str(); }
};

void fail(JNIEnv * env, neutts_status st) {
    if (env->ExceptionCheck()) return;
    const char * e = neutts_last_error();
    const std::string msg = e ? e : "";
    jclass cls = env->FindClass("kr/voicecloneai/Engine$Failure");
    if (!cls) return;
    jmethodID ctor = env->GetMethodID(cls, "<init>", "(I[B)V");
    jbyteArray b = env->NewByteArray((jsize) msg.size());
    if (!ctor || !b) return;
    env->SetByteArrayRegion(b, 0, (jsize) msg.size(), reinterpret_cast<const jbyte *>(msg.data()));
    jobject ex = env->NewObject(cls, ctor, (jint) st, b);
    if (ex) env->Throw(static_cast<jthrowable>(ex));
}

int on_audio(const float *, size_t, void *) { return g_cancel.load() ? 0 : 1; }
}  // namespace

extern "C" {

JNIEXPORT jstring JNICALL Java_kr_voicecloneai_Engine_nVersion(JNIEnv * env, jclass) {
    return env->NewStringUTF(neutts_version());
}

JNIEXPORT jlong JNICALL Java_kr_voicecloneai_Engine_nOpen(JNIEnv * env, jclass, jbyteArray backbone, jbyteArray decoder,
                                                          jbyteArray data, jint threads) {
    Bytes b(env, backbone), d(env, decoder), dir(env, data);
    neutts_options o = neutts_options_default();
    o.data_dir = dir.c();
    o.n_threads = threads;
    o.telemetry = 0;
    neutts_model * m = nullptr;
    const neutts_status st = neutts_model_open(b.c(), d.c(), &o, &m);
    if (st != NEUTTS_OK) { fail(env, st); return 0; }
    return reinterpret_cast<jlong>(m);
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_Engine_nClose(JNIEnv *, jclass, jlong m) {
    if (m) neutts_model_close(reinterpret_cast<neutts_model *>(m));
}

JNIEXPORT jint JNICALL Java_kr_voicecloneai_Engine_nCreateVoice(JNIEnv * env, jclass, jlong m, jbyteArray encoder,
                                                                jfloatArray samples, jint rate, jbyteArray transcript,
                                                                jbyteArray lang, jbyteArray out) {
    Bytes e(env, encoder), t(env, transcript), l(env, lang), o(env, out);
    const jsize n = env->GetArrayLength(samples);
    jfloat * x = env->GetFloatArrayElements(samples, nullptr);
    if (!x) return 0;
    uint32_t warn = 0;
    const neutts_status st = neutts_voice_create_ex(reinterpret_cast<neutts_model *>(m), e.c(), x, (size_t) n, rate, t.c(),
                                                    l.c(), o.c(), &warn);
    env->ReleaseFloatArrayElements(samples, x, JNI_ABORT);
    if (st != NEUTTS_OK) { fail(env, st); return 0; }
    return (jint) warn;
}

JNIEXPORT jlong JNICALL Java_kr_voicecloneai_Engine_nOpenVoice(JNIEnv * env, jclass, jlong m, jbyteArray path,
                                                               jbyteArray transcript, jbyteArray lang) {
    Bytes p(env, path), t(env, transcript), l(env, lang);
    neutts_voice * v = nullptr;
    const neutts_status st = neutts_voice_open(reinterpret_cast<neutts_model *>(m), p.c(), t.c(), l.c(), &v);
    if (st != NEUTTS_OK) { fail(env, st); return 0; }
    return reinterpret_cast<jlong>(v);
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_Engine_nCloseVoice(JNIEnv *, jclass, jlong v) {
    if (v) neutts_voice_close(reinterpret_cast<neutts_voice *>(v));
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_Engine_nCancel(JNIEnv *, jclass, jboolean on) { g_cancel = on == JNI_TRUE; }

JNIEXPORT void JNICALL Java_kr_voicecloneai_Engine_nStrength(JNIEnv *, jclass, jlong m, jdouble strength) {
    neutts_model_voice_strength(reinterpret_cast<neutts_model *>(m), strength);
}

// 취소되면 null을 돌려준다.
JNIEXPORT jfloatArray JNICALL Java_kr_voicecloneai_Engine_nSpeak(JNIEnv * env, jclass, jlong m, jlong v, jbyteArray text,
                                                                 jbyteArray lang, jlong seed) {
    Bytes t(env, text), l(env, lang);
    neutts_stream_options so = neutts_stream_options_default();
    so.sentences = 1;
    neutts_audio * a = nullptr;
    const neutts_status st = neutts_synthesize_stream_ex(reinterpret_cast<neutts_model *>(m),
                                                         reinterpret_cast<neutts_voice *>(v), t.c(), l.c(),
                                                         (uint64_t) seed, &so, on_audio, nullptr, nullptr, nullptr, &a);
    if (g_cancel.load()) { if (a) neutts_audio_free(a); return nullptr; }
    if (st != NEUTTS_OK || !a) { if (a) neutts_audio_free(a); fail(env, st); return nullptr; }
    size_t n = 0;
    const float * pcm = neutts_audio_samples(a, &n);
    jfloatArray out = env->NewFloatArray((jsize) n);
    if (out && n) env->SetFloatArrayRegion(out, 0, (jsize) n, pcm);
    neutts_audio_free(a);
    return out;
}

}  // extern "C"
