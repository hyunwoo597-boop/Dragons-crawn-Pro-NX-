// 번역: llama.cpp를 Java에 잇는다. 앞부분(지시문과 예문)은 한 번만 계산해 두고 문장마다 다시 쓴다.
#include <jni.h>
#include <atomic>
#include <string>
#include <vector>
#include "llama.h"

namespace {
std::atomic<bool> g_cancel{false};
void quiet(enum ggml_log_level, const char *, void *) {}
bool stop(void *) { return g_cancel.load(); }

struct Mt {
    llama_model * model = nullptr;
    llama_context * ctx = nullptr;
    const llama_vocab * vocab = nullptr;
    std::string head;          // 지금 메모리에 올라 있는 앞부분
    int n_head = 0;
    std::vector<bool> banned;  // 한국어 대사에 나오면 안 되는 글자가 든 토큰
};

std::string piece(const llama_vocab * v, llama_token t) {
    char b[256];
    const int n = llama_token_to_piece(v, t, b, sizeof b, 0, false);
    return n > 0 ? std::string(b, (size_t) n) : std::string();
}

// 로마자, 한자, 가나, 키릴 문자 등. 한글과 숫자, 문장 부호는 둔다.
bool foreign(const std::string & s) {
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char) s[i];
        if (c < 0x80) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return true;
            ++i;
            continue;
        }
        const int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (len == 1 || i + (size_t) len > s.size()) return false;   // 글자 조각
        unsigned u = c & (0xFF >> (len + 1));
        for (int k = 1; k < len; ++k) u = (u << 6) | ((unsigned char) s[i + (size_t) k] & 0x3F);
        const bool hangul = (u >= 0xAC00 && u <= 0xD7A3) || (u >= 0x1100 && u <= 0x11FF) || (u >= 0x3130 && u <= 0x318F);
        const bool mark = (u >= 0x2000 && u <= 0x206F) || (u >= 0x3000 && u <= 0x3020) || u == 0xB7 || u == 0xD7;
        if (!hangul && !mark) return true;
        i += (size_t) len;
    }
    return false;
}

std::vector<llama_token> tokens(const llama_vocab * v, const std::string & s, bool special) {
    std::vector<llama_token> t(s.size() + 8);
    const int n = llama_tokenize(v, s.data(), (int) s.size(), t.data(), (int) t.size(), false, special);
    t.resize(n > 0 ? (size_t) n : 0);
    return t;
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
bool feed(llama_context * c, std::vector<llama_token> & t) {
    const int step = (int) llama_n_batch(c);
    for (int i = 0; i < (int) t.size(); i += step)
        if (llama_decode(c, llama_batch_get_one(t.data() + i, std::min(step, (int) t.size() - i))) != 0) return false;
    return true;
}
#pragma GCC diagnostic pop

std::string str(JNIEnv * env, jbyteArray a) {
    std::string s((size_t) env->GetArrayLength(a), '\0');
    env->GetByteArrayRegion(a, 0, (jsize) s.size(), reinterpret_cast<jbyte *>(&s[0]));
    return s;
}
}

extern "C" {

JNIEXPORT jlong JNICALL Java_kr_voicecloneai_MtNative_open(JNIEnv * env, jclass, jbyteArray path, jint threads, jboolean fast) {
    llama_log_set(quiet, nullptr);
    llama_backend_init();
    llama_model_params mp = llama_model_default_params();
    mp.n_gpu_layers = 0;
    mp.use_extra_bufts = fast == JNI_TRUE;   // 빠르지만 메모리를 더 쓴다
    Mt * m = new Mt();
    m->model = llama_model_load_from_file(str(env, path).c_str(), mp);
    if (!m->model) { delete m; return 0; }
    llama_context_params cp = llama_context_default_params();
    cp.n_ctx = 2048;
    cp.n_batch = cp.n_ubatch = 256;
    cp.n_threads = cp.n_threads_batch = threads;
    cp.abort_callback = stop;
    m->ctx = llama_init_from_model(m->model, cp);
    if (!m->ctx) { llama_model_free(m->model); delete m; return 0; }
    m->vocab = llama_model_get_vocab(m->model);
    const int n = llama_vocab_n_tokens(m->vocab);
    m->banned.resize((size_t) n);
    for (int i = 0; i < n; ++i)
        m->banned[(size_t) i] = !llama_vocab_is_eog(m->vocab, i) && (llama_vocab_is_control(m->vocab, i) || foreign(piece(m->vocab, i)));
    return reinterpret_cast<jlong>(m);
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_MtNative_close(JNIEnv *, jclass, jlong h) {
    Mt * m = reinterpret_cast<Mt *>(h);
    if (!m) return;
    llama_free(m->ctx);
    llama_model_free(m->model);
    delete m;
}

JNIEXPORT void JNICALL Java_kr_voicecloneai_MtNative_cancel(JNIEnv *, jclass, jboolean on) { g_cancel = on == JNI_TRUE; }

// head + text + tail 뒤에 올 한 줄을 만든다. text 안의 특수 표시는 글자로만 읽는다. 취소나 실패는 null.
JNIEXPORT jbyteArray JNICALL Java_kr_voicecloneai_MtNative_run(JNIEnv * env, jclass, jlong h, jbyteArray jhead, jbyteArray jtext,
                                                              jbyteArray jtail) {
    Mt * m = reinterpret_cast<Mt *>(h);
    llama_memory_t mem = llama_get_memory(m->ctx);
    const std::string head = str(env, jhead);
    if (head != m->head) {
        llama_memory_clear(mem, true);
        m->head.clear();
        std::vector<llama_token> t = tokens(m->vocab, head, true);
        if (t.empty() || (int) t.size() > 1400 || !feed(m->ctx, t)) return nullptr;
        m->head = head;
        m->n_head = (int) t.size();
    }
    std::string out;
    bool ok = true;
    std::vector<llama_token> t = tokens(m->vocab, str(env, jtext), false), tail = tokens(m->vocab, str(env, jtail), true);
    if (t.size() > 250) t.resize(250);
    const int most = std::min(300, (int) t.size() * 3 + 40), n_vocab = llama_vocab_n_tokens(m->vocab);
    t.insert(t.end(), tail.begin(), tail.end());
    ok = feed(m->ctx, t);
    for (int k = 0; ok && k < most; ++k) {
        const float * l = llama_get_logits_ith(m->ctx, -1);
        llama_token best = -1;
        for (int i = 0; i < n_vocab; ++i)
            if (!m->banned[(size_t) i] && (best < 0 || l[i] > l[best])) best = i;
        if (best < 0 || llama_vocab_is_eog(m->vocab, best)) break;
        const std::string p = piece(m->vocab, best);
        const size_t nl = p.find('\n');
        out += p.substr(0, nl);
        if (nl != std::string::npos && !out.empty()) break;
        std::vector<llama_token> one{best};
        ok = feed(m->ctx, one);
    }
    // 앞부분만 남긴다. 중간에 멈췄으면 처음부터 다시 올린다.
    if (!ok || !llama_memory_seq_rm(mem, -1, m->n_head, -1)) {
        llama_memory_clear(mem, true);
        m->head.clear();
    }
    if (!ok || g_cancel.load()) return nullptr;
    jbyteArray b = env->NewByteArray((jsize) out.size());
    if (b) env->SetByteArrayRegion(b, 0, (jsize) out.size(), reinterpret_cast<const jbyte *>(out.data()));
    return b;
}

}  // extern "C"
