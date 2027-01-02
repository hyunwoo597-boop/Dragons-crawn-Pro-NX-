package kr.voicecloneai;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.util.Log;

import java.util.Random;

/** 가상 기기에서 엔진 라이브러리, 목소리 저장, 유사도 모델이 실제로 도는지 확인한다. 음질 시험이 아니다. */
public final class SelfTest extends BroadcastReceiver {
    private static final String TAG = "VCA_SELFTEST";

    private static float[] hum(double hz, int rate, int seed) {
        Random r = new Random(seed);
        float[] x = new float[rate * 3];
        double p = 0;
        for (int i = 0; i < x.length; i++) {
            p += hz * (1 + 0.1 * Math.sin(i * 9.0 / rate)) / rate;
            double v = 0;
            for (int k = 1; k < 12; k++) v += Math.sin(2 * Math.PI * k * p) / k;
            x[i] = (float) (0.15 * v * (0.6 + 0.4 * Math.sin(i * 20.0 / rate)) + 0.002 * r.nextGaussian());
        }
        return x;
    }

    private static byte[] asset(App app, String n) throws java.io.IOException {
        try (java.io.InputStream is = app.getAssets().open(n)) {
            java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream();
            byte[] b = new byte[65536];
            int k;
            while ((k = is.read(b)) > 0) o.write(b, 0, k);
            return o.toByteArray();
        }
    }

    /** 실제 번역 모델로 ZIP 하나를 받아쓰기부터 번역까지 해 보고, 그 대본을 화면에 띄울 준비를 한다. */
    private static void auto(App app) {
        app.work(() -> {
            java.io.File z = new java.io.File(app.getCacheDir(), "work.zip");
            kr.voicecloneai.core.Wav w = kr.voicecloneai.core.Wav.parse(asset(app, "jfk.wav"));
            float[] low = kr.voicecloneai.core.Dsp.resample(w.mono, w.sampleRate, 11000);
            try (java.util.zip.ZipOutputStream o = new java.util.zip.ZipOutputStream(new java.io.FileOutputStream(z))) {
                float[][] x = {low, hum(120, 11000, 1), new float[11000]};
                String[] n = {"voice/speech.wav", "voice/hum.wav", "voice/silent.wav"};
                for (int i = 0; i < n.length; i++) {
                    o.putNextEntry(new java.util.zip.ZipEntry(n[i]));
                    o.write(kr.voicecloneai.core.Wav.write(x[i], 11000, 8, 1, false));
                    o.closeEntry();
                }
            }
            java.io.File dir = new java.io.File(app.getFilesDir(), "drafts");
            kr.voicecloneai.core.Draft d = kr.voicecloneai.core.Draft.open(z, dir);
            long t0 = System.currentTimeMillis();
            boolean all = Auto.run(app, z, d, "en", new kr.voicecloneai.core.Batch.Progress() {
                @Override
                public void at(int n, int t, String what) { Log.i(TAG, "auto " + n + "/" + t + " " + what); }

                @Override
                public boolean cancelled() { return false; }
            });
            Log.i(TAG, "auto " + (System.currentTimeMillis() - t0) + "ms");
            d = kr.voicecloneai.core.Draft.open(z, dir);   // 저장한 것을 다시 읽어서 확인
            for (kr.voicecloneai.core.Draft.Item t : d.items) Log.i(TAG, "auto " + t.file + " | " + t.en + " | " + t.ko + " | " + t.note);
            if (!all || !kr.voicecloneai.core.Phrases.hasHangul(d.items.get(0).ko) || !d.items.get(2).ko.isEmpty())
                throw new IllegalStateException("자동 번역 결과가 이상함");
            Log.i(TAG, "auto short: " + app.mt.korean("Stop! The palace is closed to beggars."));
            app.mt.close();
            app.zip = z;
            app.zipName = "voice.zip";
            app.draft = d;
            app.testDraft = true;
        }, e -> {
            if (e == null) Log.i(TAG, "AUTO_OK");
            else Log.e(TAG, "AUTO_BAD", e);
        });
    }

