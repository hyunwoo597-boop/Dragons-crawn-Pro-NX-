package kr.voicecloneai;

import android.content.Context;

import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

import kr.voicecloneai.core.Dsp;
import kr.voicecloneai.core.Wav;

/** 고품질 목소리 엔진(Qwen3-TTS 0.6B). 느리지만 더 닮는다. App.worker 스레드에서만 부른다(취소만 예외). */
final class Hq {
    static final int RATE = 24000;
    static final String[] FILES = {"qwen-talker-0.6b-base-Q8_0.gguf", "qwen-tokenizer-12hz-Q8_0.gguf"};
    static final long[] SIZES = {992615488L, 291150624L};
    static final String URL = "https://huggingface.co/Serveurperso/Qwen3-TTS-GGUF/resolve/b7ee2e8c7459c3bea99da23e3d178125a7d1713c/";

    /**
     * 견본으로 말하게 할 문장들. 영어 녹음을 바로 들려주고 한국어를 시키면 영어 발음 버릇까지 따라온다.
     * 먼저 이 문장들을 말하게 해 잘된 것만 남기고, 그다음부터는 그 한국어를 들려준다.
     */
    static final String[] KOREAN = {
            "아주 먼 옛날, 사막 한가운데에 커다란 왕국이 있었지. 그런데 어느 날 밤, 아무도 모르게 성문이 열렸어!",
            "대체 누가, 왜 그런 짓을 했을까? 아무리 물어봐도 대답하는 사람은 없었다.",
            "안 돼, 그쪽으로 가면 위험해! 내 말을 믿어 줘. 우리는 꼭 살아서 돌아갈 거야."};
    private static final int TAKES = 3;

    interface Step {
        void at(int i, int n);
    }

    private static boolean loaded;
    private final App app;
    private long ctx;
    private String voiceId = "";
    private int[] voice;
    private String said = "";
    /** 처음 한 번 견본을 만들 때 얼마나 했는지 알린다. */
    volatile Step step;
    private static volatile boolean stop;

