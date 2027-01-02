package kr.voicecloneai.core;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * 드래곤즈 크라운의 해설 음성. 해설자마다 snd/narration_gmN.awb(HCA 847개)와 .acb(이름표)로 들어 있다.
 * 24kHz로 풀어 더빙하고, 스위치판 모드의 한 파일 64MB 제한에 맞게 24kHz HCA로 다시 묶는다.
 */
public final class Narration {
    /** 해설자. 여자 해설을 앞에 둔다. */
    public static final int[] IDS = {70000, 50000, 40000, 20000, 30000, 60000, 80000};
    public static final String[] NAMES = {"소서리스", "엘프", "아마존", "게임 마스터", "파이터", "드워프", "위저드"};
    private static final String[] ENGLISH = {"Sorceress", "Elf", "Amazon", "GameMaster", "Fighter", "Dwarf", "Wizard"};
    public static final int RATE = 24000;
    private static final int FRAME = 341;               // 64kbps
    private static final long LIMIT = 63L << 20;        // 스위치판이 읽는 모드 파일은 64MB까지
    /** 음성 번호:대사 글(EventMsg) 줄 번호:이어지는 개수. 음성 번호는 해설자 번호를 뺀 값. */
    private static final String MAP = "0:0:6 50:7:3 100:11:1 200:15:4 250:20:1 300:22:3 350:26:1 400:28:8 450:38:1 500:40:1 550:42:11 600:54:4 650:59"
            + ":25 700:85:1 750:87:3 800:91:1 850:93:17 900:111:8 950:120:2 1000:123:7 1050:131:1 1100:133:13 1150:147:5 1200"
            + ":153:28 1250:182:1 1300:184:16 1350:201:1 1400:203:6 1450:210:1 1500:212:18 1550:231:7 1600:239:30 1650:270:1 "
            + "1700:272:2 1750:275:1 1800:277:4 1850:282:1 1900:284:18 1950:303:1 2000:305:1 2050:307:8 2100:316:1 2150:318:1"
            + "0 2200:329:5 2250:335:27 2300:363:1 2350:365:5 2400:371:10 2450:382:1 2500:384:3 2550:388:1 2600:390:4 2650:39"
            + "5:1 2700:397:15 2750:413:8 2800:422:27 2850:450:1 2900:452:5 2950:458:13 3000:472:1 3050:474:13 3100:488:7 315"
            + "0:496:33 3200:530:1 3250:532:10 3300:543:1 3350:545:3 3400:549:1 3450:551:15 3500:567:1 3550:569:12 3600:582:8"
            + " 3650:591:35 3700:627:1 3750:629:4 3800:634:6 3850:641:1 3900:643:9 3950:653:1 4000:655:9 4050:665:1 4100:667:"
            + "14 4150:682:7 4200:690:32 4250:723:1 4300:725:8 4350:734:1 4400:736:5 4450:742:1 4500:744:1 4550:746:6 4600:75"
            + "3:1 4650:755:15 4700:771:6 4750:778:23 4800:802:1 4850:804:7 4900:812:1 4950:814:15 5000:830:10 5050:841:4 510"
            + "0:846:6 5150:853:6 5200:860:1 5300:862:1 5350:864:1 5400:866:1 5500:868:2 5550:871:13 5563:886:9 5600:896:4 56"
            + "50:901:3 5700:906:3 5750:910:5 5800:917:6 5850:924:9 5900:934:1 5950:936:5 6000:942:5 6050:948:5 6100:954:5 61"
            + "50:960:5 6200:966:5 6250:972:4";

    public final int id;
    private final File dir;
    /** 만든 대사: 파일 이름 → 만든 WAV. */
    public final Map<String, File> made = new java.util.concurrent.ConcurrentHashMap<>();

    /** dir에 풀어 둔 해설을 연다. */
    public Narration(File dir) throws IOException {
        this.dir = dir;
        id = Integer.parseInt(new String(Batch.load(new File(dir, "id")), StandardCharsets.UTF_8).trim());
        File m = new File(dir, "made.tsv");
        if (m.isFile()) for (String s : new String(Batch.load(m), StandardCharsets.UTF_8).split("\n")) {
            String[] p = s.split("\t");
            if (p.length == 2 && new File(p[1]).isFile()) made.put(p[0], new File(p[1]));
        }
    }

