package kr.voicecloneai;

import android.content.Context;
import android.content.res.AssetManager;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

import kr.voicecloneai.core.Dsp;

/** 폰 안에서만 도는 음성 복제 엔진. 모든 호출은 App.worker 한 스레드에서 한다(취소만 예외). */
final class Engine {
    static final int RATE = 24000;
    static final String BACKBONE = "neutts-backbone-q8_0.gguf";
    static final String DECODER = "neutts-decoder-q8_0.gguf";
    static final String ENCODER = "neutts-voice-encoder-q8_0.gguf";
    static final String[] MODEL_FILES = {BACKBONE, DECODER, ENCODER};

    static final int WARN_SHORT = 1, WARN_LONG = 2, WARN_EDGE = 4, WARN_TIMING = 8, WARN_TEXT = 16, WARN_NOISY = 32,
            WARN_PHONE = 64, WARN_ECHO = 128;

    static final class Failure extends RuntimeException {
        final int code;

        @SuppressWarnings("unused") // JNI가 부른다
        Failure(int code, byte[] message) {
            super(explain(code, new String(message, StandardCharsets.UTF_8)));
            this.code = code;
        }

        private static String explain(int c, String m) {
            if (m.contains("pause of over 2") || m.contains("word seems to last"))
                return "적은 글에 없는 말소리나 긴 쉼이 2초 넘게 있습니다. ‘자동 받아쓰기’를 누르거나 구간을 줄여 주세요";
            if (m.contains("too many words") || m.contains("transcript is too long"))
                return "적은 글이 소리보다 깁니다. 고른 구간에서 말한 내용만 남겨 주세요";
            if (m.contains("use at most 20")) return "말소리가 20초를 넘습니다. 5~8초 구간을 골라 주세요";
            if (m.contains("steady sound")) return "말소리가 없고 일정한 소음만 들립니다";
            if (m.contains("silent")) return "소리가 거의 없습니다. 다른 구간을 골라 주세요";
            return korean(c) + (m.isEmpty() ? "" : "\n(" + m + ")");
        }

        private static String korean(int c) {
            switch (c) {
                case 1: return "녹음이나 문장을 처리할 수 없습니다";
                case 2: return "필요한 파일이 없습니다";
                case 3: return "모델 파일이 손상되었거나 버전이 다릅니다";
                case 4: return "목소리 파일을 읽을 수 없습니다";
                case 5: return "지원하지 않는 언어입니다";
                case 6: return "메모리가 부족합니다. 다른 앱을 닫고 다시 해 보세요";
                default: return "엔진 오류가 났습니다";
            }
        }
    }

    static final class Cancelled extends Exception {
        Cancelled() {
            super("취소했습니다");
        }
    }

    static {
        android.util.Log.i("VCA_LOAD", "neutts");
        System.loadLibrary("neutts");
        android.util.Log.i("VCA_LOAD", "voicecloneai");
        System.loadLibrary("voicecloneai");
        android.util.Log.i("VCA_LOAD", "ok");
    }

    private final Context app;
    private long model, voice;
    private String voiceKey = "";

    Engine(Context c) {
        app = c.getApplicationContext();
    }

    File modelDir() {
        File d = new File(app.getFilesDir(), "model");
        d.mkdirs();
        return d;
    }

    boolean installed() {
        for (String f : MODEL_FILES) if (!new File(modelDir(), f).isFile()) return false;
        return true;
    }

    private static byte[] u(String s) {
        return s.getBytes(StandardCharsets.UTF_8);
    }

    private void open() throws IOException {
        if (model != 0) return;
        if (!installed()) throw new IOException("먼저 설정에서 모델 파일 3개를 설치하세요");
        File data = dataDir();
        model = nOpen(u(new File(modelDir(), BACKBONE).getPath()), u(new File(modelDir(), DECODER).getPath()),
                u(data.getPath()), 0);
    }

    void close() {
        if (voice != 0) nCloseVoice(voice);
        voice = 0;
        voiceKey = "";
        if (model != 0) nClose(model);
        model = 0;
    }

    /** 녹음에서 목소리 파일을 만든다. WARN_* 비트를 돌려준다. */
    int createVoice(float[] samples, int rate, String transcript, String lang, File out) throws IOException {
        open();
        if (rate < 8000) {
            samples = Dsp.resample(samples, rate, 16000);
            rate = 16000;
        }
        File part = new File(out.getPath() + ".part");
        int w = nCreateVoice(model, u(new File(modelDir(), ENCODER).getPath()), samples, rate, u(transcript), u(lang),
                u(part.getPath()));
        if (!part.renameTo(out)) throw new IOException("목소리 파일을 저장하지 못했습니다");
        return w;
    }

    /** strength: 원본 목소리를 따르는 세기. 모델의 기본값은 0.5. */
    float[] speak(VoiceStore.Voice v, String text, long seed, double strength) throws IOException, Cancelled {
        open();
        String key = v.id;
        if (!key.equals(voiceKey)) {
            if (voice != 0) nCloseVoice(voice);
            voice = 0;
            voiceKey = "";
            voice = nOpenVoice(model, u(v.file().getPath()), u(v.transcript), u(v.lang));
            voiceKey = key;
        }
        nStrength(model, strength);
        float[] pcm = nSpeak(model, voice, u(text), u("ko"), seed);
        if (pcm == null) throw new Cancelled();
        if (pcm.length == 0) throw new IOException("소리가 만들어지지 않았습니다");
        return pcm;
    }

    void forgetVoice(String id) {
        if (!id.equals(voiceKey)) return;
        if (voice != 0) nCloseVoice(voice);
        voice = 0;
        voiceKey = "";
    }

    static void cancel(boolean on) {
        nCancel(on);
    }

    static String version() {
        return nVersion();
    }

    /** 엔진의 발음 자료를 assets에서 파일로 한 번 풀어 둔다. */
    private File dataDir() throws IOException {
        File dir = new File(app.getFilesDir(), "neutts-data-" + nVersion());
        File done = new File(dir, ".done");
        if (!done.isFile()) {
            copyAssets(app.getAssets(), "neutts-data", dir);
            new FileOutputStream(done).close();
        }
        return dir;
    }

    private static void copyAssets(AssetManager am, String path, File to) throws IOException {
        String[] kids = am.list(path);
        if (kids != null && kids.length > 0) {
            if (!to.isDirectory() && !to.mkdirs()) throw new IOException("폴더를 만들지 못했습니다");
            for (String k : kids) copyAssets(am, path + "/" + k, new File(to, k));
            return;
        }
        try (InputStream in = am.open(path); OutputStream out = new FileOutputStream(to)) {
            byte[] b = new byte[65536];
            int n;
            while ((n = in.read(b)) > 0) out.write(b, 0, n);
        }
    }

    private static native String nVersion();
    private static native long nOpen(byte[] backbone, byte[] decoder, byte[] data, int threads);
    private static native void nClose(long m);
    private static native int nCreateVoice(long m, byte[] encoder, float[] x, int rate, byte[] text, byte[] lang, byte[] out);
    private static native long nOpenVoice(long m, byte[] path, byte[] text, byte[] lang);
    private static native void nCloseVoice(long v);
    private static native void nCancel(boolean on);
    private static native void nStrength(long m, double strength);
    private static native float[] nSpeak(long m, long v, byte[] text, byte[] lang, long seed);
}