    /** 고품질 모델로 공개 영어 연설의 목소리를 뽑아 한국어를 말하게 한다. */
    private static void hq(App app) {
        app.work(() -> {
            kr.voicecloneai.core.Wav w = kr.voicecloneai.core.Wav.parse(asset(app, "jfk.wav"));
            float[] low = kr.voicecloneai.core.Dsp.resample(w.mono, w.sampleRate, 11000);
            VoiceStore.Voice v = app.voices.draft("연설", "And so, my fellow Americans, ask not what your country can do for you, ask what you can do for your country.", "en");
            v.sourceRate = 11000;
            app.voices.save(v, low, 11000);
            VoiceStore.write(v.whole(), kr.voicecloneai.core.Wav.write(low, 11000, 16, 1, false));
            VoiceStore.write(v.more(), kr.voicecloneai.core.Wav.write(low, 11000, 16, 1, false));   // 함께 들려줄 구간
            v.moreText = v.transcript;
            String text = "어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.";
            double best = 1;
            for (int seed = 0; seed < 2; seed++) {
                long t0 = System.currentTimeMillis();
                // 두 번째는 원본 대사의 말투까지 들려준다
                app.hq.step = (i, n) -> Log.i(TAG, "hq learn " + i + "/" + n);
                float[] y = app.hq.speak(v, text, seed, seed == 0 ? null : new Hq.Line(new kr.voicecloneai.core.Wav(11000, 16, 1, false, low)));
                long ms = System.currentTimeMillis() - t0;
                String heard = app.asr.run(y, Hq.RATE, "ko").text;
                double miss = kr.voicecloneai.core.Closest.miss(text, heard);
                best = Math.min(best, miss);
                Log.i(TAG, "hq " + seed + " " + ms + "ms " + y.length / (double) Hq.RATE + "s like " + app.similarity.score(v, y, Hq.RATE) + " miss " + miss + " | " + heard);
            }
            app.hq.close();
            app.asr.close();
            if (best > 0.35) throw new IllegalStateException("고품질 음성을 알아들을 수 없음");
        }, e -> {
            if (e == null) Log.i(TAG, "HQ_OK");
            else Log.e(TAG, "HQ_BAD", e);
        });
    }

    /** 자연스러운 모델로 같은 시험을 한다. 원본 대사의 말투를 따라가는 것까지. */
    private static void cb(App app) {
        app.work(() -> {
            kr.voicecloneai.core.Wav w = kr.voicecloneai.core.Wav.parse(asset(app, "jfk.wav"));
            float[] low = kr.voicecloneai.core.Dsp.resample(w.mono, w.sampleRate, 11000);
            VoiceStore.Voice v = app.voices.draft("연설", "And so, my fellow Americans, ask not what your country can do for you, ask what you can do for your country.", "en");
            v.sourceRate = 11000;
            app.voices.save(v, low, 11000);
            String text = "어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.";
            double worst = 0;
            for (int k = 0; k < 3; k++) {
                long t0 = System.currentTimeMillis();
                float[] y = app.cb.speak(v, text, k, k < 2 ? null : new Cb.Line(new kr.voicecloneai.core.Wav(11000, 16, 1, false, low)), k == 2 ? Cb.FOLLOW : Cb.KOREAN);
                long ms = System.currentTimeMillis() - t0;
                String heard = app.asr.run(y, Cb.RATE, "ko").text;
                double miss = kr.voicecloneai.core.Closest.miss(text, heard);
                worst = Math.max(worst, miss);
                Log.i(TAG, "cb " + k + " " + ms + "ms " + y.length / (double) Cb.RATE + "s like " + app.similarity.score(v, y, Cb.RATE) + " miss " + miss + " | " + heard);
            }
            // 다른 사람이 말한 소리를 이 목소리로 바꿔도 같은 말로 들려야 한다
            kr.voicecloneai.core.Wav ko = kr.voicecloneai.core.Wav.parse(asset(app, "tone_ko.wav"));
            long t1 = System.currentTimeMillis();
            float[] c = app.cb.convert(v, ko.mono, ko.sampleRate);
            t1 = System.currentTimeMillis() - t1;
            String was = app.asr.run(ko.mono, ko.sampleRate, "ko").text, is = app.asr.run(c, Cb.RATE, "ko").text;
            Log.i(TAG, "cb 바꾸기 " + t1 + "ms " + ko.seconds() + "s → " + c.length / (double) Cb.RATE + "s miss " + kr.voicecloneai.core.Closest.miss(was, is) + " like " + app.similarity.score(v, c, Cb.RATE) + " | " + was + " | " + is);
            if (kr.voicecloneai.core.Closest.miss(was, is) > 0.35) throw new IllegalStateException("바꾼 소리를 알아들을 수 없음");
            float[] ja = app.cb.speak(v, "こんにちは。わたしは、もりのまほうつかいです。いっしょに、ドラゴンを、たおしましょう。", 5, new Cb.Line(new kr.voicecloneai.core.Wav(11000, 16, 1, false, low)), Cb.FOLLOW);
            Asr.Text j = app.asr.run(ja, Cb.RATE, null);
            Log.i(TAG, "cb 일본어 " + j.lang + " | " + j.text);
            if (!j.lang.equals("ja") || !kr.voicecloneai.core.Phrases.isJapanese(j.text)) throw new IllegalStateException("일본어를 알아듣지 못함");
            app.cb.close();
            app.asr.close();
            VoiceStore.write(v.file(), new byte[1]);
            app.getSharedPreferences("app", 0).edit().putInt("kind", 2).apply();   // 화면에서 모델 고르는 자리를 찍어 보려고
            if (worst > 0.35) throw new IllegalStateException("자연스러운 음성을 알아들을 수 없음");
        }, e -> {
            if (e == null) Log.i(TAG, "CB_OK");
            else Log.e(TAG, "CB_BAD", e);
        });
    }

