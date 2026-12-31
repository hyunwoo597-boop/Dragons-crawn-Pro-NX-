package kr.voicecloneai;

import android.content.Context;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.speech.tts.Voice;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

import kr.voicecloneai.core.Dsp;
import kr.voicecloneai.core.Wav;

/** 폰에 깔린 음성 앱(구글, 삼성 등)의 목소리. 인터넷 없이 읽을 수 있는 것만 쓴다. 모두 작업 스레드에서 부른다. */
final class PhoneVoice implements java.io.Closeable {
    static final class Kind {
        final String engine, voice, label;

        Kind(String engine, String voice, String label) {
            this.engine = engine;
            this.voice = voice;
            this.label = label;
        }

        String id() { return engine + "\t" + voice + "\t" + label; }

        static Kind of(String id) {
            String[] p = id == null ? new String[0] : id.split("\t", -1);
            return p.length == 3 ? new Kind(p[0], p[1], p[2]) : null;
        }
    }

    private final Context c;
    private final TextToSpeech tts;
    private volatile boolean stop;

    private PhoneVoice(Context c, String engine) throws IOException {
        this.c = c;
        CountDownLatch ready = new CountDownLatch(1);
        int[] state = {TextToSpeech.ERROR};
        TextToSpeech.OnInitListener l = s -> {
            state[0] = s;
            ready.countDown();
        };
        tts = engine == null ? new TextToSpeech(c, l) : new TextToSpeech(c, l, engine);
        boolean in = false;
        try {
            in = ready.await(20, TimeUnit.SECONDS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        if (!in || state[0] != TextToSpeech.SUCCESS) {
            tts.shutdown();
            throw new IOException("폰의 음성 앱을 열지 못했습니다");
        }
    }

    /** 쓸 수 있는 목소리들. lang은 ko 같은 언어 이름. */
    static List<Kind> list(Context c, Locale lang) throws IOException {
        List<Kind> o = new ArrayList<>();
        List<TextToSpeech.EngineInfo> engines;
        try (PhoneVoice p = new PhoneVoice(c, null)) {
            engines = p.tts.getEngines();
        }
        for (TextToSpeech.EngineInfo e : engines) {
            String who = e.name.contains("google") ? "구글" : e.name.contains("samsung") || e.name.contains("SMT") ? "삼성" : e.label;
            try (PhoneVoice p = new PhoneVoice(c, e.name)) {
                Set<Voice> all = p.voices();
                List<Voice> l = new ArrayList<>();
                if (all != null) for (Voice v : all) {
                    if (v == null || !same(v.getLocale(), lang) || v.isNetworkConnectionRequired()) continue;
                    if (v.getFeatures() != null && v.getFeatures().contains(TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED)) continue;
                    l.add(v);
                }
                l.sort((a, b) -> a.getName().compareTo(b.getName()));
                int mine = 0;
                if (all != null) for (Voice v : all) if (v != null && same(v.getLocale(), lang)) mine++;
                android.util.Log.i("VCA_PHONE", e.name + " 모두 " + (all == null ? -1 : all.size()) + " 이 언어 " + mine + " 쓸 수 있음 " + l.size());
                for (int i = 0; i < l.size(); i++) o.add(new Kind(e.name, l.get(i).getName(), who + " 목소리 " + (i + 1)));
                // 목록이 없더라도 언어를 할 줄 안다고 하면 기본 목소리로 쓴다
                if ((all == null || all.isEmpty()) && p.tts.isLanguageAvailable(lang) >= TextToSpeech.LANG_AVAILABLE) o.add(new Kind(e.name, "", who + " 기본 목소리"));
            } catch (IOException | RuntimeException ignored) {
                // 고장 난 음성 앱 하나 때문에 다른 것까지 못 쓰면 안 된다
            }
        }
        return o;
    }

    /** 연결 직후에는 목록이 비어 있는 음성 앱이 있어 조금 기다린다. */
    private Set<Voice> voices() {
        Set<Voice> all = null;
        for (int i = 0; i < 12; i++) {
            try {
                all = tts.getVoices();
            } catch (RuntimeException ignored) {
                // 목록을 주지 못하는 음성 앱이 있다
            }
            if (all != null && !all.isEmpty()) break;
            android.os.SystemClock.sleep(400);
        }
        return all;
    }

    private static boolean same(Locale a, Locale b) {
        try {
            return a != null && a.getISO3Language().equals(b.getISO3Language());
        } catch (java.util.MissingResourceException e) {
            return false;
        }
    }

    static PhoneVoice open(Context c, Kind k, Locale lang, float rate) throws IOException {
        PhoneVoice p = new PhoneVoice(c, k.engine);
        try {
            if (k.voice.isEmpty()) p.tts.setLanguage(lang);
            else {
                Voice hit = null;
                Set<Voice> all = p.voices();
                if (all != null) for (Voice v : all) if (v.getName().equals(k.voice)) hit = v;
                if (hit == null || p.tts.setVoice(hit) != TextToSpeech.SUCCESS) throw new IOException("고른 폰 목소리를 찾을 수 없습니다. 다시 골라 주세요");
            }
            p.tts.setSpeechRate(rate);
            return p;
        } catch (IOException | RuntimeException e) {
            p.close();
            throw e;
        }
    }

    /** 24kHz로 읽는다. */
    float[] speak(String text) throws IOException, Engine.Cancelled {
        File f = new File(c.getCacheDir(), "phone.wav");
        f.delete();
        CountDownLatch end = new CountDownLatch(1);
        boolean[] ok = new boolean[1];
        String id = "v" + System.nanoTime();
        tts.setOnUtteranceProgressListener(new UtteranceProgressListener() {
            @Override
            public void onStart(String i) { }

            @Override
            public void onDone(String i) {
                if (!id.equals(i)) return;
                ok[0] = true;
                end.countDown();
            }

            @Override
            public void onError(String i) { if (id.equals(i)) end.countDown(); }

            @Override
            public void onError(String i, int code) { if (id.equals(i)) end.countDown(); }

            @Override
            public void onStop(String i, boolean interrupted) { if (id.equals(i)) end.countDown(); }
        });
        if (tts.synthesizeToFile(text, new Bundle(), f, id) != TextToSpeech.SUCCESS) throw new IOException("폰의 음성 앱이 읽지 못했습니다");
        boolean in = false;
        try {
            in = end.await(90, TimeUnit.SECONDS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        if (stop) throw new Engine.Cancelled();
        if (!in) tts.stop();
        if (!in || !ok[0] || f.length() < 100) throw new IOException("폰의 음성 앱이 소리를 만들지 못했습니다");
        Wav w = Wav.parse(VoiceStore.readFile(f));
        f.delete();
        if (Dsp.peak(w.mono) < 0.001) throw new IOException("폰의 음성 앱이 빈 소리를 만들었습니다");
        return Dsp.resample(w.mono, w.sampleRate, Engine.RATE);
    }

    /** 다른 스레드에서 불러 읽는 것을 멈춘다. */
    void cancel() {
        stop = true;
        tts.stop();
    }

    @Override
    public void close() {
        tts.shutdown();
    }
}
