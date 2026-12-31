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

/** 게임 묶음 파일(CPK)에서 음성 파일만 골라 ZIP으로 담는다. */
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

    public static final class Result {
        public int voices, saved;
        public long bytes;
    }

    /** 목소리 묶음을 limit 바이트까지 담고, 소리 파일 전체의 목록도 넣는다. */
    public static Result export(Cpk cpk, OutputStream to, long limit, Batch.Progress p) throws IOException {
        List<Cpk.Entry> l = new ArrayList<>();
        for (Cpk.Entry e : cpk.entries) if (sound(e.path)) l.add(e);
        if (l.isEmpty()) throw new IOException("이 파일에는 소리가 없습니다. DRACRO.CPK를 골라 주세요");
        // 적 목소리보다 주인공, 해설, 마을 사람을 먼저 담는다
        l.sort((a, b) -> rank(a) != rank(b) ? rank(a) - rank(b) : a.path.compareToIgnoreCase(b.path));
        Result r = new Result();
        StringBuilder list = new StringBuilder("\uFEFF파일\t크기\t목소리\t담음\t내용\r\n");
        try (ZipOutputStream z = new ZipOutputStream(to)) {
            z.setLevel(1);
            for (int i = 0; i < l.size(); i++) {
                if (p.cancelled()) break;
                Cpk.Entry e = l.get(i);
                p.at(i, l.size(), e.path);
                boolean v = voice(e.path), acf = e.path.toLowerCase(Locale.ROOT).endsWith(".acf"), acb = e.path.toLowerCase(Locale.ROOT).endsWith(".acb");
                String what = "";
                boolean put = false;
                if (v) r.voices++;
                if (e.size <= 64L << 20 && (v || acf || acb)) {
                    try {
                        byte[] b = cpk.read(e);
                        what = acb ? describe(b.clone()) : "";
                        if ((v || acf) && r.bytes + b.length <= limit) {
                            z.putNextEntry(new ZipEntry(e.path));
                            z.write(b);
                            z.closeEntry();
                            put = true;
                            r.bytes += b.length;
                            if (v) r.saved++;
                        }
                    } catch (IOException x) {
                        what = "읽지 못함: " + x.getMessage();
                    }
                }
                list.append(e.path).append('\t').append(e.size).append('\t').append(v ? "예" : "").append('\t').append(put ? "예" : "").append('\t').append(what).append("\r\n");
            }
            z.putNextEntry(new ZipEntry("목록.tsv"));
            z.write(list.toString().getBytes(StandardCharsets.UTF_8));
            z.closeEntry();
        }
        return r;
    }

    private static int rank(Cpk.Entry e) {
        String p = e.path.toLowerCase(Locale.ROOT);
        return p.endsWith(".acf") ? 0 : !voice(e.path) ? 3 : p.contains("se_enemy") ? 2 : 1;
    }
}
