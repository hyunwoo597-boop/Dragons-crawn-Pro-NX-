package kr.voicecloneai.core;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** CRI CPK 묶음 파일에서 목차를 읽고 파일을 꺼낸다. 4GB에서 나눈 조각(.000, .001)도 이어서 읽는다. */
public final class Cpk {
    /** 아무 데서나 읽을 수 있는 파일. */
    public interface Source {
        long size() throws IOException;

        /** at부터 b를 가득 채운다. */
        void read(long at, byte[] b) throws IOException;
    }

    public static final class Entry {
        public final String path;
        public final long offset, stored, size;

        Entry(String path, long offset, long stored, long size) {
            this.path = path;
            this.offset = offset;
            this.stored = stored;
            this.size = size;
        }
    }

    public final List<Entry> entries = new ArrayList<>();
    private final Source in;

    /** 조각들을 하나로 잇는다. */
    public static Source join(List<Source> parts) {
        return parts.size() == 1 ? parts.get(0) : new Source() {
            @Override
            public long size() throws IOException {
                long n = 0;
                for (Source s : parts) n += s.size();
                return n;
            }

            @Override
            public void read(long at, byte[] b) throws IOException {
                int done = 0;
                for (Source s : parts) {
                    long n = s.size();
                    if (at < n && done < b.length) {
                        byte[] t = new byte[(int) Math.min(n - at, b.length - done)];
                        s.read(at, t);
                        System.arraycopy(t, 0, b, done, t.length);
                        done += t.length;
                        at = 0;
                    } else at -= n;
                    if (done == b.length) return;
                }
                throw new IOException("파일이 중간에 끊겼습니다. 나뉜 조각을 모두 골랐는지 확인하세요");
            }
        };
    }

    public Cpk(Source in) throws IOException {
        this.in = in;
        Utf h = section(0, "CPK ");
        Long toc = h.number(0, "TocOffset"), content = h.number(0, "ContentOffset");
        if (toc == null || toc == 0) throw new IOException("목차가 없는 CPK입니다");
        long base = content == null || content == 0 ? toc : Math.min(toc, content);
        Utf t = section(toc, "TOC ");
        for (int r = 0; r < t.rows; r++) {
            Long at = t.number(r, "FileOffset"), n = t.number(r, "FileSize"), x = t.number(r, "ExtractSize");
            String dir = t.string(r, "DirName"), name = t.string(r, "FileName");
            if (at == null || n == null || name.isEmpty()) continue;
            entries.add(new Entry(dir.isEmpty() ? name : dir + "/" + name, base + at, n, x == null ? n : x));
        }
    }

    private Utf section(long at, String magic) throws IOException {
        byte[] h = get(at, 16);
        if (!new String(h, 0, 4, StandardCharsets.ISO_8859_1).equals(magic)) throw new IOException("CPK 파일이 아닙니다");
        long n = le64(h, 8);
        if (n < 32 || n > 64L << 20) throw new IOException("CPK 목차가 이상합니다");
        return new Utf(get(at + 16, (int) n));
    }

    private byte[] get(long at, int n) throws IOException {
        if (at < 0 || n < 0 || at + n > in.size()) throw new IOException("파일이 중간에 끊겼습니다. 나뉜 조각을 모두 골랐는지 확인하세요");
        byte[] b = new byte[n];
        in.read(at, b);
        return b;
    }

    public Entry find(String path) throws IOException {
        for (Entry e : entries) if (e.path.equalsIgnoreCase(path)) return e;
        throw new IOException("이 CPK에는 " + path + " 파일이 없습니다");
    }

    /** 압축하지 않은 파일의 일부만 읽는다. */
    public byte[] part(Entry e, long at, int n) throws IOException {
        if (at < 0 || at + n > e.stored) throw new IOException("파일이 짧습니다: " + e.path);
        return get(e.offset + at, n);
    }

    public byte[] read(Entry e) throws IOException {
        if (e.stored > 256L << 20) throw new IOException("너무 큰 파일입니다: " + e.path);
        byte[] b = get(e.offset, (int) e.stored);
        return b.length >= 16 && new String(b, 0, 8, StandardCharsets.ISO_8859_1).equals("CRILAYLA") ? unpack(b) : b;
    }

