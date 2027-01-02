package kr.voicecloneai.core;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipOutputStream;

/** ZIP 일괄 더빙. 폴더 구조와 파일명, 원본 규격을 지키고, 끝낸 파일은 저장해 두어 중단 뒤 이어서 한다. */
public final class Batch {
    public static final int RATE = 24000;
    static final long MAX_ENTRY = 64L << 20, MAX_TOTAL = 2L << 30;
    static final int MAX_FILES = 20000;

    /** 대사를 24kHz mono로 만든다. original은 바꿔 넣을 원본 대사. voice가 비어 있으면 화면에서 고른 목소리. */
    public interface Synth {
        float[] speak(String text, String voice, Wav original) throws Exception;

        /** 지금부터 만들 줄을 알려 준다. 아래 함수들보다 먼저 부른다. */
        default void line(Script.Line l) { }

        /** 같은 목소리인지 구별하는 값. 없는 목소리면 null. */
        String voiceId(String voice);

        /** 원본 목소리와 닮은 정도(-1~1). 잴 수 없으면 NaN. */
        double similarity(float[] speech, String voice) throws Exception;
    }

    public interface Progress {
        void at(int done, int total, String file);

        boolean cancelled();
    }

    public static final class Options {
        public boolean exactLength = true;
        public double maxSpeed = 1.6;
        /** 한 대사를 몇 번까지 만들어 보고 고를지. */
        public int tries = 1;
        public boolean keepOthers = true;
        /** 이 파일들만 만든다. null이면 모두. */
        public Set<String> only;
        /** 전에 만든 것이 있어도 다시 만든다. */
        public boolean again;
        /** 하나 만들 때마다 부른다. */
        public Made made;
    }

    public interface Made {
        void at(String file, File wav) throws IOException;
    }

    public static final class Report {
        public int made, reused, copied, cut, failed;
        /** 게임 파일(NISDIGI.DAT)에 넣은 음성 수. -1이면 넣지 못함. */
        public int inGame;
        public String gameNote = "";
        public boolean cancelled;
        /** 닮은 정도를 잰 파일 수와 합계, 그리고 0.40보다 낮은 파일 수. */
        public int scored, low;
        public double sum;
        public final List<String> rows = new ArrayList<>();
        public final List<String> unused = new ArrayList<>();
    }

    private Batch() {}

    static boolean isWav(String n) {
        return n.toLowerCase(Locale.ROOT).endsWith(".wav");
    }

    /** ZIP 밖으로 나가는 경로를 막는다. */
    public static boolean safeName(String n) {
        String s = n.replace('\\', '/');
        if (s.isEmpty() || s.startsWith("/") || s.indexOf('\0') >= 0 || s.matches("^[A-Za-z]:.*")) return false;
        for (String p : s.split("/")) if (p.equals("..")) return false;
        return true;
    }

    static ZipFile open(File f) throws IOException {
        try {
            return new ZipFile(f, StandardCharsets.UTF_8);
        } catch (IllegalArgumentException | java.util.zip.ZipException e) {
            try {
                return new ZipFile(f, Charset.forName("EUC-KR"));
            } catch (IllegalArgumentException x) {
                throw new IOException("ZIP 안의 파일 이름을 읽을 수 없습니다");
            }
        }
    }

    static List<ZipEntry> entries(ZipFile z) throws IOException {
        List<ZipEntry> l = new ArrayList<>();
        Set<String> seen = new HashSet<>();
        for (ZipEntry e : Collections.list(z.entries())) {
            if (e.isDirectory()) continue;
            if (!safeName(e.getName())) throw new IOException("안전하지 않은 경로가 들어 있는 ZIP입니다: " + e.getName());
            if (seen.add(e.getName())) l.add(e);
            if (l.size() > MAX_FILES) throw new IOException("ZIP 안에 파일이 너무 많습니다");
        }
        return l;
    }

    /** 게임 압축 음성이면 풀어서 읽는다. */
    static Wav wav(ZipFile z, ZipEntry e) throws IOException {
        return Wav.parse(Nis.restore(e.getName(), read(z, e)));
    }

    static byte[] read(ZipFile z, ZipEntry e) throws IOException {
        try (InputStream in = z.getInputStream(e)) {
            return Wav.readAll(in, MAX_ENTRY);
        }
    }

    /** 이름이 맞는 파일을 dir에 꺼낸다. 이름 앞에 차례를 나타내는 다섯 글자를 붙인다. */
    public static List<File> extract(File zip, File dir, String pattern, int most) throws IOException {
        List<File> l = new ArrayList<>();
        try (ZipFile z = open(zip)) {
            for (ZipEntry e : entries(z)) {
                String n = e.getName().substring(e.getName().lastIndexOf('/') + 1);
                if (n.startsWith(".") || !n.toLowerCase(Locale.ROOT).matches(pattern)) continue;
                if (l.size() == most) throw new IOException("소리 파일이 너무 많습니다");
                File f = new File(dir, String.format(Locale.ROOT, "%04d_", l.size()) + n);
                save(f, read(z, e));
                l.add(f);
            }
        }
        return l;
    }

