package kr.voicecloneai.core;

import java.io.Closeable;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** 차례로 들을 수 있는 소리 모음. 만든 대사들, 음성 묶음(.awb), 그것이 든 ZIP, WAV가 든 ZIP, WAV 하나를 연다. */
public final class Album implements Closeable {
    public static final class Track {
        public final String name;
        public String text = "";
        public double seconds;
        /** 더빙한 소리인지. 알 수 없으면 null. */
        public Boolean dubbed;
        private final Load load;

        Track(String name, Load load) {
            this.name = name;
            this.load = load;
        }

        public Wav sound() throws IOException {
            return load.get();
        }
    }

    private interface Load {
        Wav get() throws IOException;
    }

    private static final Pattern GM = Pattern.compile("(?i)narration_gm(\\d+)");
    public final List<Track> tracks = new ArrayList<>();
    public final String title;
    private Closeable open;

    private Album(String title) {
        this.title = title;
    }

    /** 만든 대사들. */
    public static Album of(String title, Map<String, File> made, Map<String, String> texts) throws IOException {
        Album a = new Album(title);
        for (Map.Entry<String, File> e : new java.util.TreeMap<>(made).entrySet()) {
            final File f = e.getValue();
            if (!f.isFile()) continue;
            Track t = new Track(e.getKey().replaceAll("(?i)\\.wav$", ""), () -> Wav.parse(Batch.load(f)));
            t.text = String.valueOf(texts.getOrDefault(e.getKey(), ""));
            t.seconds = Math.max(0, f.length() - 44) / 2.0 / Narration.RATE;
            t.dubbed = true;
            a.tracks.add(t);
        }
        if (a.tracks.isEmpty()) throw new IOException("만든 대사가 없습니다");
        return a;
    }

    /**
     * 파일을 연다. tmp는 ZIP 안의 묶음을 잠깐 풀어 둘 자리.
     * work는 같은 해설을 풀어 둔 것이 있으면 그것(대사 글과 더빙한 줄을 알 수 있다), texts는 파일 이름별 대사. 둘 다 null일 수 있다.
     */
    public static Album open(File f, String name, File tmp, Narration work, Map<String, String> texts) throws IOException {
        byte[] m = new byte[4];
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            if (r.length() < 16) throw new IOException("빈 파일입니다");
            r.readFully(m);
        }
        String k = new String(m, java.nio.charset.StandardCharsets.ISO_8859_1);
        Album a = new Album(name);
        try {
            if (k.equals("AFS2")) a.bundle(f, name, work, texts);
            else if (k.startsWith("PK")) a.zip(f, tmp, work, texts);
            else if (k.equals("RIFF")) {
                Track t = new Track(name, () -> Wav.parse(Batch.load(f)));
                t.seconds = t.sound().seconds();
                a.tracks.add(t);
            } else if (k.equals("@UTF")) throw new IOException("이 파일(.acb)은 이름표라 소리가 없습니다. 이름이 같은 .awb 파일을 골라 주세요");
            else throw new IOException("들을 수 있는 파일이 아닙니다. .awb, ZIP, WAV 파일을 골라 주세요");
            if (a.tracks.isEmpty()) throw new IOException("이 파일에는 들을 수 있는 소리가 없습니다");
            return a;
        } catch (IOException | RuntimeException e) {
            a.close();
            throw e;
        }
    }

    private void bundle(File f, String name, Narration work, Map<String, String> texts) throws IOException {
        RandomAccessFile r = new RandomAccessFile(f, "r");
        open = r;
        Awb b = new Awb((at, n) -> {
            if (at < 0 || n < 0 || at + n > r.length()) throw new IOException("파일이 중간에 끊겼습니다");
            byte[] o = new byte[n];
            synchronized (r) {
                r.seek(at);
                r.readFully(o);
            }
            return o;
        });
        Matcher g = GM.matcher(name);
        int[] cues = Narration.cues();
        int id = g.find() && b.n == cues.length ? Integer.parseInt(g.group(1)) : -1;
        boolean known = work != null && work.id == id;
        boolean[] dub = known ? work.dubbed(b) : null;
        Map<String, String> say = known ? work.texts() : new java.util.HashMap<>();
        if (known && texts != null) say.putAll(texts);
        for (int i = 0; i < b.n; i++) {
            final int k = i;
            byte[] head = b.part(i, 256);
            Hca.Info h;
            try {
                h = Hca.info(head, 0);
            } catch (IOException e) {
                continue;   // 다른 형식의 소리는 건너뛴다
            }
            if (h.seconds() < 0.3) continue;
            String n = id > 0 ? String.valueOf(id + cues[i]) : String.valueOf(i + 1);
            Track t = new Track(n, () -> {
                byte[] raw = b.get(k);
                return new Wav(h.rate, 16, 1, false, Hca.decode(raw, 0));
            });
            t.seconds = h.seconds();
            t.text = say.getOrDefault(n + ".wav", "");
            if (dub != null) t.dubbed = dub[i];
            tracks.add(t);
        }
    }

    private void zip(File f, File tmp, Narration work, Map<String, String> texts) throws IOException {
        ZipFile z = Batch.open(f);
        ZipEntry big = null;
        List<ZipEntry> wavs = new ArrayList<>();
        try {
            for (ZipEntry e : Batch.entries(z)) {
                if (Batch.isWav(e.getName())) wavs.add(e);
                if (e.getName().toLowerCase(Locale.ROOT).endsWith(".awb") && (big == null || e.getSize() > big.getSize())) big = e;
            }
            if (big != null) {
                try (InputStream in = z.getInputStream(big); OutputStream o = new FileOutputStream(tmp)) {
                    byte[] b = new byte[1 << 16];
                    long all = 0;
                    for (int n; (n = in.read(b)) > 0; ) {
                        if ((all += n) > 1L << 30) throw new IOException("음성 묶음이 너무 큽니다");
                        o.write(b, 0, n);
                    }
                }
            }
        } catch (IOException | RuntimeException e) {
            z.close();
            throw e;
        }
        if (big != null) {
            z.close();
            bundle(tmp, big.getName(), work, texts);
            return;
        }
        open = z;
        for (ZipEntry e : wavs) {
            Track t = new Track(e.getName().substring(e.getName().lastIndexOf('/') + 1), () -> Batch.wav(z, e));
            if (texts != null) t.text = texts.getOrDefault(e.getName(), "");
            tracks.add(t);
        }
    }

    @Override
    public void close() throws IOException {
        if (open != null) open.close();
        open = null;
    }
}