    /** 지어낸 게임 파일로 해설을 풀고 목소리를 만들어 화면에 띄울 준비를 한다. 만들기는 화면에서 눌러 본다. */
    private static void game(App app, boolean phone) {
        app.work(() -> {
            kr.voicecloneai.core.Wav w = kr.voicecloneai.core.Wav.parse(asset(app, "jfk.wav"));
            float[] x = kr.voicecloneai.core.Dsp.resample(w.mono, w.sampleRate, 48000);
            java.io.File a = new java.io.File(app.getCacheDir(), "a.cpk"), k = new java.io.File(app.getCacheDir(), "k.cpk");
            FakeGame.write(a, k, 70000, kr.voicecloneai.core.Narration.cues(), 1045,
                    new float[][]{java.util.Arrays.copyOfRange(x, 0, 48000 * 7), java.util.Arrays.copyOfRange(x, 48000 * 3, 48000 * 10)},
                    new String[]{"어둠이 내리면 성문이 닫힌다.", "그 전에 반드시 돌아와야 한다.", "「어둠이 내리면」\n성문이 닫힌다.", "어둠이 내리면 성문이 닫힌다.", "그 전에 반드시 돌아와야 한다."});
            kr.voicecloneai.core.Batch.Progress p = new kr.voicecloneai.core.Batch.Progress() {
                @Override
                public void at(int n, int t, String what) { }

                @Override
                public boolean cancelled() { return false; }
            };
            long t0 = System.currentTimeMillis();
            try (java.io.FileInputStream s = new java.io.FileInputStream(a); java.io.FileInputStream t = new java.io.FileInputStream(k)) {
                kr.voicecloneai.core.Narration.prepare(new kr.voicecloneai.core.Cpk(MainActivity.source(s.getChannel())), new kr.voicecloneai.core.Cpk(MainActivity.source(t.getChannel())), 70000, Narrator.dir(app), p);
            }
            kr.voicecloneai.core.Narration n = new kr.voicecloneai.core.Narration(Narrator.dir(app));
            kr.voicecloneai.core.Draft d = kr.voicecloneai.core.Draft.open(n.zip(), new java.io.File(app.getFilesDir(), "drafts"));
            n.fill(d);
            if (phone) {
                java.util.List<PhoneVoice.Kind> l = PhoneVoice.list(app, java.util.Locale.KOREAN);
                for (PhoneVoice.Kind q : l) Log.i(TAG, "phone " + q.id().replace('\t', '|'));
                if (l.isEmpty()) throw new IllegalStateException("한국어 목소리를 찾지 못함");
                app.getSharedPreferences("app", 0).edit().putString("phoneVoice", l.get(0).id()).putInt("way", 1).apply();
                app.narration = n;
                app.zip = n.zip();
                app.zipName = "해설.zip";
                app.draft = d;
                app.testDraft = true;
                return;
            }
            VoiceStore.Voice v = Narrator.voice(app, n, d, p);
            Log.i(TAG, "game " + (System.currentTimeMillis() - t0) + "ms " + d.items.size() + " " + d.items.get(2).ko + " | " + v.name);
            app.getSharedPreferences("app", 0).edit().putString("voice", v.id).putInt("way", 0).apply();
            app.narration = n;
            app.zip = n.zip();
            app.zipName = "해설.zip";
            app.draft = d;
            app.testDraft = true;
        }, e -> {
            if (e == null) Log.i(TAG, "GAME_OK");
            else Log.e(TAG, "GAME_BAD", e);
        });
    }