    /** 만든 대사를 적어 둔다. 앱이 꺼져도 남는다. */
    public void keep(String file, File wav) throws IOException {
        if (wav.equals(made.put(file, wav))) return;
        try (OutputStream o = new FileOutputStream(new File(dir, "made.tsv"), true)) {
            o.write((file + "\t" + wav.getPath() + "\n").getBytes(StandardCharsets.UTF_8));
        }
    }

    /** 직접 말해서 만든 대사인지. */
    public boolean own(String file) {
        File f = made.get(file);
        return f != null && f.getName().startsWith("own_");
    }

    /** 다른 곳에서 만들어 넣은 대사인지. */
    public boolean brought(String file) {
        File f = made.get(file);
        return f != null && f.getName().startsWith("ext_");
    }

    /** 타입캐스트로 만든 대사인지. */
    public boolean cloud(String file) {
        File f = made.get(file);
        return f != null && f.getParentFile() != null && f.getParentFile().getName().startsWith("narration-cloud");
    }

    /** 사람이 따로 손본 대사. 한꺼번에 만들 때 덮어쓰지 않는다. */
    public boolean kept(String file) {
        File f = made.get(file);
        return own(file) || brought(file) || f != null && f.getParentFile() != null && f.getParentFile().getName().equals("narration-cloud-mood");
    }

    /** 폰의 목소리로 만든 대사인지. */
    public boolean phone(String file) {
        File f = made.get(file);
        return f != null && f.getParentFile() != null && f.getParentFile().getName().endsWith("-phone");
    }

    public static boolean exists(File dir) {
        return new File(dir, "id").isFile();
    }

    private static int index(int id) {
        for (int i = 0; i < IDS.length; i++) if (IDS[i] == id) return i;
        return 3;
    }

    public String name() {
        return NAMES[index(id)];
    }

    /** 스위치의 mods 폴더에 들어갈 폴더 이름. */
    public String folder() {
        return "KR_Narration_" + ENGLISH[index(id)];
    }

    /** 풀어 둔 WAV들. */
    public File zip() {
        return new File(dir, "work.zip");
    }

    public static int[] cues() {
        List<Integer> l = new ArrayList<>();
        for (String s : MAP.split(" ")) {
            String[] p = s.split(":");
            for (int i = 0; i < Integer.parseInt(p[2]); i++) l.add(Integer.parseInt(p[0]) + i);
        }
        int[] o = new int[l.size()];
        for (int i = 0; i < o.length; i++) o[i] = l.get(i);
        return o;
    }

    public static int[] lines() {
        List<Integer> l = new ArrayList<>();
        for (String s : MAP.split(" ")) {
            String[] p = s.split(":");
            for (int i = 0; i < Integer.parseInt(p[2]); i++) l.add(Integer.parseInt(p[1]) + i);
        }
        int[] o = new int[l.size()];
        for (int i = 0; i < o.length; i++) o[i] = l.get(i);
        return o;
    }

    /** 게임의 글 파일(FMSB). 줄 순서가 언어마다 같다. */
    static String[] text(byte[] b) throws IOException {
        ByteBuffer p = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
        if (b.length < 32 || b[0] != 'F' || b[1] != 'M' || b[2] != 'S' || b[3] != 'B') throw new IOException("대사 글 파일이 아닙니다");
        int n = p.getInt(0x14), at = p.getInt(8) + n * 8;
        if (n < 0 || n > 100000 || at < 32 || at > b.length) throw new IOException("대사 글 파일이 깨졌습니다");
        String[] o = new String[n];
        for (int i = 0; i < n; i++) {
            int e = at;
            while (e < b.length && b[e] != 0) e++;
            if (e >= b.length) throw new IOException("대사 글 파일이 깨졌습니다");
            o[i] = new String(b, at, e - at, StandardCharsets.UTF_8);
            at = e + 1;
        }
        return o;
    }

    /** 자막을 소리 내어 읽을 글로 다듬는다. */
    static String spoken(String s) {
        return Say.numbers(s.replaceAll("@/?c(\\(\\d+\\))?", "").replaceAll("[「」『』\"“”'‘’]", " ").replaceAll("\\s+", " ").trim());
    }

