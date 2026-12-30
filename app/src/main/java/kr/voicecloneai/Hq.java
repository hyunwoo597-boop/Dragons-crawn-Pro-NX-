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

    private static boolean loaded;
    private final App app;
    private long ctx;
    private String voiceId = "";
    private int[] voice;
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
        if (!installed()) throw new IOException("먼저 설정에서 고품질 목소리 모델을 설치하세요");
        synchronized (Hq.class) {
            if (!loaded) System.loadLibrary(Asr.hasDot() ? "vchq_dot" : "vchq");
            loaded = true;
        }
        if (ctx != 0) return;
        app.engine.close();
        app.mt.close();
        app.asr.close();
        ctx = HqNative.open(u(file(0).getPath()), u(file(1).getPath()));
    }

    private static boolean more(VoiceStore.Voice v) {
        return !v.moreText.isEmpty() && v.more().isFile();
    }

    /** 목소리마다 한 번만 뽑아 두고 다시 쓴다. */
    private void load(VoiceStore.Voice v) throws IOException {
        if (v.id.equals(voiceId)) return;
        voiceId = "";
        if (v.hq().isFile()) {
            byte[] b = VoiceStore.readFile(v.hq());
            voice = new int[b.length / 4];
            ByteBuffer.wrap(b).asIntBuffer().get(voice);
        } else {
            Wav w = Wav.parse(VoiceStore.readFile(v.reference()));
            float[] x = Dsp.resample(w.mono, w.sampleRate, RATE);
            if (more(v)) {   // 20초쯤 들려주면 한 구간만 들려줄 때보다 더 닮는다
                Wav m = Wav.parse(VoiceStore.readFile(v.more()));
                float[] y = Dsp.resample(m.mono, m.sampleRate, RATE);
                int at = x.length + RATE / 4;
                x = Arrays.copyOf(x, at + y.length);
                System.arraycopy(y, 0, x, at, y.length);
            }
            voice = HqNative.extract(ctx, Arrays.copyOf(x, x.length + RATE / 2), false);   // 끝에 쉼을 붙여 다음 말과 섞이지 않게
            if (v.whole().isFile()) average(voice, Wav.parse(VoiceStore.readFile(v.whole())));
            if (stop) return;   // 덜 된 것은 저장하지 않는다
            ByteBuffer b = ByteBuffer.allocate(voice.length * 4);
            b.asIntBuffer().put(voice);
            VoiceStore.write(v.hq(), b.array());
            // 긴 녹음을 분석하며 잡은 메모리(약 0.6GB)를 돌려주려고 다시 연다
            close();
            open();
        }
        voiceId = v.id;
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

    float[] speak(VoiceStore.Voice v, String text, long seed) throws IOException, Engine.Cancelled {
        open();
        HqNative.cancel(false);
        stop = false;
        load(v);
        if (stop) throw new Engine.Cancelled();
        if (low()) app.asr.close();   // 메모리가 적은 폰에서는 받아쓰기 모델과 함께 올리지 않는다
        String t = text.trim(), said = v.transcript.trim();
        if (more(v)) said += " " + v.moreText;
        if (!said.matches("(?s).*[.!?…]$")) said += ".";
        if (!t.matches("(?s).*[.!?…]$")) t += ".";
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
