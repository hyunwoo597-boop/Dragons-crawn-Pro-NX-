package kr.voicecloneai;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

import kr.voicecloneai.core.Batch;
import kr.voicecloneai.core.Draft;
import kr.voicecloneai.core.Wav;

/** ZIP의 음성을 받아쓰고 한국어로 옮겨 대본의 빈칸을 채운다. 멈춰도 한 데까지는 남는다. */
final class Auto {
    private Auto() {}

    /** 끝까지 했으면 true, 취소했으면 false. */
    static boolean run(App app, File zip, Draft d, String lang, Batch.Progress p) throws Exception {
        app.hq.close();
        app.cb.close();
        app.cv.close();
        app.engine.close();   // 큰 모델 여러 개를 함께 올리지 않는다
        try {
            List<Draft.Item> l = new ArrayList<>();
            for (Draft.Item t : d.items) if (t.toHear()) l.add(t);
            try (Batch.Source s = new Batch.Source(zip)) {
                for (int i = 0; i < l.size(); i++) {
                    if (p.cancelled()) return false;
                    Draft.Item t = l.get(i);
                    p.at(i, l.size(), "받아쓰는 중 · " + t.file);
                    Wav w;
                    try {
                        w = s.wav(t.file);
                    } catch (IOException e) {
                        t.note = Draft.BROKEN + e.getMessage();
                        continue;
                    }
                    Asr.Text h = app.asr.run(w.mono, w.sampleRate, lang);
                    t.en = Draft.speech(h.text, h.noSpeech);
                    if (t.en.isEmpty()) t.note = Draft.SILENT;
                    if (i % 10 == 9) d.save();
                }
            } finally {
                app.asr.close();
            }
            d.save();
            l.clear();
            for (Draft.Item t : d.items) if (t.toTranslate()) l.add(t);
            for (int i = 0; i < l.size(); i++) {
                if (p.cancelled()) return false;
                p.at(i, l.size(), "번역하는 중 · " + l.get(i).en);
                l.get(i).ko = app.mt.korean(l.get(i).en);
                if (i % 5 == 4) d.save();
            }
            return true;
        } catch (Engine.Cancelled e) {
            return false;
        } finally {
            app.mt.close();
            d.save();
        }
    }
}
