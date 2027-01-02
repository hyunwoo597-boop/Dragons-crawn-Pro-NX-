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
    /**
     * 말투를 어디서 가져올지. 외국어 원본을 따라 하게 하면 그 나라 억양까지 따라온다.
     * 그래서 음색만 고른 목소리에서 뽑고, 말투는 한국 사람의 소리에서 뽑는 것이 기본이다.
     */
    static final String[] TONE = {"한국말투", "내 말투", "원본 따라"};
    static final int KOREAN = 0, MINE = 1, FOLLOW = 2;
    /** 문장을 따르는 세기. 높이면 말이 빨라진다. */
    private static final float GUIDE = 0.3f;
    /** 감정 세기. 한국말투와 함께 쓰면 0.8에서 억양이 더 살고 발음도 낫다. */
    private static final float EMOTION = 0.5f, LIVELY = 0.8f;
    /** 소리를 다듬는 횟수. 기본값(6)의 절반이라 빠르고, 재 보니 품질은 같다(닮음 0.66 → 0.65). */
    private static final int STEPS = 3;
    /** 원본 소리를 들려줄 길이(초). 0이면 10초 모두. 5초로 줄이면 더 빠르지만 덜 닮는다(0.61). */
    private static final float PROMPT = 0;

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
        app.cv.close();
        app.hq.close();
        ctx = CbNative.open(u(file(0).getPath()), u(file(1).getPath()), Asr.threads(), STEPS, PROMPT);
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

    /** 원본 대사 하나. 그 대사의 말투를 따라가게 한다. */
    static final class Line {
        private final float[] pcm;
        private File voice;
        private float[] print;
        private boolean ready;

        Line(Wav w) {
            pcm = Dsp.trimSilence(Dsp.resample(w.mono, w.sampleRate, RATE), RATE, 0.05);
        }
    }

    private void prepare(VoiceStore.Voice v, Line l) throws IOException {
        l.ready = true;
        float[] x = l.pcm.length > 10 * RATE ? Arrays.copyOf(l.pcm, 10 * RATE) : l.pcm;
        if (x.length < RATE * 4 / 5 || Dsp.looksLikeNoise(x)) return;
        // 소리를 지르면 같은 사람도 다르게 들린다. 분명히 다른 사람일 때만 뺀다. 너무 짧아 잴 수 없으면(NaN) 쓴다
        if (app.similarity.score(v, x, RATE) < 0.20) return;
        // 말투는 앞 6초에서 뽑으므로 짧은 대사는 되풀이해 채운다
        float[] y = x;
        for (int i = 1; i < 5 && y.length < 6.2 * RATE; i++) y = join(y, x);
        y = join(y, reference(v));
        File f = new File(app.getCacheDir(), "line.cb");
        CbNative.voice(ctx, y, RATE, u(f.getPath()));
        l.voice = f;
        l.print = app.similarity.print(y, RATE);
    }

    /** 원본 대사를 따라 만들었으면 그 대사와도 견준다. 고른 목소리하고만 견주면 감정이 빠진 것을 고르게 된다. */
    double like(VoiceStore.Voice v, float[] pcm, Line l) throws IOException {
        double a = app.similarity.score(v, pcm, RATE);
        if (l == null || l.print == null) return a;
        double b = app.similarity.score(l.print, 11000, pcm, RATE);
        return Double.isNaN(a) || Double.isNaN(b) ? a : (a + b) / 2;
    }

    /** 사용자가 녹음해 둔 말투 견본. */
    File mine() {
        return new File(app.getFilesDir(), "my-tone.wav");
    }

    private byte[] sample(boolean mine) throws IOException {
        if (mine) return VoiceStore.readFile(mine());
        try (java.io.InputStream in = app.getAssets().open("tone_ko.wav")) {
            java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream();
            byte[] b = new byte[1 << 16];
            int n;
            while ((n = in.read(b)) > 0) o.write(b, 0, n);
            return o.toByteArray();
        }
    }

    private File styled(VoiceStore.Voice v, boolean mine) throws IOException {
        File f = v.styled(mine);
        if (f.isFile() && (!mine || f.lastModified() >= mine().lastModified())) return f;
        Wav w = Wav.parse(sample(mine));
        float[] x = Dsp.trimSilence(Dsp.resample(w.mono, w.sampleRate, RATE), RATE, 0.05), y = x;
        for (int i = 1; i < 6 && y.length < 6.4 * RATE; i++) y = join(y, x);   // 말투는 앞 6초에서 뽑는다
        File t = new File(f.getPath() + ".part");
        CbNative.style(ctx, u(v.cb().getPath()), y, RATE, u(t.getPath()));
        if (!t.renameTo(f)) throw new IOException("목소리를 저장하지 못했습니다");
        return f;
    }

    /** line은 원본 대사. 말투가 FOLLOW일 때만 쓴다. */
    float[] speak(VoiceStore.Voice v, String text, long seed, Line line, int tone) throws IOException, Engine.Cancelled {
        open();
        CbNative.cancel(false);
        stop = false;
        before = 0;
        if (app.hq.ram() < 6_800_000_000L) app.asr.close();   // 메모리가 적은 폰에서는 받아쓰기 모델과 함께 올리지 않는다
        ensure(v);
        if (line == null && tone == FOLLOW) tone = KOREAN;   // 따라 할 원본이 없다
        if (tone != FOLLOW) line = null;
        if (line != null && !line.ready) prepare(v, line);
        boolean own = v.lang.equals("ko") && tone != MINE;   // 한국 사람의 목소리는 그 사람의 말투가 가장 낫다
        File voice = line != null && line.voice != null ? line.voice : tone == FOLLOW || own ? v.cb() : styled(v, tone == MINE && mine().isFile());
        float emotion = tone == FOLLOW || own ? EMOTION : LIVELY;
        List<String> l = Say.pieces(text);
        float[] all = null;
        for (int i = 0; i < l.size(); i++) {
            if (stop) throw new Engine.Cancelled();
            String p = l.get(i);
            float[] y = CbNative.speak(ctx, u(voice.getPath()), u(Say.korean(p)), GUIDE, emotion, seed * 16 + i + 1,
                    Math.min(700, 60 + 10 * Say.letters(p)));
            if (y == null) throw new Engine.Cancelled();
            before += CbNative.done();
            y = l.size() > 1 ? Dsp.trimSilence(y, RATE, 0.05) : y;
            all = all == null ? y : join(all, y);
        }
        if (all == null || all.length < RATE / 5) throw new IOException("소리가 만들어지지 않았습니다");
        return all;
    }

    private void ensure(VoiceStore.Voice v) throws IOException {
        if (v.cb().isFile()) return;
        File t = new File(v.cb().getPath() + ".part");
        CbNative.voice(ctx, reference(v), RATE, u(t.getPath()));
        if (!t.renameTo(v.cb())) throw new IOException("목소리를 저장하지 못했습니다");
    }

    /** 누가 말한 소리를 이 목소리로 바꾼다. 억양, 쉼, 감정은 말한 그대로 남는다. */
    float[] convert(VoiceStore.Voice v, float[] pcm, int rate) throws IOException, Engine.Cancelled {
        open();
        CbNative.cancel(false);
        stop = false;
        before = 0;
        ensure(v);
        float[] x = Dsp.trimSilence(Dsp.resample(pcm, rate, RATE), RATE, 0.15);
        double p = Dsp.peak(x);
        if (x.length < RATE / 2 || p < 0.01) throw new IOException("말소리가 너무 짧거나 작습니다");
        for (int i = 0; i < x.length; i++) x[i] *= (float) (0.7 / p);
        List<float[]> l = new java.util.ArrayList<>();
        int n = 0;
        for (int[] c : Say.chunks(x, RATE, 9)) {
            if (stop) throw new Engine.Cancelled();
            float[] y = Arrays.copyOfRange(x, c[0], c[1]);
            int len = y.length;
            if (len < RATE) y = Arrays.copyOf(y, RATE);   // 너무 짧으면 엔진이 받지 않는다
            y = CbNative.convert(ctx, u(v.cb().getPath()), y, RATE);
            y = Arrays.copyOf(y, Math.min(y.length, len));
            l.add(y);
            n += y.length;
        }
        float[] o = new float[n];
        int at = 0;
        for (float[] y : l) {
            System.arraycopy(y, 0, o, at, y.length);
            at += y.length;
        }
        return o;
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
