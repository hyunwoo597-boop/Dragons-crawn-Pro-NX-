import kr.voicecloneai.core.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.zip.*;

public class CoreTest {
    static int n;
    static void ok(boolean c, String m) { n++; if (!c) throw new AssertionError(m); System.out.println("ok  " + m); }
    static float[] tone(double hz, int rate, double sec, double amp) {
        float[] x = new float[(int) (rate * sec)];
        for (int i = 0; i < x.length; i++) x[i] = (float) (amp * Math.sin(2 * Math.PI * hz * i / rate));
        return x;
    }
    static double pitch(float[] x, int rate) {
        int a = x.length / 4, w = Math.min(rate / 5, x.length / 2), lo = rate / 500, hi = rate / 60;
        double[] c = new double[hi]; double top = 0;
        for (int l = lo; l < hi; l++) { for (int i = 0; i < w; i++) c[l] += x[a + i] * x[a + i + l]; top = Math.max(top, c[l]); }
        for (int l = lo + 1; l < hi - 1; l++) if (c[l] > 0.9 * top && c[l] >= c[l - 1] && c[l] >= c[l + 1]) return (double) rate / l;
        return 0;
    }
    static byte[] zip(Map<String, byte[]> m) throws IOException {
        ByteArrayOutputStream b = new ByteArrayOutputStream();
        try (ZipOutputStream z = new ZipOutputStream(b)) { for (Map.Entry<String, byte[]> e : m.entrySet()) { z.putNextEntry(new ZipEntry(e.getKey())); z.write(e.getValue()); z.closeEntry(); } }
        return b.toByteArray();
    }
    static File tmp(byte[] b) throws IOException { File f = File.createTempFile("coretest", ".zip"); try (FileOutputStream o = new FileOutputStream(f)) { o.write(b); } f.deleteOnExit(); return f; }
    static Map<String, byte[]> unzip(byte[] b) throws IOException {
        Map<String, byte[]> m = new LinkedHashMap<>(); ZipInputStream z = new ZipInputStream(new ByteArrayInputStream(b)); ZipEntry e;
        while ((e = z.getNextEntry()) != null) m.put(e.getName(), z.readAllBytes()); return m;
    }

