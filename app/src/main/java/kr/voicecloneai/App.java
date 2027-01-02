package kr.voicecloneai;

import android.app.Application;
import android.os.Handler;
import android.os.Looper;

import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** 화면이 다시 만들어져도 남아야 하는 것들. 엔진 작업은 한 줄로 서서 하나씩 한다. */
public final class App extends Application {
    interface Job {
        void run() throws Exception;
    }

    final Handler ui = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor(r -> new Thread(null, r, "engine", 8L << 20));
    Engine engine;
    VoiceStore voices;
    Similarity similarity;
    Asr asr;
    Mt mt;
    Hq hq;
    Cb cb;
    Cv cv;
    /** 일괄 더빙에서 고른 ZIP의 사본과 대본. */
    java.io.File zip;
    String zipName;
    kr.voicecloneai.core.Draft draft;
    /** 드래곤즈 크라운 해설을 더빙하는 중이면 그 해설. */
    kr.voicecloneai.core.Narration narration;
    /** 자동 시험이 화면에 넣어 보는 소리. debug 빌드에서만 쓴다. */
    AudioIn.Clip testClip;
    boolean testDraft;
    android.net.Uri testBring;
    /** 이 프로세스에서 작업을 시작한 적이 있는지. */
    boolean started;
    final AudioIn audioIn = new AudioIn();

    @Override
    public void onCreate() {
        super.onCreate();
        engine = new Engine(this);
        voices = new VoiceStore(this);
        similarity = new Similarity(this);
        asr = new Asr(this);
        mt = new Mt(this);
        hq = new Hq(this);
        cb = new Cb(this);
        cv = new Cv(this);
    }

    void work(Job j, java.util.function.Consumer<Throwable> done) {
        worker.execute(() -> {
            Throwable e = null;
            try {
                j.run();
            } catch (Exception | OutOfMemoryError | LinkageError x) {
                e = x;
            }
            final Throwable r = e;
            ui.post(() -> done.accept(r));
        });
    }

    @Override
    public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        if (level >= TRIM_MEMORY_BACKGROUND) work(() -> {
            engine.close();
            similarity.close();
            asr.close();
            mt.close();
            hq.close();
            cb.close();
            cv.close();
        }, e -> { });
    }
}
