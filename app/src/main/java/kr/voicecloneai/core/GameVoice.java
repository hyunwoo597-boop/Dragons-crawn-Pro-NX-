package kr.voicecloneai.core;

import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.TreeMap;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/** 게임 묶음 파일(CPK)에서 음성 파일을 찾아 고른 것만 ZIP으로 담는다. */
public final class GameVoice {
    private static final String[] CODEC = {"ADX", "PCM", "HCA", "VAG", "ATRAC3", "BCWAV", "HCA-MX", "ATRAC9", "XMA", "DSP"};

    private GameVoice() {}

    static boolean sound(String path) {
        String p = path.toLowerCase(Locale.ROOT);
        return p.endsWith(".acb") || p.endsWith(".awb") || p.endsWith(".acf") || p.endsWith(".adx") || p.endsWith(".hca") || p.startsWith("snd/");
    }

    /** 사람 목소리로 보이는지. 이 게임은 목소리 묶음 이름이 _v로 끝난다. */
    static boolean voice(String path) {
        String n = path.toLowerCase(Locale.ROOT);
        n = n.substring(n.lastIndexOf('/') + 1);
        return n.matches(".*(_v[._]|_v\\d|voice|vo_|narr|nare).*");
    }

    /** ACB 안의 소리 수와 형식. */
    static String describe(byte[] b) {
        if (b.length < 4 || b[0] != '@') return "";
        try {
            Cpk.Utf t = new Cpk.Utf(b);
            byte[] w = t.bytes(0, "WaveformTable");
            if (w.length == 0) return "소리 없음";
            Cpk.Utf f = new Cpk.Utf(w);
            TreeMap<String, Integer> n = new TreeMap<>();
            double sec = 0;
            for (int i = 0; i < f.rows; i++) {
                Long c = f.number(i, "EncodeType"), r = f.number(i, "SamplingRate"), s = f.number(i, "NumSamples"), st = f.number(i, "Streaming");
                String k = (c == null ? "?" : c < CODEC.length ? CODEC[c.intValue()] : "형식" + c) + (r == null ? "" : " " + r + "Hz") + (st != null && st != 0 ? " 스트림" : "");
                n.merge(k, 1, Integer::sum);
                if (r != null && s != null && r > 0) sec += s / (double) r;
            }
            return n + String.format(Locale.ROOT, " %.1f초, 안의 AWB %d바이트", sec, t.bytes(0, "AwbFile").length);
        } catch (IOException | RuntimeException e) {
            return "읽지 못함: " + e.getMessage();
        }
    }

    /** 소리 파일 하나. */
    public static final class Item {
        public final Cpk.Entry entry;
        public final String what;
        /** 작을수록 먼저 보여 준다. 0 설정, 1 목소리, 2 모르는 것, 3 적 목소리, 4 효과음, 5 배경 음악. */
        public final int rank;
        public boolean chosen;

        Item(Cpk.Entry entry, String what) {
            this.entry = entry;
            this.what = what;
            this.rank = rank(entry.path);
        }

        public String label() {
            return entry.path.substring(entry.path.lastIndexOf('/') + 1)
                    + String.format(Locale.ROOT, "\n%.1fMB", entry.size / 1048576.0) + (what.isEmpty() ? "" : " · " + what);
        }
    }

    static int rank(String path) {
        String n = path.toLowerCase(Locale.ROOT);
        n = n.substring(n.lastIndexOf('/') + 1);
        if (n.endsWith(".acf")) return 0;
        if (n.contains("bgm") || n.startsWith("music")) return 5;
        if (n.startsWith("se_enemy") && voice(path)) return 3;
        if (voice(path)) return 1;
        return n.startsWith("se_") || n.startsWith("se.") ? 4 : 2;
    }

    /** 소리 파일을 모두 찾아 무엇이 들었는지 본다. 목소리로 보이는 것은 limit 바이트까지 미리 골라 둔다. */
    public static List<Item> scan(Cpk cpk, long limit, Batch.Progress p) throws IOException {
        List<Cpk.Entry> l = new ArrayList<>();
        for (Cpk.Entry e : cpk.entries) if (sound(e.path)) l.add(e);
        if (l.isEmpty()) throw new IOException("이 파일에는 소리가 없습니다. 글 파일(DRACRO_CK.CPK 등)이 아니라 DRACRO.CPK를 골라 주세요");
        List<Item> o = new ArrayList<>();
        for (int i = 0; i < l.size(); i++) {
            if (p.cancelled()) return o;
            Cpk.Entry e = l.get(i);
            p.at(i, l.size(), e.path);
            String what = "";
            if (e.path.toLowerCase(Locale.ROOT).endsWith(".acb") && e.size <= 64L << 20) {
                try {
                    what = describe(cpk.read(e));
                } catch (IOException x) {
                    what = "읽지 못함: " + x.getMessage();
                }
            }
            o.add(new Item(e, what));
        }
        o.sort((a, b) -> a.rank != b.rank ? a.rank - b.rank : a.entry.path.compareToIgnoreCase(b.entry.path));
        long n = 0;
        for (Item t : o) if (t.rank <= 2 && n + t.entry.size <= limit) {
            t.chosen = true;
            n += t.entry.size;
        }
        return o;
    }

    /** 고른 소리 파일과 대사 글 파일, 소리 파일 전체의 목록을 담는다. 담은 소리 파일 수를 돌려준다. */
    public static int export(Cpk cpk, List<Item> items, OutputStream to, Batch.Progress p) throws IOException {
        List<Item> l = new ArrayList<>();
        for (Item t : items) if (t.chosen) l.add(t);
        StringBuilder list = new StringBuilder("\uFEFF파일\t크기\t담음\t내용\r\n");
        for (Item t : items)
            list.append(t.entry.path).append('\t').append(t.entry.size).append('\t').append(t.chosen ? "예" : "").append('\t').append(t.what).append("\r\n");
        int n = 0;
        try (ZipOutputStream z = new ZipOutputStream(to)) {
            z.setLevel(1);
            z.putNextEntry(new ZipEntry("목록.tsv"));
            z.write(list.toString().getBytes(StandardCharsets.UTF_8));
            z.closeEntry();
            for (Cpk.Entry e : cpk.entries) if (e.path.toLowerCase(Locale.ROOT).matches(".*eventmsg[^/]*\\.fms")) {   // 대사와 음성을 짝짓는 데 쓴다
                z.putNextEntry(new ZipEntry(e.path));
                cpk.copy(e, z);
                z.closeEntry();
            }
            for (Item t : l) {
                if (p.cancelled()) break;
                p.at(n, l.size(), t.entry.path);
                z.putNextEntry(new ZipEntry(t.entry.path));
                cpk.copy(t.entry, z);
                z.closeEntry();
                n++;
            }
        }
        return n;
    }
}