    /** 타입캐스트: 진짜 서버가 틀린 키를 거절하는지 보고, 그다음은 흉내 낸 서버로 화면을 시험한다. */
    private static void cloud(App app, int credits) {
        app.work(() -> {
            if (credits > 1000) {
                try {
                    new Typecast("wrong-key-for-test").check();
                    throw new IllegalStateException("틀린 키를 받아들임");
                } catch (Typecast.Stop e) {
                    Log.i(TAG, "cloud 진짜 서버: " + e.getMessage());
                    if (!e.getMessage().contains("키가 맞지")) throw new IllegalStateException(e);
                }
            }
            Typecast.saveKey(app, "fake-key-1234567890");
            int[] used = {0}, posts = {0};
            Typecast.net = (method, url, key, body) -> {
                boolean api = url.startsWith("https://api.typecast.ai/");
                if (api != "fake-key-1234567890".equals(key)) throw new java.io.IOException("키를 잘못 보냄 " + url);
                if (url.endsWith("/subscription")) return new Typecast.Reply(200, 0, ("{\"plan\":\"free\",\"limits\":{\"concurrency_limit\":2},\"credits\":{\"plan_credits\":" + credits + ",\"used_credits\":" + used[0] + "}}").getBytes("UTF-8"));
                if (url.endsWith("/v3/voices")) return new Typecast.Reply(200, 0, ("[{\"voice_id\":\"uc_1\",\"voice_name\":{\"kor\":\"복제\"},\"voice_type\":\"custom\",\"models\":[{\"version\":\"ssfm-v30\"}]},"
                        + "{\"voice_id\":\"tc_1\",\"voice_name\":{\"eng\":\"Old\",\"kor\":\"옛날이\"},\"voice_type\":\"original\",\"gender\":\"female\",\"models\":[{\"version\":\"ssfm-v21\"}]},"
                        + "{\"voice_id\":\"tc_2\",\"voice_name\":{\"eng\":\"Teller\",\"kor\":\"이야기꾼\"},\"voice_type\":\"original\",\"gender\":\"female\",\"age\":\"middle_age\",\"use_cases\":[\"Audiobook\",\"Game\"],\"models\":[{\"version\":\"ssfm-v30\"},{\"version\":\"ssfm-v31\"}],\"preview_url\":\"https://static2.typecast.ai/a.mp3\"},"
                        + "{\"voice_id\":\"tc_3\",\"voice_name\":{\"kor\":\"아저씨\"},\"voice_type\":\"original\",\"gender\":\"male\",\"models\":[{\"version\":\"ssfm-v30\"}],\"preview_url\":null}]").getBytes("UTF-8"));
                float[] x = new float[44100 * 2];
                for (int i = 0; i < x.length; i++) x[i] = (float) (.3 * Math.sin(i * .03) * Math.min(1, i / 4000.0));
                if (api) {
                    if (posts[0]++ == 1) return new Typecast.Reply(429, 1, new byte[0]);
                    Log.i(TAG, "cloud 보냄 " + new String(body, "UTF-8"));
                    try {
                        used[0] += new org.json.JSONObject(new String(body, "UTF-8")).getString("text").length();
                    } catch (org.json.JSONException e) {
                        throw new java.io.IOException(e);
                    }
                }
                return new Typecast.Reply(200, 0, kr.voicecloneai.core.Wav.write(x, 44100, 16, 1, false));
            };
            android.content.SharedPreferences.Editor e = app.getSharedPreferences("app", 0).edit().putInt("way", 3);
            if (credits > 1000) e.remove("cloudVoice");
            else e.putString("cloudVoice", "tc_3\t아저씨\tssfm-v30");
            e.apply();
            app.testDraft = true;
        }, e -> {
            if (e == null) Log.i(TAG, "CLOUD_OK");
            else Log.e(TAG, "CLOUD_BAD", e);
        });
    }

