// 고품질 음성 엔진: qwentts.cpp를 Java에 잇는다. 소리는 모두 24kHz mono.
#include <jni.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "qwen.h"

namespace {
std::atomic<bool> g_cancel{false};
std::atomic<int> g_done{0};   // 지금 문장에서 만든 샘플 수
bool stop(void *) { return g_cancel.load(); }
bool chunk(const float * x, int n, void * to) {   // 엔진의 작업 스레드에서 불린다
    std::vector<float> * v = static_cast<std::vector<float> *>(to);
    v->insert(v->end(), x, x + n);
    g_done = (int) v->size();
    return !g_cancel.load();
}
void quiet(enum qt_log_level, const char * s, void *) {
    static const bool show = std::getenv("HQ_LOG") != nullptr;   // 빌드 서버에서 재어 볼 때만
    if (show) std::fprintf(stderr, "%s\n", s);
}

std::string str(JNIEnv * env, jbyteArray a) {
    std::string s((size_t) env->GetArrayLength(a), '\0');
    env->GetByteArrayRegion(a, 0, (jsize) s.size(), reinterpret_cast<jbyte *>(&s[0]));
    return s;
}
void fail(JNIEnv * env) {
    const char * m = qt_last_error();
    env->ThrowNew(env->FindClass("java/io/IOException"), m && *m ? m : "HQ engine error");
}

jfloatArray run(JNIEnv * env, jlong h, qt_tts_params & p) {
    p.cancel = stop;
    // 조각조각 이어서 푼다. 한꺼번에 풀면 조각마다 앞의 144칸을 다시 풀어 몇 배로 느려진다
    std::vector<float> pcm;
    p.on_chunk = chunk;
    p.on_chunk_user_data = &pcm;
    g_done = 0;
    qt_audio a;
    std::memset(&a, 0, sizeof a);
    const qt_status st = qt_synthesize(reinterpret_cast<qt_context *>(h), &p, &a);
    if (st == QT_STATUS_CANCELLED || g_cancel.load()) { qt_audio_free(&a); return nullptr; }
    if (st != QT_STATUS_OK) { fail(env); return nullptr; }
    qt_audio_free(&a);
    jfloatArray o = env->NewFloatArray((jsize) pcm.size());
    if (o) env->SetFloatArrayRegion(o, 0, (jsize) pcm.size(), pcm.data());
    return o;
}
}

extern "C" {

JNIEXPORT jlong JNICALL Java_kr_voicecloneai_HqNative_open(JNIEnv * env, jclass, jbyteArray talker, jbyteArray codec) {
    qt_log_set(quiet, nullptr);
    const std::string t = str(env, talker), c = str(env, codec);
    qt_init_params p;
    qt_init_default_params(&p);
    p.talker_path = t.c_str();
    p.codec_path = c.c_str();
    qt_context * q = qt_init(&p);
    if (!q) fail(env);
    return reinterpret_cast<jlong>(q);
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_HqNative_close(JNIEnv *, jclass, jlong h) { qt_free(reinterpret_cast<qt_context *>(h)); }

JNIEXPORT void JNICALL Java_kr_voicecloneai_HqNative_cancel(JNIEnv *, jclass, jboolean on) { g_cancel = on == JNI_TRUE; }

// 지금 만드는 문장에서 이미 만든 길이(샘플 수). 아무 스레드에서나 불러도 된다.
JNIEXPORT jint JNICALL Java_kr_voicecloneai_HqNative_done(JNIEnv *, jclass) { return g_done; }

// 녹음에서 음색(speaker, 실수)과 소리 부호(codes, 정수)를 뽑는다. int[]{speaker 길이, 부호 줄 수, 부호 칸 수, speaker 비트들..., 부호들...}
JNIEXPORT jintArray JNICALL Java_kr_voicecloneai_HqNative_extract(JNIEnv * env, jclass, jlong h, jfloatArray pcm, jboolean speaker_only) {
    const jsize n = env->GetArrayLength(pcm);
    std::vector<float> x((size_t) n);
    env->GetFloatArrayRegion(pcm, 0, n, x.data());
    qt_voice_ref r;
    std::memset(&r, 0, sizeof r);
    qt_context * q = reinterpret_cast<qt_context *>(h);
    if ((speaker_only ? qt_extract_speaker(q, x.data(), n, &r) : qt_extract_voice_ref(q, x.data(), n, &r)) != QT_STATUS_OK) { fail(env); return nullptr; }
    const int m = r.num_codebooks * r.ref_T;
    std::vector<jint> o((size_t) (3 + r.ref_spk_dim + m));
    o[0] = r.ref_spk_dim; o[1] = r.num_codebooks; o[2] = r.ref_T;
    std::memcpy(&o[3], r.ref_spk_emb, sizeof(float) * (size_t) r.ref_spk_dim);
    if (m > 0) std::memcpy(&o[(size_t) (3 + r.ref_spk_dim)], r.ref_codes, sizeof(int32_t) * (size_t) m);
    qt_voice_ref_free(&r);
    jintArray a = env->NewIntArray((jsize) o.size());
    if (a) env->SetIntArrayRegion(a, 0, (jsize) o.size(), o.data());
    return a;
}

// voice는 extract가 돌려준 꼴. 취소하면 null.
JNIEXPORT jfloatArray JNICALL Java_kr_voicecloneai_HqNative_speak(JNIEnv * env, jclass, jlong h, jintArray voice, jbyteArray said,
                                                                  jbyteArray text, jlong seed, jint frames) {
    std::vector<jint> v((size_t) env->GetArrayLength(voice));
    env->GetIntArrayRegion(voice, 0, (jsize) v.size(), v.data());
    const std::string s = str(env, said), t = str(env, text);
    if (v.size() < 4 || v[0] <= 0 || v[1] < 0 || v[2] < 0 || v.size() != 3 + (size_t) v[0] + (size_t) v[1] * (size_t) v[2]) {
        env->ThrowNew(env->FindClass("java/io/IOException"), "voice file");
        return nullptr;
    }
    std::vector<float> spk((size_t) v[0]);
    std::memcpy(spk.data(), &v[3], sizeof(float) * spk.size());
    qt_tts_params p;
    qt_tts_default_params(&p);
    p.text = t.c_str();
    p.lang = "korean";
    p.seed = seed;
    p.max_new_tokens = frames;
    p.ref_spk_emb = spk.data();
    p.ref_spk_dim = v[0];
    if (v[1] > 0 && v[2] > 0) {   // 들려줄 소리가 없으면 음색만으로 말한다
        p.ref_codes = reinterpret_cast<const int32_t *>(&v[(size_t) (3 + v[0])]);
        p.ref_T = v[2];
        p.ref_text = s.c_str();
    }
    return run(env, h, p);
}

// 모델에 든 목소리로, 지시한 대로 말한다.
JNIEXPORT jfloatArray JNICALL Java_kr_voicecloneai_HqNative_act(JNIEnv * env, jclass, jlong h, jbyteArray speaker, jbyteArray instruct,
                                                                jbyteArray text, jlong seed, jint frames) {
    const std::string v = str(env, speaker), i = str(env, instruct), t = str(env, text);
    qt_tts_params p;
    qt_tts_default_params(&p);
    p.text = t.c_str();
    p.lang = "korean";
    p.seed = seed;
    p.max_new_tokens = frames;
    if (!v.empty()) p.speaker = v.c_str();
    if (!i.empty()) p.instruct = i.c_str();
    return run(env, h, p);
}

}  // extern "C"
