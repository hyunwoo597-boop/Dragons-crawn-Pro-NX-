package kr.voicecloneai;

import android.app.ActivityManager;
import android.content.Context;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;

import kr.voicecloneai.core.Phrases;
import kr.voicecloneai.core.Prompt;

/** 휴대폰 안에서 하는 번역(Midm 2.0 Mini). App.worker 스레드에서만 부른다(취소만 예외). */
final class Mt {
    static final String FILE = "Midm-2.0-Mini-Instruct-Q4_K_M.gguf";
    static final long SIZE = 1426272640L;
    static final String URL = "https://huggingface.co/mykor/Midm-2.0-Mini-Instruct-gguf/resolve/152690816d5f03763fa32869c651c99a6d7c300f/"
            + FILE + "?download=true";

    private static boolean loaded;
    private final Context app;
    private final byte[] tail = u(Prompt.tail());
    private long ctx;

    Mt(Context c) {
        app = c.getApplicationContext();
    }

    private static byte[] u(String s) {
        return s.getBytes(StandardCharsets.UTF_8);
    }

    File file() {
        return new File(((App) app).engine.modelDir(), FILE);
    }

    boolean installed() {
        return file().length() == SIZE;
    }

    /** 한국어로 옮긴다. 옮기지 못하면 빈 글. */
    String korean(String text) throws IOException, Engine.Cancelled {
        if (!installed()) throw new IOException("먼저 설정에서 번역 모델을 설치하세요");
        synchronized (Mt.class) {
            if (!loaded) System.loadLibrary(Asr.hasDot() ? "vcmt_dot" : "vcmt");
            loaded = true;
        }
        MtNative.cancel(false);
        if (ctx == 0) {
            ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
            app.getSystemService(ActivityManager.class).getMemoryInfo(m);
            ctx = MtNative.open(u(file().getPath()), Asr.threads(), m.totalMem > 5_500_000_000L);
        }
        if (ctx == 0) throw new IOException("번역 모델을 열지 못했습니다. 다른 앱을 닫고 다시 해 보세요");
        byte[] b = MtNative.run(ctx, u(Prompt.head(Phrases.isJapanese(text))), u(text), tail);
        if (b == null) throw new Engine.Cancelled();
        return Prompt.clean(new String(b, StandardCharsets.UTF_8));
    }

    static void cancel() {
        synchronized (Mt.class) {
            if (loaded) MtNative.cancel(true);
        }
    }

    void close() {
        if (ctx != 0) MtNative.close(ctx);
        ctx = 0;
    }
}