    /** ZIP을 한 번 열어 두고 음성을 하나씩 꺼낸다. */
    public static final class Source implements java.io.Closeable {
        private final ZipFile z;

        public Source(File zip) throws IOException {
            z = open(zip);
        }

        public Wav wav(String name) throws IOException {
            ZipEntry e = z.getEntry(name);
            if (e == null) throw new IOException("ZIP에서 찾을 수 없습니다");
            return Batch.wav(z, e);
        }

        @Override
        public void close() throws IOException {
            z.close();
        }
    }

    /** 한 대사를 원본 WAV의 규격, 음량, 길이에 맞춘다. */
    public static byte[] conform(float[] speech, Wav orig, Options o, boolean[] cut) {
        float[] y = Dsp.trimSilence(speech, RATE, 0.03);
        y = Dsp.resample(y, RATE, orig.sampleRate);
        if (o.exactLength) {
            Dsp.Fit f = Dsp.fitLength(y, orig.sampleRate, orig.mono.length, o.maxSpeed);
            y = f.samples;
            cut[0] = f.cut;
        }
        double r = Dsp.activeRms(orig.mono, orig.sampleRate);
        if (r > 0.01 && !Dsp.looksLikeNoise(orig.mono)) Dsp.matchLoudness(y, orig.sampleRate, r);
        return orig.writeSameFormat(y);
    }

    static String hash(Object... parts) throws IOException {
        try {
            MessageDigest d = MessageDigest.getInstance("SHA-1");
            for (Object p : parts) {
                d.update(String.valueOf(p).getBytes(StandardCharsets.UTF_8));
                d.update((byte) 0);
            }
            StringBuilder sb = new StringBuilder();
            for (byte b : d.digest()) sb.append(String.format("%02x", b));
            return sb.toString();
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IOException(e);
        }
    }

    static void save(File f, byte[] b) throws IOException {
        File t = new File(f.getPath() + ".part");
        try (FileOutputStream o = new FileOutputStream(t)) {
            o.write(b);
        }
        if (!t.renameTo(f)) throw new IOException("임시 파일을 저장하지 못했습니다");
    }

    static byte[] load(File f) throws IOException {
        try (InputStream in = new FileInputStream(f)) {
            return Wav.readAll(in, MAX_ENTRY * 4);
        }
    }

