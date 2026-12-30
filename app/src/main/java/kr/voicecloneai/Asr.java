package kr.voicecloneai;

import android.content.Context;
import android.content.res.AssetManager;

import java.io.BufferedReader;
import java.io.FileReader;
import java.io.IOException;
import java.nio.charset.StandardCharsets;

import kr.voicecloneai.core.Dsp;

/** 휴대폰 안에서 하는 받아쓰기(Whisper). App.worker 스레드에서만 부른다(취소만 예외). */
final class Asr {
    static final String MODEL = "ggml-small-q5_1.bin";

    static final class Text {
        final String lang, text;
        /** 말이 없을 확률. */
        final double noSpeech;

        Text(String lang, String text, double noSpeech) {
            this.lang = lang;
            this.text = text;
            this.noSpeech = noSpeech;
        }
    }

    private static boolean loaded;
    private final Context app;
    private long ctx;

    Asr(Context c) {
        app = c.getApplicationContext();
    }

    /** 2018년 이후 대부분의 폰에 있는 빠른 계산 명령을 쓸 수 있는지. */
    static boolean hasDot() {
        boolean dot = false;
        try (BufferedReader r = new BufferedReader(new FileReader("/proc/cpuinfo"))) {
            String s;
            while ((s = r.readLine()) != null)
                if (s.startsWith("Features")) {
                    String f = s + " ";
                    dot = f.contains(" asimddp ") && f.contains(" asimdhp ") && f.contains(" fphp ");
                    if (!dot) break;   // 코어마다 다르면 낮은 쪽에 맞춘다
                }
        } catch (IOException ignored) {
            // 못 읽으면 모든 폰에서 되는 쪽을 쓴다
        }
        return dot;
    }

    static int threads() {
        int cores = Runtime.getRuntime().availableProcessors();
        return Math.max(1, Math.min(4, cores / 2 + (cores <= 4 ? 1 : 0)));
    }

    private static synchronized void load() {
        if (loaded) return;
        System.loadLibrary(hasDot() ? "vcasr_dot" : "vcasr");
        loaded = true;
    }

    /** lang이 null이면 언어를 알아낸다. */
    Text run(float[] x, int rate, String lang) throws IOException, Engine.Cancelled {
        load();
        nCancel(false);
        if (ctx == 0) ctx = nOpen(app.getAssets(), MODEL);
        if (ctx == 0) throw new IOException("받아쓰기 모델을 열지 못했습니다. 저장 공간과 메모리를 확인하세요");
        float[] y = Dsp.resample(x, rate, 16000);
        if (y.length < 24000) y = java.util.Arrays.copyOf(y, 24000);   // 아주 짧은 소리는 뒤에 쉼을 붙인다
        double p = Dsp.peak(y);
        if (p > 0) for (int i = 0; i < y.length; i++) y[i] *= (float) (0.9 / p);
        byte[] b = nRun(ctx, y, lang, threads());
        if (b == null) throw new Engine.Cancelled();
        String s = new String(b, StandardCharsets.UTF_8);
        String[] f = s.split("\n", 3);
        return new Text(f[0], f[2].trim().replaceAll("\\s+", " "), Integer.parseInt(f[1]) / 1000.0);
    }

    static void cancel() {
        if (loaded) nCancel(true);
    }

    void close() {
        if (ctx != 0) nClose(ctx);
        ctx = 0;
    }

    private static native long nOpen(AssetManager am, String name);
    private static native void nClose(long c);
    private static native void nCancel(boolean on);
    private static native byte[] nRun(long c, float[] pcm, String lang, int threads);
}