    /** 만들어 둔 5줄을 한 파일로 이어, 다른 곳에서 만든 파일인 것처럼 가져오게 한다. */
    private static void bring(App app) {
        app.work(() -> {
            java.util.List<AudioIn.Clip> l = new java.util.ArrayList<>();
            StringBuilder names = new StringBuilder();
            for (String f : new java.util.TreeSet<>(app.narration.made.keySet())) {
                kr.voicecloneai.core.Wav w = kr.voicecloneai.core.Wav.parse(VoiceStore.readFile(app.narration.made.get(f)));
                float[] x = java.util.Arrays.copyOf(kr.voicecloneai.core.Dsp.trimSilence(w.mono, w.sampleRate, 0.05), w.mono.length + w.sampleRate * 4 / 5);
                l.add(new AudioIn.Clip(x, w.sampleRate));
                names.append(f).append('\n');
            }
            int n = 0, at = 0;
            for (AudioIn.Clip c : l) n += c.x.length;
            float[] all = new float[n];
            for (AudioIn.Clip c : l) {
                System.arraycopy(c.x, 0, all, at, c.x.length);
                at += c.x.length;
            }
            java.io.File f = new java.io.File(app.getCacheDir(), "이어 읽은 것.wav");
            VoiceStore.write(f, kr.voicecloneai.core.Wav.write(all, l.get(0).rate, 16, 1, false));
            app.getSharedPreferences("app", 0).edit().putString("copied", names.toString()).putInt("way", 2).apply();
            app.testBring = android.net.Uri.fromFile(f);
            app.testDraft = true;
        }, e -> {
            if (e == null) Log.i(TAG, "BRING_OK");
            else Log.e(TAG, "BRING_BAD", e);
        });
    }

    /** 화면에서 만든 대사가 모드 파일에 들어가는지 본다. */
    private static void pack(App app) {
        app.work(() -> {
            kr.voicecloneai.core.Narration n = new kr.voicecloneai.core.Narration(Narrator.dir(app));
            java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream();
            int put = n.pack(o, Narrator.howTo(n, n.made.size()));
            Log.i(TAG, "game pack " + put + " " + o.size());
            java.io.File z = new java.io.File(app.getCacheDir(), "mod.zip");
            VoiceStore.write(z, o.toByteArray());
            try (kr.voicecloneai.core.Album a = kr.voicecloneai.core.Album.open(z, "mod.zip", new java.io.File(app.getCacheDir(), "listen.awb"), n, null)) {
                kr.voicecloneai.core.Wav w = a.tracks.get(0).sound();
                Log.i(TAG, "game listen " + a.tracks.size() + " " + a.tracks.get(0).name + " " + a.tracks.get(0).dubbed + " " + w.seconds() + "s | " + a.tracks.get(0).text);
                if (a.tracks.size() != 5 || !Boolean.TRUE.equals(a.tracks.get(0).dubbed)) throw new IllegalStateException("완성된 파일을 듣지 못함");
            }
            for (java.util.Map.Entry<String, java.io.File> f : n.made.entrySet()) {
                kr.voicecloneai.core.Wav w = kr.voicecloneai.core.Wav.parse(VoiceStore.readFile(f.getValue()));
                Log.i(TAG, "game " + f.getKey() + " " + (n.cloud(f.getKey()) ? "cloud " : "") + f.getValue().getName().substring(0, 4) + " " + w.describe() + " " + w.seconds() + "s | " + app.asr.run(w.mono, w.sampleRate, "ko").text);
            }
            // 폰의 목소리: 한국어가 없는 가상 기기에서는 영어로라도 소리가 나오는지 본다
            java.util.List<PhoneVoice.Kind> ko = PhoneVoice.list(app, java.util.Locale.KOREAN), en = PhoneVoice.list(app, java.util.Locale.ENGLISH);
            Log.i(TAG, "game phone ko " + ko.size() + " en " + en.size() + " " + (en.isEmpty() ? "" : en.get(0).id().replace('\t', '|')));
            if (!ko.isEmpty() || !en.isEmpty()) {
                boolean k = !ko.isEmpty();
                try (PhoneVoice p = PhoneVoice.open(app, k ? ko.get(0) : en.get(0), k ? java.util.Locale.KOREAN : java.util.Locale.ENGLISH, 1f)) {
                    for (int i = 0; i < 2; i++) {
                        long t = System.currentTimeMillis();
                        float[] x = p.speak(k ? "그 전에 반드시 돌아와야 한다." : "You must come back before the night falls.");
                        Log.i(TAG, "game phone " + (System.currentTimeMillis() - t) + "ms " + x.length / 24000.0 + "s | " + app.asr.run(x, 24000, k ? "ko" : "en").text);
                    }
                }
            }
            app.asr.close();
            if (put != 5) throw new IllegalStateException("넣은 수가 다름");
        }, e -> {
            if (e == null) Log.i(TAG, "PACK_OK");
            else Log.e(TAG, "PACK_BAD", e);
        });
    }