    public static void main(String[] a) throws Exception {
        for (int bits : new int[]{8, 16, 24, 32}) for (int ch : new int[]{1, 2}) {
            float[] x = tone(300, 11000, 0.5, 0.5);
            Wav w = Wav.parse(Wav.write(x, 11000, bits, ch, false));
            double e = 0; for (int i = 0; i < x.length; i++) e = Math.max(e, Math.abs(w.mono[i] - x[i]));
            ok(w.bits == bits && w.channels == ch && w.mono.length == x.length && e < (bits == 8 ? 0.02 : 0.001), "WAV 왕복 " + bits + "bit " + ch + "ch");
        }
        ok(Wav.parse(Wav.write(new float[]{0, .5f, -1}, 24000, 32, 1, true)).isFloat, "float WAV");
        ok(Wav.write(new float[3], 11000, 8, 1, false).length == 48, "홀수 길이 8bit는 짝수로 채움");
        try { Wav.parse(new byte[50]); ok(false, "x"); } catch (IOException e) { ok(true, "잘못된 WAV 거부"); }

        float[] t = tone(200, 24000, 1, 0.5), d = Dsp.resample(t, 24000, 11000);
        ok(d.length == 11000 && Math.abs(pitch(d, 11000) - 200) < 3 && Math.abs(Dsp.rms(d) - Dsp.rms(t)) < 0.01, "24k→11k 음높이와 음량 유지");
        ok(Dsp.rms(Dsp.resample(tone(9000, 24000, 1, 0.5), 24000, 11000)) < 0.01, "접힘 잡음 차단");
        float[] s = Dsp.stretch(tone(150, 24000, 2, 0.5), 24000, 1.5);
        ok(Math.abs(s.length - 32000) < 5 && Math.abs(pitch(s, 24000) - 150) < 3 && Dsp.rms(s) > 0.3, "1.5배속에서 음높이 유지");
        Dsp.Fit f = Dsp.fitLength(tone(150, 11000, 2, .5), 11000, 15000, 1.6);
        ok(f.samples.length == 15000 && !f.cut && f.speed > 1.4, "빠르게 해서 정확한 길이");
        f = Dsp.fitLength(tone(150, 11000, 4, .5), 11000, 11000, 1.6);
        ok(f.samples.length == 11000 && f.cut, "너무 길면 잘림 표시");
        f = Dsp.fitLength(tone(150, 11000, 1, .5), 11000, 22000, 1.6);
        ok(f.samples.length == 22000 && !f.cut && f.samples[21000] == 0, "짧으면 무음 채움");

        String tsv = "\uFEFF파일명\t한국어 대사\t목소리\r\nvoice\\A.WAV\t안녕, 왕자여.\t재파\r\nb.wav\t\t\r\nc.wav\t\"따옴표 \"\"안\"\"\"\r\n";
        Script sc = Script.parse(tsv.getBytes(StandardCharsets.UTF_8));
        ok(sc.lines.size() == 2 && sc.find("voice/a.wav").voice.equals("재파") && sc.find("x/c.wav").text.equals("따옴표 \"안\""), "대본 읽기");
        ok(Script.parse("a.wav,\"네, 알겠습니다\"".getBytes("x-windows-949")).find("a.wav").text.equals("네, 알겠습니다"), "CP949 CSV 대본");
        ok(!Batch.safeName("../a") && !Batch.safeName("a/../../b") && !Batch.safeName("/etc") && !Batch.safeName("C:\\x") && Batch.safeName("소리/가.wav"), "경로 탈출 차단");

        Map<String, byte[]> in = new LinkedHashMap<>();
        in.put("v/a.wav", Wav.write(tone(180, 11000, 1, .4), 11000, 8, 1, false));
        in.put("v/b.wav", Wav.write(tone(180, 22050, .5, .4), 22050, 16, 2, false));
        in.put("v/c.wav", Wav.write(tone(180, 11000, 1, .4), 11000, 8, 1, false));
        in.put("읽어보기.txt", "hi".getBytes());
        File zf = tmp(zip(in)), cache = java.nio.file.Files.createTempDirectory("cache").toFile();
        Script job = Script.parse("v/a.wav\t가\nv/b.wav\t나나\nv/c.wav\t다\t없는목소리\nz.wav\t라".getBytes(StandardCharsets.UTF_8));
        int[] calls = {0}; boolean[] stop = {false};
        Batch.Synth syn = new Batch.Synth() {
            public float[] speak(String x, String v, Wav o) { calls[0]++; return tone(150, 24000, x.length() * 1.0, .2); }
            public double similarity(float[] y, String v) { return 0.3; }
            public String voiceId(String v) { return v.isEmpty() ? "기본" : null; }
        };
        Batch.Progress pr = new Batch.Progress() { public void at(int i, int c, String m) {} public boolean cancelled() { return stop[0] && calls[0] >= 1; } };
        stop[0] = true;
        Batch.Report r = Batch.run(zf, job, syn, new Batch.Options(), cache, new ByteArrayOutputStream(), pr);
        ok(r.cancelled && calls[0] == 1, "취소");
        stop[0] = false;
        ByteArrayOutputStream bo = new ByteArrayOutputStream();
        r = Batch.run(zf, job, syn, new Batch.Options(), cache, bo, pr);
        ok(r.reused == 1 && r.made == 1 && r.failed == 1 && r.cut == 1 && r.low == 2 && calls[0] == 2 && r.unused.size() == 1, "이어하기, 실패와 잘림 기록");
        Map<String, byte[]> o = unzip(bo.toByteArray());
        Wav wa = Wav.parse(o.get("v/a.wav")), wb = Wav.parse(o.get("v/b.wav"));
        ok(wa.sampleRate == 11000 && wa.bits == 8 && wa.mono.length == 11000 && wb.sampleRate == 22050 && wb.channels == 2 && wb.bits == 16 && wb.mono.length == 11025, "원본 규격과 샘플 수 유지");
        ok(Arrays.equals(o.get("v/c.wav"), in.get("v/c.wav")) && Arrays.equals(o.get("읽어보기.txt"), in.get("읽어보기.txt")), "실패와 나머지 파일은 원본 그대로");
        ok(Math.abs(Dsp.activeRms(wa.mono, 11000) - 0.283) < 0.03, "원본 음량에 맞춤");
        Map<String, byte[]> bad = new LinkedHashMap<>(); bad.put("../x.wav", new byte[1]);
        File dd = java.nio.file.Files.createTempDirectory("d").toFile();
        try { Draft.open(tmp(zip(bad)), dd); ok(false, "x"); } catch (IOException e) { ok(true, "위험한 ZIP 거부"); }

        Draft df = Draft.open(zf, dd);
        ok(df.items.size() >= 3 && df.items.get(0).toHear() && df.items.get(0).seconds > 0.5, "ZIP에서 대본 만들기 " + df.items.size());
        df.items.get(0).en = "\"Halt!\" he said"; ok(df.items.get(0).toTranslate(), "번역할 줄"); df.items.get(0).ko = "멈춰라!\t거기"; df.items.get(1).note = Draft.SILENT; df.items.get(2).voice = "해설"; df.save();
        Draft d2 = Draft.open(zf, dd);
        ok(d2.items.get(0).en.equals("\"Halt!\" he said") && d2.items.get(0).ko.equals("멈춰라! 거기") && !d2.items.get(1).toHear() && d2.items.get(2).voice.equals("해설") && d2.items.get(2).toHear(), "대본 이어서 쓰기");
        ok(Script.parse(d2.toTsv()).lines.size() == 1 && Script.parse(d2.toTsv()).find(d2.items.get(0).file).text.equals("멈춰라! 거기"), "더빙은 채운 줄만");
        d2.items.get(0).mood = "분노 강하게"; d2.save(); Draft d3 = Draft.open(zf, dd);
        ok(d3.items.get(0).mood.equals("분노 강하게") && d3.items.get(1).mood.isEmpty() && Script.parse(d3.toTsv()).find(d3.items.get(0).file).mood.equals("분노 강하게"), "대본에 감정 적어 두기");
        ok(Mood.of("분노").level == 1 && Mood.of(" 슬픔  약하게").toString().equals("슬픔 약하게") && Mood.of("배고픔") == null && Mood.of("") == null && Mood.of("분노 아주") == null, "감정 읽기");
        java.util.Set<String> orders = new java.util.HashSet<>(); for (int i = 0; i < Mood.NAMES.length; i++) for (int k = 0; k < 3; k++) orders.add(i + new Mood.Pick(i, k).order());
        ok(orders.size() == Mood.NAMES.length * 3 && Mood.of(new Mood.Pick(8, 2).toString()).order().equals(new Mood.Pick(8, 2).order()), "감정마다 세기 셋");
        ok(Mood.guess("어서 몸을 피해라!", 2).toString().equals("다급함 강하게") && Mood.guess("그는 눈물을 흘리며 슬퍼했다.", 0).toString().equals("슬픔 약하게") && Mood.guess("그대는 낡은 여관의 문을 열었다.", 1).kind == 0, "글을 보고 감정 고르기");
        String f1 = d2.items.get(1).file; int filled = d2.fill(("파일명\t한국어 대사\t목소리\t길이(초)\t참고\r\n" + f1.substring(f1.lastIndexOf('/') + 1) + "\t안녕\t\t1.0\t압축된 게임 음성\r\n없는것.wav\tx").getBytes(StandardCharsets.UTF_8));
        ok(filled == 1 && d2.items.get(1).ko.equals("안녕") && d2.items.get(0).ko.equals("멈춰라! 거기"), "예전 대본 불러오기");
        d2.items.get(1).ko = "아주아주아주 긴 대사를 짧은 소리에 넣습니다"; ok(d2.items.get(1).tooLong(), "긴 대사 알림");
        ok(Draft.speech("[Music] (grunts)", .1).isEmpty() && Draft.speech("Thank you.", .6).isEmpty() && Draft.speech("Thank you.", .05).equals("Thank you.") && Draft.speech(" (sighs) Not  yet.", .1).equals("Not yet."), "효과음과 지어낸 말 거르기");
        ok(Draft.speech("Oh, oh, oh!", .1).isEmpty() && Draft.speech("Ha ha ha! Ugh... Argh!", .1).isEmpty() && !Draft.speech("Oh no!", .1).isEmpty() && !Draft.speech("Ha! Fool.", .1).isEmpty() && !Draft.speech("Help me", .1).isEmpty(), "비명과 웃음은 원본 그대로");
        ok(Prompt.clean(" \"멈춰라!\" ").equals("멈춰라!") && Prompt.clean("...").isEmpty() && Prompt.head().endsWith("user<|end_header_id|>\n\n"), "번역문 다듬기");

        final double[][] plan = {{.56, .1}, {.74, .6}, {.70, .05}, {.60, 0}, {.90, 0}}; final int[] spoke = {0}, heard = {0}; final int[] stopAt = {99};
        Closest.Maker mk = new Closest.Maker() {
            public float[] speak(double st, long seed) { return spoke[0] >= stopAt[0] ? null : new float[]{spoke[0]++}; }
            public double like(float[] p) { return plan[(int) p[0]][0]; }
            public double miss(float[] p) { heard[0]++; return plan[(int) p[0]][1]; }
            public void at(int i, int n, double b) { }
            public boolean cancelled() { return false; }
        };
        Closest.Take tk = Closest.find(mk, new double[]{.5, 1, 1.5, .7}, 0, .8);
        ok(tk.pcm[0] == 2 && tk.like == .70 && tk.strength == 1.5 && tk.first == .56 && tk.tried == 4 && heard[0] == 3, "뭉개진 것은 빼고 가장 닮은 것");
        spoke[0] = 0; ok(Closest.find(mk, new double[]{.5, 1, 1.5, .7, 1}, 0, .69).tried == 3, "충분히 닮으면 멈춤");
        spoke[0] = 0; stopAt[0] = 1; ok(Closest.find(mk, new double[]{.5, 1}, 0, .8).pcm[0] == 0, "취소하면 지금까지의 최고"); stopAt[0] = 0; spoke[0] = 0; ok(Closest.find(mk, new double[]{.5}, 0, .8) == null, "처음에 취소");
        ok(Closest.miss("멈춰라! 거기 누구냐?", "멈춰라 거기 누구냐") == 0 && Closest.miss("멈춰라 거기 누구냐", "멈춰라 거기 누구야") < .2 && Closest.miss("멈춰라 거기 누구냐", "감사합니다") > .6, "발음 확인");

        ok(Draft.speech("やあっ！ とうっ！", 0.2).isEmpty() && Draft.speech("ふふふ", 0.2).isEmpty() && !Draft.speech("たとえ死んでも", 0.2).isEmpty()
                && !Draft.speech("行くわよ！", 0.2).isEmpty(), "일본어 기합과 대사 가리기");
        ok(Phrases.isJapanese("行くわよ") && !Phrases.isJapanese("가자") && !Phrases.isJapanese("Let's go"), "일본어 알아보기");
        List<String> sp = Say.pieces("그의 아름다움은 맑은 하늘에 떠오르는 달과 같았다. 그런데 술탄이 외국 땅에서 싸우겠다고 왕국을 떠났지. 재상 자파가 바로 이때를 노려 왕국을 손에 넣었다! 정말...? 그래.");
        ok(sp.size() == 2 && sp.get(1).startsWith("재상") && sp.get(1).endsWith("정말...? 그래.") && String.join(" ", sp).contains("떠났지. 재상"), "문장에서 나누기 " + sp);
        StringBuilder lg = new StringBuilder(); for (int i = 0; i < 60; i++) lg.append("아주 긴 "); boolean fit = true; for (String x : Say.pieces(lg.toString())) fit &= Say.letters(x) <= 95; ok(fit && Say.letters(String.join("", Say.pieces(lg.toString()))) == 180, "긴 문장 나누기");
        ok(Say.pieces("안녕").size() == 1 && Say.pieces("...").isEmpty() && Say.korean("각A").equals("[ko]\u1100\u1161\u11a8a"), "자모로 풀기");

        float[] talk = new float[11000 * 30];   // 1.2초 말하고 0.5초 쉬기, 12초부터는 2.5초 쉬고 다시
        for (double p = 0.5; p < 28; p += p > 11 && p < 13 ? 3.7 : 1.7) { float[] y = tone(150, 11000, 1.2, .4); System.arraycopy(y, 0, talk, (int) (p * 11000), y.length); }
        List<Phrases.Range> rs = Phrases.candidates(talk, 11000);
        ok(rs.size() >= 2 && rs.get(0).seconds() >= 5 && rs.get(0).seconds() <= 9.6, "좋은 구간 고르기 " + rs.get(0).seconds());
        for (Phrases.Range q : rs) { int i0 = (int) (q.from * 11000), i1 = Math.min(talk.length - 1, (int) (q.to * 11000)); ok(talk[i0] == 0 && talk[i1] == 0, "말 중간을 자르지 않음"); }
        ok(Phrases.tooLittleText("Hello there", Arrays.copyOf(talk, 110000), 11000, false) && Phrases.hasHangul("a가") && !Phrases.hasHangul("abc"), "짧은 글과 한글 감지");

        if (a.length > 0) {
            Draft g = Draft.open(new File(a[0]), dd);
            int noisy = 0, broken = 0; for (Draft.Item q : g.items) { if (q.note.equals(Draft.NOISE)) noisy++; if (q.note.startsWith(Draft.BROKEN)) broken++; }
            ok(g.items.size() == 156 && broken == 0, "실제 게임 ZIP 156개 (잡음 표시 " + noisy + "개)");
            // 게임 파일 다시 만들기: 풀어서 다시 압축해 넣은 뒤, 다시 풀어 원래 샘플과 견준다
            Map<String, byte[]> gz = unzip(java.nio.file.Files.readAllBytes(java.nio.file.Paths.get(a[0]))); byte[] dat = gz.get("NISDIGI.DAT");
            Map<Integer, byte[]> snd = new HashMap<>(); long was = 0, is = 0;
            for (String q : gz.keySet()) if (q.contains("NIS_")) { byte[] w = Nis.restore(q, gz.get(q)); byte[] pcm = Arrays.copyOfRange(w, 44, w.length); snd.put(Integer.parseInt(q.replaceAll(".*NIS_|\\.wav", "")), pcm); byte[] enc = NisDat.encode(pcm); was += gz.get(q).length - 51; is += enc.length; }
            byte[] w0 = gz.get("voice_wav/NIS_27001.wav"), e0 = NisDat.encode(snd.get(27001)); ok(e0.length <= w0.length - 51, "한 개 압축 " + e0.length + " / " + (w0.length - 51));
            ok(snd.size() == 71 && is <= was, "게임 압축 다시 하기: 원래 " + was + "바이트, 새로 " + is + "바이트");
            Map<Integer, byte[]> one = new HashMap<>(); one.put(27001, snd.get(27001)); byte[] nd = NisDat.rebuild(dat, one);
            Map<Integer, byte[]> loud = new HashMap<>(); Random rn = new Random(1); byte[] ns = new byte[snd.get(27005).length]; for (int i = 0; i < ns.length; i++) ns[i] = (byte) (128 + 90 * Math.sin(i * .3) + 20 * rn.nextGaussian()); loud.put(27005, ns);
            for (byte[] gd : new byte[][]{dat, NisDat.rebuild(dat, snd), nd, NisDat.rebuild(dat, loud)}) {
                int ix = le(gd, 0, 4), pp = ix + le(gd, ix + 6, 2), cnt = le(gd, pp, 2), good = 0, close = 0; pp += 2;
                for (int k = 0; k < cnt; k++, pp += 11) {
                    int id = le(gd, pp, 2), off = le(gd, pp + 2, 4), len = le(gd, pp + 6, 2), sum = 0; for (int i = 0; i <= len; i++) sum += gd[off + i];
                    byte[] w = new byte[44 + len - 6]; byte[] h = Wav.write(new float[1], 11000, 8, 1, false); System.arraycopy(h, 0, w, 0, 44); System.arraycopy(gd, off + 7, w, 44, len - 6);
                    byte[] back = Nis.restore("NIS_" + id + ".wav", w); if ((sum & 255) != 255 || back == w) continue; good++;
                    byte[] want = snd.get(id); int off1 = 0; if (back.length - 44 == want.length) { for (int i = 0; i < want.length; i++) if (Math.abs((back[44 + i] & 255) - (want[i] & 255)) > 1) off1++; if (off1 == 0) close++; }
                }
                ok(ix + le(gd, 4, 2) == gd.length && cnt == 71 && good == 71 && close >= 70, "NISDIGI.DAT 다시 만들기: " + good + "개 모두 풀림, 원래 소리와 같음 " + close + ", " + gd.length + "바이트");
            }
            if (a.length > 1) try (ZipFile z = new ZipFile(a[0]); ZipFile w = new ZipFile(a[1])) {
                int same = 0; Map<String, ZipEntry> m = new HashMap<>(); for (ZipEntry e : Collections.list(w.entries())) m.put(e.getName().substring(e.getName().lastIndexOf('/') + 1), e);
                for (ZipEntry e : Collections.list(z.entries())) { ZipEntry fz = m.get(e.getName().substring(e.getName().lastIndexOf('/') + 1)); if (fz == null) continue;
                    Wav p = Wav.parse(Nis.restore(e.getName(), z.getInputStream(e).readAllBytes())), q = Wav.parse(w.getInputStream(fz).readAllBytes()); if (p.sampleRate == q.sampleRate && Arrays.equals(p.mono, q.mono)) same++; }
                ok(same == 77, "다른 구현으로 푼 결과와 일치 " + same + "개");
                Wav v = Wav.parse(w.getInputStream(m.get("NIS_27001.wav")).readAllBytes()); float[] fb = Fbank.compute(Dsp.resample(v.mono, 11000, 16000));
                try (DataOutputStream o2 = new DataOutputStream(new FileOutputStream("/tmp/fb.bin"))) { for (float q : fb) o2.writeFloat(q); }
            }
        }
        narration();
        match();
        System.out.println(n + "개 시험 통과");
    }