    /**
     * 해설 하나를 dir에 푼다. sound는 DRACRO.CPK, korean은 DRACRO_CK.CPK.
     * 모두 24kHz HCA로 바꿔 두고, 말이 든 소리는 24kHz WAV로도 둔다. 취소하면 false.
     */
    public static boolean prepare(Cpk sound, Cpk korean, int id, File dir, Batch.Progress p) throws IOException {
        String base = "snd/narration_gm" + id;
        int[] cues = cues(), lines = lines();
        String[] ko = text(korean.read(korean.find("msgsheet/EventMsg_KR.fms"))), ja = text(sound.read(sound.find("msgsheet/EventMsg.fms")));
        if (ko.length != ja.length || ja.length <= lines[lines.length - 1]) throw new IOException("일본어와 한국어 대사 글의 줄 수가 다릅니다. 같은 게임의 파일인지 확인하세요");
        byte[] acb = sound.read(sound.find(base + ".acb"));
        Cpk.Entry sounds = sound.find(base + ".awb");
        Awb awb = new Awb((at, n) -> sound.part(sounds, at, n));
        Cpk.Utf cue = new Cpk.Utf(new Cpk.Utf(acb.clone()).bytes(0, "CueTable"));
        if (awb.n != cues.length || cue.rows != cues.length) throw new IOException("음성 수가 달라 대사와 짝지을 수 없습니다(" + awb.n + "개)");
        for (int i = 0; i < cues.length; i++)
            if (cue.number(i, "CueId") != id + cues[i] || cue.number(i, "ReferenceIndex") != i) throw new IOException("음성 번호가 달라 대사와 짝지을 수 없습니다");
        File[] old = dir.listFiles();
        if (old != null) for (File f : old) f.delete();
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("작업 폴더를 만들지 못했습니다");
        StringBuilder script = new StringBuilder("파일명\t한국어 대사\t목소리\t길이(초)\t원문\t참고\n");
        try (ZipOutputStream z = new ZipOutputStream(new BufferedOutputStream(new FileOutputStream(new File(dir, "work.zip")), 1 << 16));
             OutputStream small = new BufferedOutputStream(new FileOutputStream(new File(dir, "small.bin")), 1 << 16);
             OutputStream table = new BufferedOutputStream(new FileOutputStream(new File(dir, "small.tab")))) {
            z.setMethod(ZipOutputStream.STORED);
            for (int i = 0; i < cues.length; i++) {
                if (p.cancelled()) return false;
                p.at(i, cues.length, "해설을 푸는 중");
                byte[] raw = awb.get(i);
                Hca.Info in = Hca.info(raw, 0);
                float[] x = Dsp.resample(Hca.decode(raw, 0), in.rate, RATE);
                byte[] keep = Hca.encode(x, RATE, FRAME);   // 이름표에 음질을 한 번만 적으므로 빈 소리도 맞춘다
                small.write(keep);
                table.write((keep.length + "\n").getBytes(StandardCharsets.UTF_8));
                if (in.seconds() <= 0.3) continue;
                String file = (id + cues[i]) + ".wav";
                byte[] w = Wav.write(x, RATE, 16, 1, false);
                CRC32 c = new CRC32();
                c.update(w);
                ZipEntry e = new ZipEntry(file);
                e.setSize(w.length);
                e.setCompressedSize(w.length);
                e.setCrc(c.getValue());
                e.setTime(0);
                z.putNextEntry(e);
                z.write(w);
                z.closeEntry();
                script.append(file).append('\t').append(spoken(ko[lines[i]])).append("\t\t").append(String.format(java.util.Locale.ROOT, "%.2f", x.length / (double) RATE))
                        .append('\t').append(ja[lines[i]].replaceAll("\\s+", "")).append("\t\n");
            }
        }
        Batch.save(new File(dir, "script.tsv"), script.toString().getBytes(StandardCharsets.UTF_8));
        Batch.save(new File(dir, "cue.acb"), acb);
        Batch.save(new File(dir, "id"), String.valueOf(id).getBytes(StandardCharsets.UTF_8));   // 다 끝난 뒤에 적는다
        return true;
    }

    /** 게임의 정식 한국어 자막으로 대본의 빈칸을 채운다. 이미 고친 줄은 그대로 둔다. */
    public void fill(Draft d) throws IOException {
        boolean fresh = true;
        for (Draft.Item t : d.items) fresh &= t.ko.isEmpty() && t.en.isEmpty();
        if (fresh) {
            d.fill(Batch.load(new File(dir, "script.tsv")));
            d.save();
        }
    }