    public static Report run(File zip, Script script, Synth synth, Options o, File cache, OutputStream out, Progress p)
            throws IOException {
        Report rep = new Report();
        if (!cache.isDirectory() && !cache.mkdirs()) throw new IOException("작업 폴더를 만들지 못했습니다");
        try (ZipFile z = open(zip)) {
            List<ZipEntry> all = entries(z);
            List<ZipEntry> todo = new ArrayList<>();
            Set<Script.Line> used = new HashSet<>();
            for (ZipEntry e : all) {
                if (o.only != null && !o.only.contains(e.getName())) continue;
                Script.Line l = isWav(e.getName()) ? script.find(e.getName()) : null;
                if (l != null) {
                    todo.add(e);
                    used.add(l);
                }
            }
            if (o.only == null) for (Script.Line l : script.lines.values()) if (!used.contains(l)) rep.unused.add(l.file);

            // 1단계: 한 파일씩 만들어 저장한다. 중단돼도 여기까지는 남는다.
            java.util.Map<String, File> ready = new java.util.HashMap<>(), same = new java.util.HashMap<>();
            for (int i = 0; i < todo.size(); i++) {
                if (p.cancelled()) {
                    rep.cancelled = true;
                    return rep;
                }
                ZipEntry e = todo.get(i);
                Script.Line l = script.find(e.getName());
                p.at(i, todo.size(), e.getName());
                String state, note = "", like = "";
                try {
                    synth.line(l);
                    String id = synth.voiceId(l.voice);
                    if (id == null) throw new IOException("목소리를 찾을 수 없음: " + l.voice);
                    String h = hash(e.getName(), e.getCrc(), e.getSize(), l.text, id, o.exactLength, o.maxSpeed, o.tries);
                    File ok = new File(cache, h + ".wav"), cutMark = new File(cache, h + ".cut"), sim = new File(cache, h + ".sim");
                    if (ok.isFile() && !o.again) rep.reused++;
                    else {
                        Wav orig = wav(z, e);
                        // 같은 대사를 여러 번 읽는 해설은 한 번만 만든다
                        File twin = o.exactLength ? null : same.get(id + "\0" + l.text);
                        if (twin != null) {
                            save(ok, load(twin));
                            File s = new File(twin.getPath().replaceAll("wav$", "sim"));
                            if (s.isFile()) save(sim, load(s));
                            rep.reused++;
                        } else {
                            boolean[] cut = new boolean[1];
                            float[] speech = synth.speak(l.text, l.voice, orig);
                            double q = synth.similarity(speech, l.voice);
                            byte[] made = conform(speech, orig, o, cut);
                            if (!Double.isNaN(q)) save(sim, String.format(Locale.ROOT, "%.3f", q).getBytes(StandardCharsets.UTF_8));
                            if (cut[0]) save(cutMark, new byte[0]);
                            save(ok, made);
                            rep.made++;
                        }
                    }
                    same.put(id + "\0" + l.text, ok);
                    ready.put(e.getName(), ok);
                    if (o.made != null) o.made.at(e.getName(), ok);
                    state = "완료";
                    if (sim.isFile()) {
                        like = new String(load(sim), StandardCharsets.UTF_8);
                        double q = Double.parseDouble(like);
                        rep.scored++;
                        rep.sum += q;
                        if (q < 0.40) rep.low++;
                    }
                    if (cutMark.isFile()) {
                        rep.cut++;
                        state = "끝이 잘림";
                        note = "대사를 줄이세요";
                    }
                } catch (Exception x) {
                    if (p.cancelled()) {
                        rep.cancelled = true;
                        return rep;
                    }
                    rep.failed++;
                    state = "실패";
                    note = String.valueOf(x.getMessage());
                }
                rep.rows.add(e.getName() + "\t" + state + "\t" + like + "\t" + note.replaceAll("[\\t\\r\\n]+", " "));
            }
            if (out == null) return rep;
            p.at(todo.size(), todo.size(), "ZIP 만드는 중");

            // 2단계: 원본과 같은 구조로 묶는다. 실패한 파일은 원본을 넣는다.
            long total = 0;
            try (ZipOutputStream zo = new ZipOutputStream(out, StandardCharsets.UTF_8)) {
                for (ZipEntry e : all) {
                    File f = ready.get(e.getName());
                    byte[] game = f == null && !ready.isEmpty() && NisDat.matches(e.getName()) ? intoGame(read(z, e), ready, rep) : null;
                    if (f == null && game == null && !o.keepOthers) continue;
                    byte[] b = f != null ? load(f) : game != null ? game : read(z, e);
                    total += b.length;
                    if (total > MAX_TOTAL) throw new IOException("결과가 너무 큽니다");
                    zo.putNextEntry(new ZipEntry(e.getName()));
                    zo.write(b);
                    zo.closeEntry();
                    if (f == null && game == null) rep.copied++;
                }
                String name = "더빙_결과.txt";
                boolean clash = false;
                for (ZipEntry e : all) clash |= e.getName().equals(name);
                if (!clash) {
                    zo.putNextEntry(new ZipEntry(name));
                    zo.write(reportText(rep).getBytes(StandardCharsets.UTF_8));
                    zo.closeEntry();
                }
            }
        }
        return rep;
    }

    private static final java.util.regex.Pattern NIS = java.util.regex.Pattern.compile("(?i)(?:.*/)?NIS_(\\d{1,5})\\.wav");

    /** 더빙한 NIS_번호.wav를 게임 파일에 넣는다. 못 넣으면 이유를 적고 null. */
    private static byte[] intoGame(byte[] dat, java.util.Map<String, File> ready, Report rep) throws IOException {
        java.util.Map<Integer, byte[]> m = new java.util.HashMap<>();
        for (java.util.Map.Entry<String, File> e : ready.entrySet()) {
            java.util.regex.Matcher k = NIS.matcher(e.getKey().replace('\\', '/'));
            if (!k.matches()) continue;
            float[] x = Wav.parse(load(e.getValue())).mono;
            byte[] b = new byte[x.length];
            for (int i = 0; i < b.length; i++) b[i] = (byte) Math.max(0, Math.min(255, Math.round(x[i] * 128 + 128)));
            m.put(Integer.parseInt(k.group(1)), b);
        }
        if (m.isEmpty()) return null;
        try {
            byte[] r = NisDat.rebuild(dat, m);
            rep.inGame = m.size();
            return r;
        } catch (IOException x) {
            rep.inGame = -1;
            rep.gameNote = String.valueOf(x.getMessage());
            return null;
        }
    }

    static String reportText(Report r) {
        StringBuilder sb = new StringBuilder("\uFEFF새로 만듦 " + r.made + ", 이어서 사용 " + r.reused + ", 끝이 잘림 " + r.cut
                + ", 실패 " + r.failed + ", 원본 그대로 " + r.copied
                + (r.inGame > 0 ? ", NISDIGI.DAT에 넣음 " + r.inGame : r.inGame < 0 ? ", NISDIGI.DAT에 넣지 못함: " + r.gameNote : "")
                + "\r\n\r\n파일명\t상태\t닮은 정도(1에 가까울수록 닮음)\t참고\r\n");
        for (String s : r.rows) sb.append(s).append("\r\n");
        for (String s : r.unused) sb.append(s).append("\tZIP에 없음\t\t\r\n");
        return sb.toString();
    }
}