    @Override
    public void onReceive(Context c, Intent in) {
        App app = (App) c.getApplicationContext();
        if (in.hasExtra("game")) {
            game(app, false);
            return;
        }
        if (in.hasExtra("phone")) {
            game(app, true);
            return;
        }
        if (in.hasExtra("cloud")) {
            cloud(app, in.getIntExtra("cloud", 15000));
            return;
        }
        if (in.hasExtra("bring")) {
            bring(app);
            return;
        }
        if (in.hasExtra("pack")) {
            pack(app);
            return;
        }
        if (in.hasExtra("hq")) {
            hq(app);
            return;
        }
        if (in.hasExtra("cb")) {
            cb(app);
            return;
        }
        if (in.hasExtra("auto")) {
            auto(app);
            return;
        }
        app.work(() -> {
            Log.i(TAG, "engine " + Engine.version());
            kr.voicecloneai.core.Wav w = kr.voicecloneai.core.Wav.parse(asset(app, "jfk.wav"));
            // 게임 음성과 같은 11kHz 대역으로 낮춰서 시험한다
            float[] low = kr.voicecloneai.core.Dsp.resample(w.mono, w.sampleRate, 11000);
            long t0 = System.currentTimeMillis();
            Asr.Text heard = app.asr.run(low, 11000, null);
            Log.i(TAG, "asr " + heard.lang + " " + (System.currentTimeMillis() - t0) + "ms: " + heard.text);
            if (!heard.lang.equals("en") || !heard.text.toLowerCase(java.util.Locale.ROOT).contains("what your country can do for you"))
                throw new IllegalStateException("받아쓰기 결과가 이상함");
            app.asr.close();
            // 게임 대사처럼 여러 개를 이은 긴 파일을 화면에 넣어 본다
            java.util.List<AudioIn.Clip> l = new java.util.ArrayList<>();
            for (int i = 0; i < 3; i++) l.add(new AudioIn.Clip(low, 11000));
            app.testClip = AudioIn.Clip.join(l);
            VoiceStore.Voice v = app.voices.draft("시험", "시험 문장", "ko");
            v.sourceRate = 11000;
            app.voices.save(v, hum(120, 11000, 1), 11000);
            double same = app.similarity.score(v, hum(120, 24000, 2), 24000), other = app.similarity.score(v, hum(260, 24000, 3), 24000);
            // 여러 녹음을 이은 소리에서 뽑은 특징: 다른 사람(다른 높이의 소리)이 섞여도 고른 목소리를 따라야 한다
            AudioIn.Clip mine = new AudioIn.Clip(hum(120, 11000, 4), 11000);
            AudioIn.Clip mixed = AudioIn.Clip.join(java.util.Arrays.asList(mine, new AudioIn.Clip(hum(120, 11000, 5), 11000), new AudioIn.Clip(hum(260, 11000, 6), 11000)));
            float[] print = app.similarity.print(mixed, mine);
            VoiceStore.write(v.print(), Similarity.pack(print));
            app.similarity.forget();
            double same2 = app.similarity.score(v, hum(120, 24000, 2), 24000), other2 = app.similarity.score(v, hum(260, 24000, 3), 24000);
            Log.i(TAG, "print same " + same2 + " other " + other2);
            if (!(same2 > other2 + 0.2)) throw new IllegalStateException("목소리 특징이 이상함");
            app.voices.delete(v);
            Log.i(TAG, "similarity same " + same + " other " + other);
            if (Double.isNaN(same) || Double.isNaN(other) || same <= other) throw new IllegalStateException("유사도 순서가 이상함");
            try {
                app.engine.speak(v, "가", 0, 0.5);
                throw new IllegalStateException("모델 없이 소리가 나옴");
            } catch (java.io.IOException e) {
                Log.i(TAG, "no model: " + e.getMessage());
            }
        }, e -> {
            if (e == null) Log.i(TAG, "PASS");
            else Log.e(TAG, "FAIL", e);
        });
    }
}
