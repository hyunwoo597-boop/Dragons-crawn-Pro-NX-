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
    final AudioIn audioIn = new AudioIn();

    @Override
    public void onCreate() {
        super.onCreate();
        engine = new Engine(this);
        voices = new VoiceStore(this);
        similarity = new Similarity(this);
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
        }, e -> { });
    }
}
