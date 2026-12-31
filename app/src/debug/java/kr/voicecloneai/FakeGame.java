package kr.voicecloneai;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;

import kr.voicecloneai.core.Hca;

/** 해설 더빙을 시험할 때 쓰는 가짜 게임 파일. 구조만 같고 소리와 글은 지어낸 것이다. */
public final class FakeGame {
    private FakeGame() {}

    /** CRI 표. 칸 형: 1=1바이트, 2=2바이트, 4=4바이트, 6=8바이트, 10=글, 11=자료. 줄마다 적으면 0x50, 한 번만 적으면 0x30을 더한다. */
    static byte[] utf(String name, String[] cols, int[] types, Object[][] rows) {
        ByteArrayOutputStream text = new ByteArrayOutputStream(), data = new ByteArrayOutputStream(), col = new ByteArrayOutputStream(), body = new ByteArrayOutputStream();
        Map<String, Integer> seen = new HashMap<>();
        word(text, "<NULL>", seen);
        int nameAt = word(text, name, seen);
        for (int c = 0; c < cols.length; c++) {
            col.write(types[c]);
            num(col, word(text, cols[c], seen), 4);
            if (types[c] < 0x40) value(col, types[c] & 15, rows[0][c], text, data, seen);
        }
        for (Object[] r : rows) for (int c = 0; c < cols.length; c++) if (types[c] >= 0x40) value(body, types[c] & 15, r[c], text, data, seen);
        int first = 32 + col.size(), str = first + body.size(), dat = str + text.size();
        ByteBuffer b = ByteBuffer.allocate(dat + data.size());
        b.put("@UTF".getBytes(StandardCharsets.UTF_8)).putInt(b.capacity() - 8).putShort((short) 1).putShort((short) (first - 8)).putInt(str - 8).putInt(dat - 8).putInt(nameAt)
                .putShort((short) cols.length).putShort((short) (body.size() / rows.length)).putInt(rows.length);
        b.put(col.toByteArray()).put(body.toByteArray()).put(text.toByteArray()).put(data.toByteArray());
        return b.array();
    }

    private static int word(ByteArrayOutputStream t, String s, Map<String, Integer> seen) {
        Integer at = seen.get(s);
        if (at != null) return at;
        int n = t.size();
        seen.put(s, n);
        byte[] b = s.getBytes(StandardCharsets.UTF_8);
        t.write(b, 0, b.length);
        t.write(0);
        return n;
    }

    private static void num(ByteArrayOutputStream o, long v, int n) {
        for (int i = n - 1; i >= 0; i--) o.write((int) (v >> 8 * i));
    }

    private static void value(ByteArrayOutputStream o, int type, Object v, ByteArrayOutputStream text, ByteArrayOutputStream data, Map<String, Integer> seen) {
        if (type == 10) num(o, word(text, (String) v, seen), 4);
        else if (type == 11) {
            byte[] d = (byte[]) v;
            num(o, data.size(), 4);
            num(o, d.length, 4);
            data.write(d, 0, d.length);
        } else num(o, ((Number) v).longValue(), type == 1 ? 1 : type == 2 ? 2 : type == 4 ? 4 : 8);
    }

    static void cpk(File f, String[] path, byte[][] files) throws IOException {
        int toc = 0x800, content = 0x2000, at = content;
        Object[][] rows = new Object[files.length][];
        for (int i = 0; i < files.length; i++) {
            int s = path[i].lastIndexOf('/');
            rows[i] = new Object[]{path[i].substring(0, s), path[i].substring(s + 1), files[i].length, files[i].length, at - toc, i};
            at += (files[i].length + 0x7FF) / 0x800 * 0x800;
        }
        byte[] t = utf("CpkTocInfo", new String[]{"DirName", "FileName", "FileSize", "ExtractSize", "FileOffset", "ID"}, new int[]{0x5A, 0x5A, 0x54, 0x54, 0x56, 0x54}, rows);
        byte[] h = utf("CpkHeader", new String[]{"ContentOffset", "TocOffset", "TocSize", "Files", "Align"}, new int[]{0x56, 0x56, 0x56, 0x54, 0x52},
                new Object[][]{{content, toc, t.length + 16, files.length, 0x800}});
        try (FileOutputStream o = new FileOutputStream(f)) {
            byte[] head = new byte[content];
            ByteBuffer b = ByteBuffer.wrap(head).order(ByteOrder.LITTLE_ENDIAN);
            b.put("CPK ".getBytes(StandardCharsets.UTF_8)).putInt(255).putLong(h.length).put(h).position(toc);
            b.put("TOC ".getBytes(StandardCharsets.UTF_8)).putInt(255).putLong(t.length).put(t);
            o.write(head);
            for (byte[] x : files) {
                o.write(x);
                o.write(new byte[(0x800 - x.length % 0x800) % 0x800]);
            }
        }
    }