    /** 가짜 게임 파일로 해설을 풀고, 몇 줄을 바꿔 다시 묶고, 묶은 것을 다시 읽는다. */
    static void narration() throws Exception {
        float[] st = new float[48000]; for (int i = 0; i < st.length; i++) st[i] = (float) (.3 * Math.sin(i * .05) + .1 * Math.sin(i * .31));
        byte[] hb = Hca.encode(st, 48000, 341); float[] back = Hca.decode(hb, 0); double err = 0, pow = 0; for (int i = 0; i < st.length; i++) { err += Math.pow(st[i] - back[i], 2); pow += st[i] * st[i]; }
        ok(back.length == st.length && 10 * Math.log10(pow / err) > 30, "HCA 왕복 SNR " + Math.round(10 * Math.log10(pow / err)) + "dB");
        byte[] broken = hb.clone(); broken[500] ^= 1; try { Hca.decode(broken, 0); ok(false, "깨진 HCA"); } catch (IOException e) { ok(true, "깨진 HCA는 거절"); }
        ok(Say.numbers("탈리스만 9개를 70세 노인 3명이 20명에게, 105호 2권").equals("탈리스만 아홉 개를 칠십 세 노인 세 명이 스무 명에게, 백오 호 두 권"), "숫자 읽기: " + Say.numbers("탈리스만 9개를 70세 노인 3명이 20명에게, 105호 2권"));
        int[] cues = Narration.cues(), lines = Narration.lines(); boolean up = cues.length == 847 && lines.length == 847; for (int i = 1; i < cues.length; i++) up &= cues[i] > cues[i - 1] && lines[i] > lines[i - 1];
        ok(up && cues[404 - 380] >= 0, "해설 번호 847개");
        File dir = java.nio.file.Files.createTempDirectory("nar").toFile(), a = new File(dir, "a.cpk"), k = new File(dir, "k.cpk"), w = new File(dir, "w");
        String[] ko = new String[60]; for (int i = 0; i < ko.length; i++) ko[i] = i % 7 == 3 ? "@c(17)같은 대사@/c입니다." : "「" + i + "번」 대사\n입니다.";
        kr.voicecloneai.FakeGame.write(a, k, 70000, cues, 1045, new float[][]{st, Arrays.copyOf(st, 30000)}, ko);
        try (RandomAccessFile ra = new RandomAccessFile(a, "r"); RandomAccessFile rk = new RandomAccessFile(k, "r")) {
            Batch.Progress p = new Batch.Progress() { public void at(int d, int t, String f) {} public boolean cancelled() { return false; } };
            ok(Narration.prepare(new Cpk(file(ra)), new Cpk(file(rk)), 70000, w, p), "해설 풀기");
            Narration nar = new Narration(w); Draft d = Draft.open(nar.zip(), new File(dir, "d")); nar.fill(d);
            ok(d.items.size() == 60 && d.items.get(0).file.equals("70000.wav") && d.items.get(3).ko.equals("같은 대사입니다.") && !d.items.get(0).en.isEmpty() && nar.name().equals("소서리스"), "대본 " + d.items.size() + "줄: " + d.items.get(1).ko);
            d.items.get(1).ko = "고친 대사"; d.save(); Draft d2 = Draft.open(nar.zip(), new File(dir, "d")); new Narration(w).fill(d2); ok(d2.items.get(1).ko.equals("고친 대사"), "고친 대본을 덮어쓰지 않음");
            int at = 4; while (!d.items.get(at).ko.equals(d.items.get(3).ko)) at++; final int twin = at;
            int[] calls = new int[1]; Batch.Synth sy = new Batch.Synth() { public float[] speak(String t, String v, Wav o) { calls[0]++; float[] x = new float[24000 * 2]; for (int i = 0; i < x.length; i++) x[i] = (float) (.2 * Math.sin(i * .1)); return x; } public String voiceId(String v) { return "v"; } public double similarity(float[] x, String v) { return .5; } };
            Batch.Options o = new Batch.Options(); o.exactLength = false; o.only = new HashSet<>(Arrays.asList("70000.wav", "70001.wav", d.items.get(3).file, d.items.get(twin).file)); o.made = nar::keep;
            Batch.Report r = Batch.run(nar.zip(), Script.parse(d.toTsv()), sy, o, new File(dir, "made"), null, p);
            ok(r.made == 3 && r.reused == 1 && calls[0] == 3 && r.failed == 0 && nar.made.size() == 4 && new Narration(w).made.size() == 4, "고른 줄만, 같은 대사는 한 번만 만듦: " + r.made + "+" + r.reused);
            o.again = true; o.only = Collections.singleton("70000.wav"); r = Batch.run(nar.zip(), Script.parse(d.toTsv()), sy, o, new File(dir, "made"), null, p); ok(r.made == 1, "한 줄만 다시 만들기");
            ByteArrayOutputStream zo = new ByteArrayOutputStream(); ok(nar.pack(zo, "글") == 4, "모드로 묶기"); byte[] acb = null, awb = null;
            try (ZipInputStream zi = new ZipInputStream(new ByteArrayInputStream(zo.toByteArray()))) { for (ZipEntry e; (e = zi.getNextEntry()) != null; ) { if (e.getName().equals("KR_Narration_Sorceress/DRACRO.CPK/snd/narration_gm70000.acb")) acb = zi.readAllBytes(); if (e.getName().equals("KR_Narration_Sorceress/DRACRO.CPK/snd/narration_gm70000.awb")) awb = zi.readAllBytes(); } }
            Cpk.Utf t = new Cpk.Utf(acb), cue = new Cpk.Utf(t.bytes(0, "CueTable")), wv = new Cpk.Utf(t.bytes(0, "WaveformTable")); int good = 0;
            for (int i = 0; i < 847; i++) { int s = (le(awb, 16 + 2 * 847 + 4 * i, 4) + 31) / 32 * 32, e = le(awb, 16 + 2 * 847 + 4 * i + 4, 4); float[] x = Hca.decode(Arrays.copyOfRange(awb, s, e), 0);
                boolean dub = i < 2 || i == 3 || i == twin; if (x.length == (dub ? 48000 : i < 60 ? (i % 2 == 0 ? 24000 : 15000) : 2400) && wv.number(i, "NumSamples") == x.length && wv.number(i, "SamplingRate") == 24000 && cue.number(i, "Length") == x.length / 24) good++; }
            ok(good == 847, "묶은 해설 다시 읽기 " + good + "개");
            File zf = new File(dir, "m.zip"), af = new File(dir, "narration_gm70000.awb"), cf = new File(dir, "x.acb"), tmp = new File(dir, "tmp.awb"); java.nio.file.Files.write(zf.toPath(), zo.toByteArray()); java.nio.file.Files.write(af.toPath(), awb); java.nio.file.Files.write(cf.toPath(), acb);
            for (File f : new File[]{zf, af}) try (Album al = Album.open(f, f.getName(), tmp, nar, Collections.singletonMap("70001.wav", "고친 대사"))) {
                int dub = 0; for (Album.Track q : al.tracks) if (q.dubbed) dub++; Album.Track q = al.tracks.get(1), e = al.tracks.get(2);
                ok(al.tracks.size() == 60 && dub == 4 && q.name.equals("70001") && q.dubbed && !e.dubbed && q.text.equals("고친 대사") && !e.text.isEmpty() && q.sound().mono.length == 48000 && q.sound().sampleRate == 24000 && q.seconds == 2, "완성된 " + f.getName() + " 듣기: " + al.tracks.size() + "개 중 더빙 " + dub + "개"); }
            try (Album al = Album.open(af, "아무이름", tmp, null, null)) { ok(al.tracks.size() == 60 && al.tracks.get(0).name.equals("1") && al.tracks.get(0).dubbed == null, "모르는 묶음도 듣기"); }
            try (Album al = Album.of("만든 대사", nar.made, new HashMap<>())) { ok(al.tracks.size() == 4 && al.tracks.get(0).seconds == 2, "만든 대사 이어 듣기 " + al.tracks.size() + "개"); }
            try { Album.open(cf, "x.acb", tmp, null, null); ok(false, "이름표"); } catch (IOException e) { ok(e.getMessage().contains(".awb"), "이름표를 고르면 알려 줌"); }
            ok(Arrays.equals(new Cpk.Utf(t.bytes(0, "StreamAwbHash")).bytes(0, "Hash"), java.security.MessageDigest.getInstance("MD5").digest(awb)) && Arrays.equals(new Cpk.Utf(t.bytes(0, "StreamAwbAfs2Header")).bytes(0, "Header"), Arrays.copyOf(awb, 5104)), "확인값과 머리 사본");
        }
    }