    Hq(Context c) {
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

    /** 휴대폰 메모리가 8GB보다 적은지. */
    private boolean low() {
        return ram() < 6_800_000_000L;
    }

    long ram() {
        android.app.ActivityManager.MemoryInfo m = new android.app.ActivityManager.MemoryInfo();
        app.getSystemService(android.app.ActivityManager.class).getMemoryInfo(m);
        return m.totalMem;
    }

    /** 지금 만드는 문장에서 이미 만든 길이(초). */
    static double done() {
        synchronized (Hq.class) {
            return loaded ? HqNative.done() / (double) RATE : 0;
        }
    }

    private void open() throws IOException {
        if (!installed()) throw new IOException("먼저 설정에서 닮은 목소리 모델을 설치하세요");
        synchronized (Hq.class) {
            if (!loaded) System.loadLibrary(Asr.hasDot() ? "vchq_dot" : "vchq");
            loaded = true;
        }
        if (ctx != 0) return;
        app.engine.close();
        app.mt.close();
        app.asr.close();
        app.cv.close();
        app.cb.close();
        ctx = HqNative.open(u(file(0).getPath()), u(file(1).getPath()));
    }

    private static boolean more(VoiceStore.Voice v) {
        return !v.moreText.isEmpty() && v.more().isFile();
    }

    private static int[] unpack(File f) throws IOException {
        byte[] b = VoiceStore.readFile(f);
        int[] v = new int[b.length / 4];
        ByteBuffer.wrap(b).asIntBuffer().get(v);
        return v;
    }

    private static void pack(File f, int[] v) throws IOException {
        ByteBuffer b = ByteBuffer.allocate(v.length * 4);
        b.asIntBuffer().put(v);
        VoiceStore.write(f, b.array());
    }

    private static String dot(String s) {
        return s.matches("(?s).*[.!?…]$") ? s : s + ".";
    }

    private static boolean korean(VoiceStore.Voice v) {
        return v.lang.equals("ko");
    }

    /** 처음 쓰는 목소리라 준비가 필요한지. */
    static boolean fresh(VoiceStore.Voice v) {
        return korean(v) ? !v.hq().isFile() : !v.ko().isFile();
    }

    /** 목소리마다 한 번만 뽑아 두고 다시 쓴다. */
    private void load(VoiceStore.Voice v) throws IOException, Engine.Cancelled {
        if (v.id.equals(voiceId)) return;
        voiceId = "";
        if (!korean(v) && v.ko().isFile()) {
            voice = unpack(v.ko());
            said = String.join(" ", KOREAN);
        } else {
            original(v);
            if (!korean(v)) rehearse(v);
        }
        voiceId = v.id;
    }

    /** 받은 녹음을 그대로 들려줄 준비. */
    private void original(VoiceStore.Voice v) throws IOException, Engine.Cancelled {
        said = dot(v.transcript.trim());
        if (more(v)) said = dot(v.transcript.trim() + " " + v.moreText);
        if (v.hq().isFile()) {
            voice = unpack(v.hq());
            return;
        }
        Wav w = Wav.parse(VoiceStore.readFile(v.reference()));
        float[] x = Dsp.resample(w.mono, w.sampleRate, RATE);
        if (more(v)) {   // 20초쯤 들려주면 한 구간만 들려줄 때보다 더 닮는다
            Wav m = Wav.parse(VoiceStore.readFile(v.more()));
            x = join(x, Dsp.resample(m.mono, m.sampleRate, RATE));
        }
        voice = HqNative.extract(ctx, Arrays.copyOf(x, x.length + RATE / 2), false);   // 끝에 쉼을 붙여 다음 말과 섞이지 않게
        if (v.whole().isFile()) average(voice, Wav.parse(VoiceStore.readFile(v.whole())));
        if (stop) throw new Engine.Cancelled();   // 덜 된 것은 저장하지 않는다
        pack(v.hq(), voice);
        again();
    }

    /** 긴 녹음을 분석하며 잡은 메모리(약 0.6GB)를 돌려주려고 다시 연다. */
    private void again() throws IOException {
        close();
        open();
    }

    private static float[] join(float[] a, float[] b) {
        int at = a.length + RATE / 4;
        float[] o = Arrays.copyOf(a, at + b.length);
        System.arraycopy(b, 0, o, at, b.length);
        return o;
    }

    /** 한국어 견본을 만든다. 문장마다 몇 번 말하게 해 목소리가 닮고 말이 또렷한 것을 남긴다. */
    private void rehearse(VoiceStore.Voice v) throws IOException, Engine.Cancelled {
        float[] all = null;
        for (int i = 0; i < KOREAN.length; i++) {
            float[] best = null;
            if (v.ko(i).isFile()) best = Wav.parse(VoiceStore.readFile(v.ko(i))).mono;
            else {
                double top = Double.NEGATIVE_INFINITY;
                for (int k = 0; k < TAKES; k++) {
                    Step s = step;
                    if (s != null) s.at(i * TAKES + k, KOREAN.length * TAKES);
                    float[] y = say(voice, said, KOREAN[i], 100 + k);
                    double like = app.similarity.score(v, y, RATE), miss = kr.voicecloneai.core.Closest.miss(KOREAN[i], app.asr.run(y, RATE, "ko").text);
                    if (low()) app.asr.close();
                    if (stop) throw new Engine.Cancelled();
                    double q = (Double.isNaN(like) ? 0 : like) - miss;
                    if (q > top) { top = q; best = y; }
                    if (like >= 0.74 && miss <= 0.02) break;
                }
                if (best == null) throw new IOException("한국어 견본을 만들지 못했습니다");
                best = Dsp.trimSilence(best, RATE, 0.05);
                VoiceStore.write(v.ko(i), Wav.write(best, RATE, 16, 1, false));
            }
            all = all == null ? best : join(all, best);
        }
        if (low()) app.asr.close();
        int[] k = HqNative.extract(ctx, Arrays.copyOf(all, all.length + RATE / 4), false);
        if (stop) throw new Engine.Cancelled();
        System.arraycopy(voice, 3, k, 3, k[0]);   // 음색은 진짜 녹음에서 뽑은 것을 쓴다
        voice = k;
        said = String.join(" ", KOREAN);
        pack(v.ko(), voice);
        for (int i = 0; i < KOREAN.length; i++) v.ko(i).delete();
        again();
    }

    /** 음색은 넣은 녹음 여러 곳의 평균으로 바꾼다. 녹음 하나보다 그 사람에 가깝다. */
    private void average(int[] voice, Wav all) throws IOException {
        float[] x = Dsp.resample(all.mono, all.sampleRate, RATE);
        int n = Math.min(5, x.length / (5 * RATE)), dim = voice[0];
        if (n < 1) return;
        double[] sum = new double[dim];
        for (int i = 0; i < dim; i++) sum[i] = Float.intBitsToFloat(voice[3 + i]);
        for (int k = 0; k < n; k++) {
            if (stop) return;
            int at = (int) ((long) x.length * k / n);
            int[] e = HqNative.extract(ctx, Arrays.copyOfRange(x, at, Math.min(at + 7 * RATE, at + x.length / n)), true);
            for (int i = 0; i < dim; i++) sum[i] += Float.intBitsToFloat(e[3 + i]);
        }
        for (int i = 0; i < dim; i++) voice[3 + i] = Float.floatToRawIntBits((float) (sum[i] / (n + 1)));
    }

    /** 원본 대사 하나. 그 대사를 어떤 말투로 했는지 함께 들려준다. */
    static final class Line {
        private final float[] pcm;
        private int[] voice;
        private String said;
        private boolean ready;

        Line(Wav w) {
            pcm = Dsp.trimSilence(Dsp.resample(w.mono, w.sampleRate, RATE), RATE, 0.05);
        }
    }

    /** 원본 대사가 이 목소리일 때만, 한국어 견본 뒤에 그 대사를 이어 붙인다. 발음은 견본을, 말투는 대사를 따라간다. */
    private void prepare(VoiceStore.Voice v, Line l) throws IOException, Engine.Cancelled {
        l.ready = true;
        float[] x = quietCut(l.pcm);
        if (x.length < RATE * 4 / 5 || Dsp.looksLikeNoise(x)) return;
        double like = app.similarity.score(v, x, RATE);
        if (like < 0.40) return;   // 다른 사람이 한 말이다. 너무 짧아 잴 수 없으면(NaN) 쓴다
        String t = app.asr.run(x, RATE, v.lang).text.trim();
        if (low()) app.asr.close();
        if (stop) throw new Engine.Cancelled();
        if (!t.matches("(?s).*\\p{L}{2}.*") || t.startsWith("[") || t.startsWith("(")) return;
        int[] e = HqNative.extract(ctx, Arrays.copyOf(x, x.length + RATE / 4), false);
        if (stop) throw new Engine.Cancelled();
        int d = voice[0], k = voice[1], a = voice[2], b = e[2];
        if (e[0] != d || e[1] != k) return;
        int[] o = new int[3 + d + k * (a + b)];
        o[0] = d;
        o[1] = k;
        o[2] = a + b;
        for (int i = 0; i < d; i++)
            o[3 + i] = Float.floatToRawIntBits((Float.intBitsToFloat(voice[3 + i]) + Float.intBitsToFloat(e[3 + i])) / 2);
        for (int r = 0; r < k; r++) {
            System.arraycopy(voice, 3 + d + r * a, o, 3 + d + r * (a + b), a);
            System.arraycopy(e, 3 + d + r * b, o, 3 + d + r * (a + b) + a, b);
        }
        l.said = said + " " + dot(t);
        l.voice = o;
    }

    /** 긴 대사는 7초 안쪽의 가장 조용한 곳에서 자른다. */
    private static float[] quietCut(float[] x) {
        if (x.length <= 7 * RATE) return x;
        int w = RATE / 10, at = 7 * RATE;
        double low = Double.MAX_VALUE;
        for (int i = 3 * RATE; i + w <= 7 * RATE; i += w / 4) {
            double s = 0;
            for (int j = i; j < i + w; j++) s += x[j] * x[j];
            if (s <= low) { low = s; at = i + w / 2; }
        }
        return Arrays.copyOf(x, at);
    }

    float[] speak(VoiceStore.Voice v, String text, long seed) throws IOException, Engine.Cancelled {
        return speak(v, text, seed, null);
    }

    float[] speak(VoiceStore.Voice v, String text, long seed, Line line) throws IOException, Engine.Cancelled {
        open();
        HqNative.cancel(false);
        stop = false;
        load(v);
        if (stop) throw new Engine.Cancelled();
        if (low()) app.asr.close();   // 메모리가 적은 폰에서는 받아쓰기 모델과 함께 올리지 않는다
        if (line != null && !line.ready && !korean(v)) prepare(v, line);
        if (line != null && line.voice != null) return say(line.voice, line.said, text, seed);
        return say(voice, said, text, seed);
    }

    private float[] say(int[] voice, String said, String text, long seed) throws IOException, Engine.Cancelled {
        String t = dot(text.trim());
        int n = 0;
        for (int i = 0; i < t.length(); i++) if (Character.isLetterOrDigit(t.charAt(i))) n++;
        // 1초에 12.5칸. 아주 천천히 읽는 만큼만 주어, 끝을 못 찾고 길게 떠드는 일을 막는다
        float[] y = HqNative.speak(ctx, voice, u(said + " "), u(t), seed, Math.min(375, 30 + 5 * n));
        if (y == null) throw new Engine.Cancelled();
        if (y.length < RATE / 5) throw new IOException("소리가 만들어지지 않았습니다");
        return y;
    }

    static void cancel() {
        synchronized (Hq.class) {
            stop = true;
            if (loaded) HqNative.cancel(true);
        }
    }

    void close() {
        if (ctx != 0) HqNative.close(ctx);
        ctx = 0;
    }
}