    static byte[] fmsb(String[] s) {
        ByteArrayOutputStream t = new ByteArrayOutputStream();
        for (String x : s) {
            byte[] b = x.getBytes(StandardCharsets.UTF_8);
            t.write(b, 0, b.length);
            t.write(0);
        }
        ByteBuffer b = ByteBuffer.allocate(48 + 8 * s.length + t.size()).order(ByteOrder.LITTLE_ENDIAN);
        b.put("FMSB".getBytes(StandardCharsets.UTF_8)).putInt(b.capacity() - 32).putInt(48);
        b.position(0x14);
        b.putInt(s.length);
        b.position(48 + 8 * s.length);
        b.put(t.toByteArray());
        return b.array();
    }

    /** speech는 앞쪽 대사에 돌아가며 넣을 48kHz 소리. sound와 korean에 게임 파일을 쓴다. */
    public static void write(File sound, File korean, int id, int[] cues, int lines, float[][] speech, String[] ko) throws Exception {
        int n = cues.length;
        byte[] quiet = Hca.encode(new float[4800], 48000, 341);
        byte[][] talk = new byte[speech.length][];
        for (int i = 0; i < talk.length; i++) talk[i] = Hca.encode(speech[i], 48000, 341);
        int head = 16 + 2 * n + 4 * (n + 1), at = head;
        ByteBuffer h = ByteBuffer.allocate((head + 31) / 32 * 32).order(ByteOrder.LITTLE_ENDIAN);
        h.put(new byte[]{'A', 'F', 'S', '2', 1, 4, 2, 0}).putInt(n).putInt(32);
        for (int i = 0; i < n; i++) h.putShort((short) i);
        h.putInt(at);
        ByteArrayOutputStream body = new ByteArrayOutputStream();
        Object[][] cue = new Object[n][], wave = new Object[n][];
        for (int i = 0; i < n; i++) {
            byte[] b = i < ko.length ? talk[i % talk.length] : quiet;
            int samples = i < ko.length ? speech[i % talk.length].length : 4800;
            while (body.size() % 32 != 0) body.write(0);
            body.write(b, 0, b.length);
            h.putInt(at = h.capacity() + body.size());
            cue[i] = new Object[]{id + cues[i], 3, i, samples / 48};
            wave[i] = new Object[]{2, 1, 48000, samples, i};
        }
        byte[] awb = new byte[h.capacity() + body.size()];
        System.arraycopy(h.array(), 0, awb, 0, h.capacity());
        System.arraycopy(body.toByteArray(), 0, awb, h.capacity(), body.size());
        byte[] acb = utf("Header", new String[]{"CueTable", "WaveformTable", "StreamAwbHash", "StreamAwbAfs2Header", "Name"}, new int[]{0x5B, 0x5B, 0x5B, 0x5B, 0x5A}, new Object[][]{{
                utf("Cue", new String[]{"CueId", "ReferenceType", "ReferenceIndex", "Length"}, new int[]{0x54, 0x51, 0x52, 0x54}, cue),
                utf("Waveform", new String[]{"EncodeType", "NumChannels", "SamplingRate", "NumSamples", "StreamAwbId"}, new int[]{0x51, 0x51, 0x32, 0x54, 0x52}, wave),
                utf("StreamAwb", new String[]{"Name", "Hash"}, new int[]{0x5A, 0x5B}, new Object[][]{{"narration", java.security.MessageDigest.getInstance("MD5").digest(awb)}}),
                utf("StreamAwbHeader", new String[]{"Header"}, new int[]{0x5B}, new Object[][]{{java.util.Arrays.copyOf(h.array(), head + 2)}}), "narration"}});
        String[] a = new String[lines], b = new String[lines];
        for (int i = 0; i < lines; i++) {
            a[i] = "これは" + i + "番目の\nせりふです。";
            b[i] = i < ko.length ? ko[i] : "시험 " + i;
        }
        cpk(sound, new String[]{"snd/narration_gm" + id + ".acb", "snd/narration_gm" + id + ".awb", "msgsheet/EventMsg.fms"}, new byte[][]{acb, awb, fmsb(a)});
        cpk(korean, new String[]{"msgsheet/EventMsg_KR.fms"}, new byte[][]{fmsb(b)});
    }
}