    /** 다른 곳에서 만든 소리를 대사와 짝짓기. */
    static void match() throws Exception {
        List<String> n = new ArrayList<>(Arrays.asList("말 10.mp3", "말 2.mp3", "말 1.mp3", "가.mp3")); n.sort(Match.NATURAL);
        ok(n.toString().equals("[가.mp3, 말 1.mp3, 말 2.mp3, 말 10.mp3]"), "파일 차례 " + n);
        List<String> f = Arrays.asList("70000.wav", "70403.wav"); ok("70403.wav".equals(Match.byNumber("tts_2027_70403 (1).mp3", f)) && Match.byNumber("음성 3.mp3", f) == null, "이름 속 대사 번호");
        // 대사 다섯 개. 대사 안에서도 쉬고(0.3~0.5초), 대사 사이는 조금 더 쉰다(0.6~0.9초). 잡음도 조금 섞는다
        List<String> t = Arrays.asList("그대는 낡은 여관의 문을 열고 들어섰다. 난롯가에는 늙은 기사가 졸고 있었다.", "이런! 열쇠를 잃어버렸군.", "그 상자, 내가 열어 줄까?", "어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다. 서둘러라.", "좋다.");
        for (int seed = 0; seed < 20; seed++) {
            Random r = new Random(seed); float[] x = new float[24000 * 60]; int at = 12000; List<int[]> want = new ArrayList<>();
            for (String s : t) { int a = at; String[] p = s.split("(?<=[.!?,]) "); for (int i = 0; i < p.length; i++) { int len = (int) (24000 * (0.25 + Say.letters(p[i]) * (0.13 + r.nextDouble() * 0.04))); for (int k = 0; k < len; k++) x[at + k] = (float) (.3 * Math.sin(k * .05) * (.6 + .4 * Math.sin(k * .0015))); at += len; if (i + 1 < p.length) at += 24000 * (0.3 + r.nextDouble() * 0.2); } want.add(new int[]{a, at}); at += 24000 * (0.6 + r.nextDouble() * 0.3); }
            x = Arrays.copyOf(x, at); for (int i = 0; i < x.length; i++) x[i] += (float) (r.nextGaussian() * .0008);
            List<int[]> g = Match.split(x, 24000, t); boolean good = g.size() == 5; for (int i = 0; good && i < 5; i++) good = Math.abs(g.get(i)[0] - want.get(i)[0]) < 3600 && Math.abs(g.get(i)[1] - want.get(i)[1]) < 3600;
            if (!good) ok(false, "이어 읽은 소리 나누기 " + seed); }
        ok(true, "이어 읽은 소리 나누기 20번");
        try { Match.split(new float[48000], 24000, t); ok(false, "빈 소리"); } catch (IOException e) { ok(true, "빈 소리는 거절"); }
    }

    static Cpk.Source file(RandomAccessFile r) { return new Cpk.Source() { public long size() throws IOException { return r.length(); } public void read(long at, byte[] b) throws IOException { r.seek(at); r.readFully(b); } }; }

    static int le(byte[] b, int at, int n) { int v = 0; for (int i = 0; i < n; i++) v |= (b[at + i] & 255) << 8 * i; return v; }
}
