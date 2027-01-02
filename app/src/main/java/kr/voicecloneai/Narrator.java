package kr.voicecloneai;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

import kr.voicecloneai.core.Batch;
import kr.voicecloneai.core.Draft;
import kr.voicecloneai.core.Narration;
import kr.voicecloneai.core.Wav;

/** 해설 묶음에서 해설자의 목소리를 저절로 만든다. 글은 게임 대본에 있어 받아쓸 필요가 없다. */
final class Narrator {
    private Narrator() {}

    static String voiceName(Narration n) {
        return "해설 " + n.name();
    }

    /** 앱 전용 폴더의 작업 자리. */
    static File dir(App app) {
        return new File(app.getFilesDir(), "narration");
    }

    /** 만든 대사들. 해설자를 바꿔도 남겨 둔다. */
    static File made(App app) {
        return new File(app.getFilesDir(), "narration-made");
    }

    /** 폰의 목소리로 만든 대사들. */
    static File phone(App app) {
        return new File(app.getFilesDir(), "narration-phone");
    }

    private static final class Spot {
        Draft.Item t;
        AudioIn.Clip c;
        double like;
    }

    static VoiceStore.Voice voice(App app, Narration n, Draft d, Batch.Progress p) throws IOException, Engine.Cancelled {
        VoiceStore.Voice old = app.voices.byName(voiceName(n));
        if (old != null) return old;
        List<Draft.Item> fit = new ArrayList<>();
        for (Draft.Item t : d.items) if (t.seconds >= 6 && t.seconds <= 10 && !t.en.isEmpty() && t.note.isEmpty()) fit.add(t);
        if (fit.isEmpty()) throw new IOException("목소리를 만들 만한 대사를 찾지 못했습니다");
        // 이야기 전체에서 고르게 뽑아, 해설자의 평소 목소리에 가장 가까운 대사를 들려준다
        List<Spot> spots = new ArrayList<>();
        int want = Math.min(16, fit.size());
        try (Batch.Source z = new Batch.Source(n.zip())) {
            for (int i = 0; i < want; i++) {
                Spot s = new Spot();
                s.t = fit.get((int) ((long) i * fit.size() / want));
                Wav w = z.wav(s.t.file);
                s.c = new AudioIn.Clip(w.mono, w.sampleRate);
                spots.add(s);
            }
        }
        List<AudioIn.Clip> some = new ArrayList<>();
        for (int i = 0; i < spots.size(); i += 2) some.add(spots.get(i).c);
        AudioIn.Clip whole = AudioIn.Clip.join(some).cut(0, 60);
        float[] all = app.similarity.print(whole.x, whole.rate);
        if (all == null) throw new IOException("해설 소리가 너무 짧습니다");
        for (int i = 0; i < spots.size(); i++) {
            if (p.cancelled()) throw new Engine.Cancelled();
            p.at(i, spots.size(), "해설자의 목소리를 익히는 중");
            Spot s = spots.get(i);
            s.like = app.similarity.score(all, whole.rate, s.c.x, s.c.rate);
            if (Double.isNaN(s.like)) s.like = -1;
        }
        spots.sort((a, b) -> Double.compare(b.like, a.like));
        Spot a = spots.get(0);
        VoiceStore.Voice v = app.voices.draft(voiceName(n), a.t.en, "ja");
        v.sourceRate = a.c.sourceRate;
        VoiceStore.write(v.file(), new byte[]{1});
        VoiceStore.write(v.print(), Similarity.pack(all));
        VoiceStore.write(v.whole(), Wav.write(whole.x, whole.rate, 16, 1, false));
        if (spots.size() > 1) {
            AudioIn.Clip more = AudioIn.Clip.join(Arrays.asList(spots.get(1).c));
            VoiceStore.write(v.more(), Wav.write(more.x, more.rate, 16, 1, false));
            v.moreText = spots.get(1).t.en;
        }
        app.voices.save(v, a.c.x, a.c.rate);
        return v;
    }

    /** 스위치에 넣는 방법을 적은 글. */
    static String howTo(Narration n, int put) {
        boolean cloned = false, other = false, cloud = false;
        for (String f : n.made.keySet()) {
            boolean o = n.brought(f) || n.phone(f);
            other |= o;
            cloud |= n.cloud(f);
            cloned |= !o && !n.cloud(f);
        }
        return String.format(Locale.ROOT, "드래곤즈 크라운 해설(%s) 한국어 더빙\r\n한국어로 바꾼 대사 %d개. 나머지는 원래 일본어입니다.\r\n\r\n"
                + "넣는 방법\r\n1. 이 ZIP을 풉니다.\r\n2. ‘%s’ 폴더를 통째로 SD카드의 switch/ps4nx/CUSA10209/mods/ 안에 넣습니다.\r\n"
                + "3. 게임을 켜고, 음성을 일본어로, 해설을 ‘%s’로 고릅니다.\r\n되돌리려면 넣은 폴더를 지웁니다. 게임 파일은 바뀌지 않습니다.\r\n\r\n"
                + (cloned ? "성우의 목소리로 만든 음성이 들어 있습니다. 혼자 즐기는 용도로만 쓰고, 허락 없이 공개하거나 팔지 마세요.\r\n" : "")
                + (cloud ? "음성 출처: 타입캐스트(typecast.ai). 무료 요금제로 만든 음성은 출처를 적어야 하고 상업적으로 쓸 수 없습니다.\r\n" : "")
                + (other ? "폰의 목소리나 다른 서비스로 만든 음성이 들어 있습니다. 공개하기 전에 그 서비스의 사용 조건을 확인하세요.\r\n" : ""), n.name(), put, n.folder(), n.name());
    }
}
