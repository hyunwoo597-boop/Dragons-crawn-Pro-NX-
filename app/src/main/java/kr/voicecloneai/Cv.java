package kr.voicecloneai;

import android.content.Context;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

import kr.voicecloneai.core.Dsp;
import kr.voicecloneai.core.Mood;
import kr.voicecloneai.core.Say;
import kr.voicecloneai.core.Wav;

/** 감정 연기 엔진(CosyVoice 3). 목소리를 복제하면서 감정과 세기를 정해 줄 수 있다. App.worker 스레드에서만 부른다(취소만 예외). */
final class Cv {
    static final int RATE = 24000;
    /** 말하는 모델, 그리고 목소리를 뽑을 때만 쓰는 분석 모델 둘. */
    static final String[] FILES = {"CosyVoice3-2512_Q8_0.gguf", "speech_tokenizer_v3.int8.onnx", "campplus.onnx"};
    static final long[] SIZES = {943933536L, 244237335L, 28303423L};
    private static final String HOME = "https://huggingface.co/Lourdle/Fun-CosyVoice3-0.5B-2512-GGUF/resolve/ab01740bbbfcc059fd748163787554f7c8977e64/";
    static final String[] URLS = {HOME + FILES[0], HOME + "frontend-onnx/" + FILES[1], HOME + "frontend-onnx/" + FILES[2]};
    /** 소리를 다듬는 횟수. 기본값(10)의 절반이라 거의 두 배 빠르고, 재 보니 발음과 감정은 같았다. */
    private static final int STEPS = 5;
    /** 들려줄 녹음의 길이(초). 길수록 문장마다 오래 걸리는데, 재 보니 4초와 7초의 닮은 정도가 같았다(0.67). */
    private static final double PROMPT = 4.5;

    private static boolean loaded;
    private static volatile boolean stop;
    private final App app;
    private long ctx;

    Cv(Context c) {
        app = (App) c.getApplicationContext();
    }

    private static byte[] u(String s) {
        return s.getBytes(StandardCharsets.UTF_8);
    }

    File file(int i) {
        return new File(app.engine.modelDir(), FILES[i]);
    }

    boolean installed() {
        for (int i = 0; i < FILES.length; i++) if (file(i).length() != SIZES[i]) return false;
        return true;
    }

    private void load() throws IOException {
        if (!installed()) throw new IOException("먼저 설정에서 감정 연기 모델을 설치하세요");
        synchronized (Cv.class) {
            if (!loaded) {
                System.loadLibrary("onnxruntime");   // 목소리를 뽑을 때 쓴다. 유사도 모델이 쓰는 것과 같은 파일
                System.loadLibrary(Asr.hasDot() ? "vccv_dot" : "vccv");
            }
            loaded = true;
        }
    }

    private void open() throws IOException {
        load();
        if (ctx != 0) return;
        app.engine.close();
        app.mt.close();
        app.asr.close();
        app.hq.close();
        app.cb.close();
        ctx = CvNative.open(u(file(0).getPath()), Asr.threads(), STEPS);
    }

    /** 녹음에서 목소리를 한 번만 뽑아 둔다. */
    private void ensure(VoiceStore.Voice v) throws IOException {
        if (v.cv().isFile()) return;
        Wav w = Wav.parse(VoiceStore.readFile(v.reference()));
        float[] x = Dsp.trimSilence(w.mono, w.sampleRate, 0.1);
        int most = (int) (PROMPT * w.sampleRate);
        if (x.length > most) {   // 조용한 곳에서 자르되 3초보다 짧아지지는 않게
            int at = Say.chunks(x, w.sampleRate, PROMPT).get(0)[1];
            x = Arrays.copyOf(x, at < 3 * w.sampleRate ? most : at);
        }
        if (x.length < w.sampleRate) throw new IOException("목소리 녹음이 너무 짧습니다");
        double p = Dsp.peak(x);
        if (p > 0) for (int i = 0; i < x.length; i++) x[i] *= (float) (0.7 / p);
        close();   // 분석 모델과 말하는 모델을 함께 올리지 않는다
        File t = new File(v.cv().getPath() + ".part");
        CvNative.voice(u(file(1).getPath()), u(file(2).getPath()), Dsp.resample(x, w.sampleRate, 16000), Dsp.resample(x, w.sampleRate, RATE),
                u(v.transcript.isEmpty() ? "." : v.transcript), u(t.getPath()));
        if (!t.renameTo(v.cv())) throw new IOException("목소리를 저장하지 못했습니다");
    }

    float[] speak(VoiceStore.Voice v, String text, long seed, Mood.Pick how) throws IOException, Engine.Cancelled {
        load();
        CvNative.cancel(false);
        stop = false;
        ensure(v);
        if (stop) throw new Engine.Cancelled();
        open();
        if (app.hq.ram() < 6_800_000_000L) app.asr.close();
        String say = text.trim().replaceAll("\\s+", " "), order = how == null ? "" : how.order();
        int n = Say.letters(say);
        float[] best = null;
        // 가끔 말을 빠뜨리거나 끝없이 늘어진다. 글자 수에 견주어 길이가 이상하면 다시 만든다
        for (int i = 0; i < 3; i++) {
            float[] y = CvNative.speak(ctx, u(v.cv().getPath()), u(say), u(order), (int) ((seed * 16 + i + 1) & 0x3fffffff));
            if (y == null || stop) throw new Engine.Cancelled();
            y = Dsp.trimSilence(y, RATE, 0.05);
            double s = y.length / (double) RATE;
            if (best == null || Math.abs(s - n * 0.19) < Math.abs(best.length / (double) RATE - n * 0.19)) best = y;
            if (s >= n * 0.08 && s <= n * 0.45 + 2) break;
        }
        if (best.length < RATE / 5) throw new IOException("소리가 만들어지지 않았습니다");
        return best;
    }

    static void cancel() {
        synchronized (Cv.class) {
            stop = true;
            if (loaded) CvNative.cancel(true);
        }
    }

    void close() {
        if (ctx != 0) CvNative.close(ctx);
        ctx = 0;
    }
}