    /** 압축되지 않은 큰 파일도 메모리에 다 올리지 않고 옮긴다. */
    public void copy(Entry e, java.io.OutputStream to) throws IOException {
        byte[] h = get(e.offset, (int) Math.min(e.stored, 8));
        if (new String(h, StandardCharsets.ISO_8859_1).equals("CRILAYLA")) {
            to.write(read(e));
            return;
        }
        for (long at = 0; at < e.stored; ) {
            byte[] b = get(e.offset + at, (int) Math.min(e.stored - at, 1 << 20));
            to.write(b);
            at += b.length;
        }
    }

    static long le32(byte[] b, int i) {
        return (b[i] & 255L) | (b[i + 1] & 255L) << 8 | (b[i + 2] & 255L) << 16 | (b[i + 3] & 255L) << 24;
    }

    private static long le64(byte[] b, int i) {
        return le32(b, i) | le32(b, i + 4) << 32;
    }

    /** CRILAYLA 압축 풀기. 뒤에서부터 푼다. */
    static byte[] unpack(byte[] d) throws IOException {
        long size = le32(d, 8), head = le32(d, 12);
        if (16 + head + 0x100 > d.length || size > 512L << 20) throw new IOException("압축이 깨졌습니다");
        byte[] o = new byte[(int) size + 0x100];
        System.arraycopy(d, 16 + (int) head, o, 0, 0x100);
        Bits b = new Bits(d, 16, (int) head - 1);
        int at = o.length - 1;
        int[] level = {2, 3, 5, 8};
        while (at >= 0x100) {
            if (b.get(1) == 0) {
                o[at--] = (byte) b.get(8);
                continue;
            }
            int off = b.get(13) + 3, n = 3;
            for (int l = 0; ; l++) {
                int w = level[Math.min(l, 3)], m = b.get(w);
                n += m;
                if (m != (1 << w) - 1) break;
            }
            if (at - n + 1 < 0x100 || at + off >= o.length) throw new IOException("압축이 깨졌습니다");
            for (int i = 0; i < n; i++, at--) o[at] = o[at + off];
        }
        return o;
    }

    private static final class Bits {
        private final byte[] d;
        private final int from;
        private int at, left;
        private long buf;

        Bits(byte[] d, int from, int at) {
            this.d = d;
            this.from = from;
            this.at = at;
        }

        int get(int n) throws IOException {
            while (left < n) {
                if (at < 0) throw new IOException("압축이 깨졌습니다");
                buf = buf << 8 | d[from + at--] & 255;
                left += 8;
            }
            left -= n;
            return (int) (buf >> left & (1L << n) - 1);
        }
    }

    /** CRI의 표(@UTF). ACB도 이 표로 되어 있다. */
    public static final class Utf {
        private static final int[] SIZE = {1, 1, 2, 2, 4, 4, 8, 8, 4, 8, 4, 8};
        public final String name;
        public final int rows;
        private final byte[] b;
        private final int strings, data;
        private final Map<String, int[]> columns = new HashMap<>();   // 이름 → {형, 자리, 줄마다 있는지}
        private final int first, width;

        public Utf(byte[] packet) throws IOException {
            b = packet;
            if (b.length < 32) throw new IOException("표가 너무 짧습니다");
            if (!magic()) {
                int m = 0x5F;
                for (int i = 0; i < b.length; i++) {
                    b[i] ^= (byte) m;
                    m = m * 0x15 & 255;
                }
                if (!magic()) throw new IOException("CRI 표가 아닙니다");
            }
            ByteBuffer p = ByteBuffer.wrap(b);
            try {
                first = (p.getShort(10) & 0xFFFF) + 8;   // 앞의 두 바이트는 판 번호
                strings = p.getInt(12) + 8;
                data = p.getInt(16) + 8;
                int cols = p.getShort(24) & 0xFFFF;
                width = p.getShort(26) & 0xFFFF;
                rows = p.getInt(28);
                if (first < 0 || strings < 0 || data < 0 || rows < 0 || first + (long) width * rows > b.length) throw new IOException("표가 깨졌습니다");
                name = text(p.getInt(20));
                int at = 32, in = 0;
                for (int c = 0; c < cols; c++) {
                    int f = b[at] & 255, type = f & 15, kind = f & 0xF0;
                    if (type >= SIZE.length) throw new IOException("모르는 표 형식입니다");
                    String n = text(p.getInt(at + 1));
                    at += 5;
                    if (kind == 0x30 || kind == 0x70) {
                        columns.put(n, new int[]{type, at, 0});
                        at += SIZE[type];
                    } else if (kind == 0x50) {
                        columns.put(n, new int[]{type, in, 1});
                        in += SIZE[type];
                    }
                }
            } catch (IndexOutOfBoundsException e) {
                throw new IOException("표가 깨졌습니다", e);
            }
        }