    /** 음성 번호(파일 이름) → 읽을 글. 풀 때 적어 둔 것이라 나중에 고친 글은 들어 있지 않다. */
    public Map<String, String> texts() throws IOException {
        Map<String, String> m = new java.util.HashMap<>();
        for (String l : new String(Batch.load(new File(dir, "script.tsv")), StandardCharsets.UTF_8).split("\n")) {
            String[] c = l.split("\t", -1);
            if (c.length > 1) m.put(c[0], c[1]);
        }
        return m;
    }

    /** 이 묶음에서 원본과 다른 소리(더빙한 것). 원본은 풀어 둔 것을 그대로 넣으므로 바이트까지 같다. */
    boolean[] dubbed(Awb b) throws IOException {
        String[] size = new String(Batch.load(new File(dir, "small.tab")), StandardCharsets.UTF_8).trim().split("\n");
        boolean[] o = new boolean[b.n];
        if (size.length != b.n) return null;
        try (RandomAccessFile in = new RandomAccessFile(new File(dir, "small.bin"), "r")) {
            long at = 0;
            for (int i = 0; i < b.n; i++) {
                int k = Integer.parseInt(size[i]);
                // 길이가 우연히 같을 수 있으므로 가운데 한 토막을 견준다
                int cut = Math.min(k, 4096);
                byte[] want = new byte[cut];
                in.seek(at + (k - cut) / 2);
                in.readFully(want);
                byte[] got = b.size(i) == k ? java.util.Arrays.copyOfRange(b.get(i), (k - cut) / 2, (k - cut) / 2 + cut) : null;
                o[i] = !java.util.Arrays.equals(want, got);
                at += k;
            }
        }
        return o;
    }

    /** 만든 음성을 넣고 나머지는 원본으로 채워 스위치 모드 폴더 꼴의 ZIP으로 묶는다. 넣은 수를 돌려준다. */
    public int pack(OutputStream out, String note) throws IOException {
        int[] cues = cues();
        int n = cues.length, put = 0;
        String[] size = new String(Batch.load(new File(dir, "small.tab")), StandardCharsets.UTF_8).trim().split("\n");
        if (size.length != n) throw new IOException("풀어 둔 해설이 깨졌습니다. 다시 골라 주세요");
        File data = new File(dir, "pack.tmp");
        long[] len = new long[n];
        int[] samples = new int[n];
        try {
            // 원본보다 길어져 한도를 넘으면 더빙한 줄의 음질을 조금 낮춘다
            int head = 16 + 2 * n + 4 * (n + 1);
            long end = 0;
            for (int frame : new int[]{FRAME, 256}) {
                put = 0;
                try (RandomAccessFile in = new RandomAccessFile(new File(dir, "small.bin"), "r");
                     OutputStream o = new BufferedOutputStream(new FileOutputStream(data), 1 << 16)) {
                    long at = 0;
                    for (int i = 0; i < n; i++) {
                        int k = Integer.parseInt(size[i]);
                        File f = made.get((id + cues[i]) + ".wav");
                        byte[] b;
                        if (f != null) {
                            Wav w = Wav.parse(Batch.load(f));
                            b = Hca.encode(Dsp.resample(w.mono, w.sampleRate, RATE), RATE, frame);
                            put++;
                        } else {
                            b = new byte[k];
                            in.seek(at);
                            in.readFully(b);
                        }
                        at += k;
                        len[i] = b.length;
                        samples[i] = be(b, 16, 4) * 1024 - be(b, 20, 2) - be(b, 22, 2);
                        o.write(b);
                    }
                }
                end = head;
                for (long k : len) end = (end + 31) / 32 * 32 + k;
                if (end <= LIMIT) break;
            }
            // 머리: 번호 2바이트씩, 자리 4바이트씩. 소리는 32바이트에 맞춰 놓는다
            ByteBuffer h = ByteBuffer.allocate((head + 31) / 32 * 32).order(ByteOrder.LITTLE_ENDIAN);
            h.put(new byte[]{'A', 'F', 'S', '2', 1, 4, 2, 0}).putInt(n).putShort((short) 32).putShort((short) 0);
            for (int i = 0; i < n; i++) h.putShort((short) i);
            end = head;
            h.putInt((int) end);
            for (int i = 0; i < n; i++) {
                end = (end + 31) / 32 * 32 + len[i];
                h.putInt((int) end);
            }
            if (end > LIMIT) throw new IOException(String.format(java.util.Locale.ROOT, "해설 파일이 %.0fMB라 스위치판의 제한(64MB)을 넘습니다. 대사를 조금 줄여 주세요", end / 1048576.0));
            MessageDigest md = MessageDigest.getInstance("MD5");
            CRC32 crc = new CRC32();
            each(h.array(), data, len, head, (b, m) -> {
                md.update(b, 0, m);
                crc.update(b, 0, m);
            });
            byte[] acb = table(Batch.load(new File(dir, "cue.acb")), samples, h.array(), md.digest());
            String base = folder() + "/DRACRO.CPK/snd/narration_gm" + id;
            try (ZipOutputStream z = new ZipOutputStream(out)) {
                z.setLevel(1);
                z.putNextEntry(new ZipEntry(base + ".acb"));
                z.write(acb);
                z.closeEntry();
                ZipEntry e = new ZipEntry(base + ".awb");
                e.setMethod(ZipEntry.STORED);
                e.setSize(end);
                e.setCompressedSize(end);
                e.setCrc(crc.getValue());
                z.putNextEntry(e);
                each(h.array(), data, len, head, (b, m) -> z.write(b, 0, m));
                z.closeEntry();
                z.putNextEntry(new ZipEntry("설치 방법과 결과.txt"));
                z.write(note.getBytes(StandardCharsets.UTF_8));
                z.closeEntry();
            }
            return put;
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IOException(e);
        } finally {
            data.delete();
        }
    }

