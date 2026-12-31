package kr.voicecloneai;

import android.content.Context;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.List;

import kr.voicecloneai.core.Dsp;
import kr.voicecloneai.core.Say;
import kr.voicecloneai.core.Wav;

/** 자연스러운 목소리 엔진(Chatterbox 다국어). 발음이 한국 사람에 가깝고 감정 세기를 고를 수 있다. App.worker 스레드에서만 부른다(취소만 예외). */
final class Cb {
    static final int RATE = 24000;
    static final String[] FILES = {"chatterbox-mtl-q8_0.gguf", "codec-q8_0.gguf"};
    static final long[] SIZES = {537750272L, 318985600L};
    static final String URL = "https://huggingface.co/BricksDisplay/Chatterbox-Multilingual-TTS-GGUF/resolve/fe6b7d973a511d869b2a11ccd1d06d3d2483f0b3/";
    /** 차분, 보통, 강하게. 감정을 키우면 말이 빨라져, 문장을 따르는 세기를 낮춰 맞춘다. */
    private static final float[] EMOTION = {0.35f, 0.6f, 0.9f}, GUIDE = {0.5f, 0.4f, 0.3f};
    static final String[] FEEL = {"차분", "보통", "강하게"};

    private static boolean loaded;
    private static volatile boolean stop;
    private static volatile int before;   // 앞 조각들에서 만든 칸 수
    private final App app;
    private long ctx;

    Cb(Context c) {
        app = (App) c.getApplicationContext();
    }

    private static byte[] u(String s) {
        return s.getBytes(StandardCharsets.UTF_8);
    }

    File file(int i) {
        return new File(app.engine.modelDir(), FILES[i]);
    }

    boolean installed() {
        return file(0).length() == SIZES[0] && file(1).length() == SIZES[1];
    }

    /** 지금 만드는 문장에서 이미 만든 길이(초). */
    static double done() {
        synchronized (Cb.class) {
            return loaded ? (before + CbNative.done()) / 25.0 : 0;
        }
    }

    private void open() throws IOException {
        if (!installed()) throw new IOException("먼저 설정에서 자연스러운 목소리 모델을 설치하세요");
        synchronized (Cb.class) {
            if (!loaded) {
                String s = Asr.hasDot() ? "vccb_dot" : "vccb";
                System.loadLibrary(s + "lm");
                System.loadLibrary(s);
            }
            loaded = true;
        }
        if (ctx != 0) return;
        app.engine.close();
        app.mt.close();
        app.asr.close();
        app.hq.close();
        ctx = CbNative.open(u(file(0).getPath()), u(file(1).getPath()), Asr.threads(), 0, 0);
    }

    /** 목소리를 뽑을 때 들려줄 소리. 소리의 결은 앞 10초에서, 목소리의 특징은 전체에서 뽑는다. */
    private float[] reference(VoiceStore.Voice v) throws IOException {
        Wav w = Wav.parse(VoiceStore.readFile(v.reference()));
        float[] x = Dsp.resample(w.mono, w.sampleRate, RATE);
        if (v.more().isFile()) {
            Wav m = Wav.parse(VoiceStore.readFile(v.more()));
            x = join(x, Dsp.resample(m.mono, m.sampleRate, RATE));
        }
        return x;
    }

    private static float[] join(float[] a, float[] b) {
        int at = a.length + RATE / 4;
        float[] o = Arrays.copyOf(a, at + b.length);
        System.arraycopy(b, 0, o, at, b.length);
        return o;
    }

    /** 원본 대사 하나. 그 대사를 어떤 말투로 했는지 따라가게 한다. */
    static final class Line {
        private final float[] pcm;
        private File voice;
        private boolean ready;

        Line(Wav w) {
            pcm = Dsp.trimSilence(Dsp.resample(w.mono, w.sampleRate, RATE), RATE, 0.05);
        }
    }

    private void prepare(VoiceStore.Voice v, Line l) throws IOException {
        l.ready = true;
        float[] x = l.pcm.length > 5 * RATE ? Arrays.copyOf(l.pcm, 5 * RATE) : l.pcm;
        if (x.length < RATE * 4 / 5 || Dsp.looksLikeNoise(x)) return;
        if (app.similarity.score(v, x, RATE) < 0.40) return;   // 다른 사람이 한 말이다. 너무 짧아 잴 수 없으면(NaN) 쓴다
        File f = new File(app.getCacheDir(), "line.cb");
        CbNative.voice(ctx, join(x, reference(v)), RATE, u(f.getPath()));
        l.voice = f;
    }

    float[] speak(VoiceStore.Voice v, String text, long seed, int feel, Line line) throws IOException, Engine.Cancelled {
        open();
        CbNative.cancel(false);
        stop = false;
        before = 0;
        if (app.hq.ram() < 6_800_000_000L) app.asr.close();   // 메모리가 적은 폰에서는 받아쓰기 모델과 함께 올리지 않는다
        if (!v.cb().isFile()) {
            File t = new File(v.cb().getPath() + ".part");
            CbNative.voice(ctx, reference(v), RATE, u(t.getPath()));
            if (!t.renameTo(v.cb())) throw new IOException("목소리를 저장하지 못했습니다");
        }
        if (line != null && !line.ready) prepare(v, line);
        File voice = line != null && line.voice != null ? line.voice : v.cb();
        List<String> l = Say.pieces(text);
        float[] all = null;
        for (int i = 0; i < l.size(); i++) {
            if (stop) throw new Engine.Cancelled();
            String p = l.get(i);
            float[] y = CbNative.speak(ctx, u(voice.getPath()), u(Say.korean(p)), GUIDE[feel], EMOTION[feel], seed * 16 + i + 1,
                    Math.min(700, 60 + 10 * Say.letters(p)));
            if (y == null) throw new Engine.Cancelled();
            before += CbNative.done();
            y = l.size() > 1 ? Dsp.trimSilence(y, RATE, 0.05) : y;
            all = all == null ? y : join(all, y);
        }
        if (all == null || all.length < RATE / 5) throw new IOException("소리가 만들어지지 않았습니다");
        return all;
    }

    static void cancel() {
        synchronized (Cb.class) {
            stop = true;
            if (loaded) CbNative.cancel(true);
        }
    }

    void close() {
        if (ctx != 0) CbNative.close(ctx);
        ctx = 0;
    }
}