        private boolean magic() {
            return b[0] == '@' && b[1] == 'U' && b[2] == 'T' && b[3] == 'F';
        }

        private String text(int off) {
            int a = strings + off, e = a;
            if (a < 0 || a >= b.length) return "";
            while (e < b.length && b[e] != 0) e++;
            return new String(b, a, e - a, StandardCharsets.UTF_8);
        }

        private int at(int row, int[] c) {
            return c[2] == 1 ? first + row * width + c[1] : c[1];
        }

        public Long number(int row, String column) {
            int[] c = columns.get(column);
            if (c == null || c[0] > 7 || row >= rows) return null;
            long v = 0;
            for (int i = 0, p = at(row, c); i < SIZE[c[0]]; i++) v = v << 8 | b[p + i] & 255;
            return v;
        }

        public String string(int row, String column) {
            int[] c = columns.get(column);
            return c == null || c[0] != 10 || row >= rows ? "" : text(ByteBuffer.wrap(b).getInt(at(row, c)));
        }

        /** 숫자를 그 자리에서 고친다. */
        public void set(int row, String column, long v) throws IOException {
            int[] c = columns.get(column);
            if (c == null || c[0] > 7 || c[2] != 1 || row >= rows) throw new IOException("고칠 수 없는 칸입니다: " + column);
            for (int i = SIZE[c[0]] - 1, p = at(row, c); i >= 0; i--, v >>= 8) b[p + i] = (byte) v;
        }

        /** 모든 줄을 같은 숫자로 고친다. 줄마다 적지 않고 한 번만 적어 둔 칸에도 쓴다. */
        public void setAll(String column, long v) throws IOException {
            int[] c = columns.get(column);
            if (c == null || c[0] > 7) throw new IOException("고칠 수 없는 칸입니다: " + column);
            for (int r = 0; r < (c[2] == 1 ? rows : 1); r++) {
                long x = v;
                for (int i = SIZE[c[0]] - 1, p = at(r, c); i >= 0; i--, x >>= 8) b[p + i] = (byte) x;
            }
        }

        /** 자료를 같은 길이의 다른 자료로 바꾼다. */
        public void set(int row, String column, byte[] v) throws IOException {
            int[] c = columns.get(column);
            if (c == null || c[0] != 11 || row >= rows) throw new IOException("고칠 수 없는 칸입니다: " + column);
            ByteBuffer p = ByteBuffer.wrap(b);
            int q = at(row, c), a = data + p.getInt(q);
            if (p.getInt(q + 4) != v.length) throw new IOException("길이가 달라 바꿀 수 없습니다: " + column);
            System.arraycopy(v, 0, b, a, v.length);
        }

        public byte[] packet() {
            return b;
        }

        /** 표 안에 든 자료. 없으면 빈 배열. */
        public byte[] bytes(int row, String column) {
            int[] c = columns.get(column);
            if (c == null || c[0] != 11 || row >= rows) return new byte[0];
            ByteBuffer p = ByteBuffer.wrap(b);
            int q = at(row, c), a = data + p.getInt(q), n = p.getInt(q + 4);
            return a < 0 || n <= 0 || a + (long) n > b.length ? new byte[0] : Arrays.copyOfRange(b, a, a + n);
        }
    }
}