    private interface Sink {
        void put(byte[] b, int n) throws IOException;
    }

    /** 묶음 파일의 바이트를 처음부터 차례로 흘려보낸다. */
    private static void each(byte[] head, File data, long[] len, int headEnd, Sink s) throws IOException {
        s.put(head, head.length);
        long at = head.length;
        byte[] b = new byte[1 << 16], zero = new byte[32];
        try (java.io.InputStream in = new java.io.BufferedInputStream(new java.io.FileInputStream(data), 1 << 16)) {
            for (long n : len) {
                int pad = (int) ((32 - at % 32) % 32);
                if (pad > 0) s.put(zero, pad);
                at += pad;
                for (long left = n; left > 0; ) {
                    int k = in.read(b, 0, (int) Math.min(left, b.length));
                    if (k <= 0) throw new IOException("임시 파일이 끊겼습니다");
                    s.put(b, k);
                    left -= k;
                }
                at += n;
            }
        }
    }

    private static int be(byte[] b, int at, int n) {
        int v = 0;
        for (int i = 0; i < n; i++) v = v << 8 | b[at + i] & 255;
        return v;
    }

    /** 이름표(ACB)에서 길이, 음질, 묶음 파일의 머리와 확인값을 새것에 맞춘다. */
    private static byte[] table(byte[] acb, int[] samples, byte[] head, byte[] md5) throws IOException {
        Cpk.Utf t = new Cpk.Utf(acb);
        Cpk.Utf cue = new Cpk.Utf(t.bytes(0, "CueTable")), wave = new Cpk.Utf(t.bytes(0, "WaveformTable"));
        for (int i = 0; i < samples.length; i++) {
            if (wave.number(i, "StreamAwbId") != i) throw new IOException("모르는 이름표입니다");
            wave.set(i, "NumSamples", samples[i]);
            cue.set(i, "Length", samples[i] * 1000L / RATE);
        }
        wave.setAll("SamplingRate", RATE);
        wave.setAll("NumChannels", 1);   // 다섯 개는 원래 스테레오다
        t.set(0, "CueTable", cue.packet());
        t.set(0, "WaveformTable", wave.packet());
        Cpk.Utf hash = new Cpk.Utf(t.bytes(0, "StreamAwbHash"));
        hash.set(0, "Hash", md5);
        t.set(0, "StreamAwbHash", hash.packet());
        Cpk.Utf h = new Cpk.Utf(t.bytes(0, "StreamAwbAfs2Header"));
        h.set(0, "Header", java.util.Arrays.copyOf(head, h.bytes(0, "Header").length));
        t.set(0, "StreamAwbAfs2Header", h.packet());
        return t.packet();
    }
}
