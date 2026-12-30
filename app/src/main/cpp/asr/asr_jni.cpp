// 받아쓰기: whisper.cpp를 Java에 잇는다. 모델은 APK의 assets에서 바로 읽는다.
#include <jni.h>
#include <atomic>
#include <cstring>
#include <string>
#include "whisper.h"
#ifdef __ANDROID__
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#endif

namespace {
std::atomic<bool> g_cancel{false};
void quiet(enum ggml_log_level, const char *, void *) {}
bool stop(void *) { return g_cancel.load(); }
}

extern "C" {

JNIEXPORT jlong JNICALL Java_kr_voicecloneai_Asr_nOpen(JNIEnv * env, jclass, jobject assets, jstring name) {
    whisper_log_set(quiet, nullptr);
    whisper_context_params p = whisper_context_default_params();
    p.use_gpu = false;
    const char * n = env->GetStringUTFChars(name, nullptr);
    whisper_context * c = nullptr;
#ifdef __ANDROID__
    AAsset * a = AAssetManager_open(AAssetManager_fromJava(env, assets), n, AASSET_MODE_STREAMING);
    if (a) {
        whisper_model_loader l;
        l.context = a;
        l.read = [](void * ctx, void * out, size_t size) -> size_t {
            size_t done = 0;
            while (done < size) {
                const int k = AAsset_read(static_cast<AAsset *>(ctx), static_cast<char *>(out) + done, size - done);
                if (k <= 0) break;
                done += (size_t) k;
            }
            return done;
        };
        l.eof = [](void * ctx) -> bool { return AAsset_getRemainingLength64(static_cast<AAsset *>(ctx)) <= 0; };
        l.close = [](void *) {};
        c = whisper_init_with_params(&l, p);
        AAsset_close(a);
    }
#else
    (void) assets;
    c = whisper_init_from_file_with_params(n, p);
#endif
    env->ReleaseStringUTFChars(name, n);
    return reinterpret_cast<jlong>(c);
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_Asr_nClose(JNIEnv *, jclass, jlong c) {
    if (c) whisper_free(reinterpret_cast<whisper_context *>(c));
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_Asr_nCancel(JNIEnv *, jclass, jboolean on) { g_cancel = on == JNI_TRUE; }

// 16kHz mono. "언어\n말이 없을 확률\n받아쓴 글"을 UTF-8 바이트로 돌려준다. 취소나 실패는 null. lang이 null이면 언어를 스스로 고른다.
JNIEXPORT jbyteArray JNICALL Java_kr_voicecloneai_Asr_nRun(JNIEnv * env, jclass, jlong h, jfloatArray pcm, jstring lang,
                                                          jint threads) {
    whisper_context * c = reinterpret_cast<whisper_context *>(h);
    whisper_full_params p = whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
    p.beam_search.beam_size = 5;
    p.n_threads = threads;
    p.print_progress = p.print_realtime = p.print_timestamps = p.print_special = false;
    p.no_context = true;
    p.no_timestamps = true;
    p.suppress_nst = true;
    p.translate = false;
    std::string l = "auto";
    if (lang) {
        const char * s = env->GetStringUTFChars(lang, nullptr);
        l = s;
        env->ReleaseStringUTFChars(lang, s);
    }
    p.language = l.c_str();
    p.detect_language = false;
    p.abort_callback = stop;
    p.abort_callback_user_data = nullptr;
    const jsize n = env->GetArrayLength(pcm);
    jfloat * x = env->GetFloatArrayElements(pcm, nullptr);
    if (!x) return nullptr;
    const int st = whisper_full(c, p, x, n);
    env->ReleaseFloatArrayElements(pcm, x, JNI_ABORT);
    if (st != 0 || g_cancel.load()) return nullptr;
    const char * code = whisper_lang_str(whisper_full_lang_id(c));
    const float quiet_p = whisper_full_n_segments(c) > 0 ? whisper_full_get_segment_no_speech_prob(c, 0) : 1.0f;
    std::string out = std::string(code ? code : "") + "\n" + std::to_string((int) (quiet_p * 1000)) + "\n";
    for (int i = 0; i < whisper_full_n_segments(c); ++i) out += whisper_full_get_segment_text(c, i);
    jbyteArray b = env->NewByteArray((jsize) out.size());
    if (b) env->SetByteArrayRegion(b, 0, (jsize) out.size(), reinterpret_cast<const jbyte *>(out.data()));
    return b;
}

}  // extern "C"
