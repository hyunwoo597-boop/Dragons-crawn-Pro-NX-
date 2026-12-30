package kr.voicecloneai.core;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.util.Arrays;
import java.util.Map;

/**
 * 페르시아의 왕자 2의 NISDIGI.DAT에 새 음성을 넣는다.
 *
 * <p>파일: 목차 위치(u32), 목차 크기(u16), 자료들, 목차. 자료마다 앞에 더해서 255가 되게 하는 1바이트가 붙고, 목차의 크기에는 들어가지 않는다.
 * 목차의 한 줄: 번호(u16), 위치(u32), 크기(u16), 표시(3바이트). 음성 자료의 머리 13바이트 안에 샘플레이트, 샘플 수, 첫 샘플이 있다.
 */
public final class NisDat {
    private static final int HEAD = 13;   // 압축된 비트열 앞까지(더하기 바이트 빼고)

    private NisDat() {}

    private static int u16(byte[] b, int at) {
        return (b[at] & 255) | (b[at + 1] & 255) << 8;
    }

    private static long u32(byte[] b, int at) {
        return u16(b, at) | (long) u16(b, at + 2) << 16;
    }

    private static void put(byte[] b, int at, long v, int n) {
        for (int i = 0; i < n; i++) b[at + i] = (byte) (v >> 8 * i);
    }

    public static boolean matches(String entry) {
        String s = entry.replace('\\', '/');
        return s.substring(s.lastIndexOf('/') + 1).equalsIgnoreCase("NISDIGI.DAT");
    }

    /** sounds: 자료 번호 → 부호 없는 8비트 샘플. 나머지 자료는 바이트까지 그대로 옮긴다. */
    public static byte[] rebuild(byte[] dat, Map<Integer, byte[]> sounds) throws IOException {
        try {
            int at = (int) u32(dat, 0), size = u16(dat, 4);
            if (at < 6 || at + size != dat.length || u16(dat, at) != 1) throw new IOException("모르는 NISDIGI.DAT 구조입니다");
            final byte[] t = Arrays.copyOfRange(dat, at, at + size);
            int p = u16(t, 6), n = u16(t, p), used = 0;
            p += 2;
            ByteArrayOutputStream o = new ByteArrayOutputStream(dat.length + 65536);
            o.write(dat, 0, 6);
            long end = 6;   // 자료 사이의 빈 곳까지 그대로 둔다
            Integer[] order = new Integer[n];   // 목차는 번호순이지만 자료는 그 순서대로 놓여 있지 않다
            for (int k = 0; k < n; k++) order[k] = p + 11 * k;
            Arrays.sort(order, (x, y) -> Long.compare(u32(t, x + 2), u32(t, y + 2)));
            for (int q : order) {
                int id = u16(t, q), len = u16(t, q + 6);
                long from = u32(t, q + 2);
                if (from < end || from + len + 1 > at) throw new IOException("NISDIGI.DAT의 " + id + "번 자료 위치가 이상합니다");
                o.write(dat, (int) end, (int) (from - end));
                byte[] old = Arrays.copyOfRange(dat, (int) from + 1, (int) from + 1 + len), now = old;
                byte[] pcm = sounds.get(id);
                if (pcm != null) {
                    now = pack(old, pcm);
                    used++;
                }
                put(t, q + 2, o.size(), 4);
                put(t, q + 6, now.length, 2);
                int sum = 0;
                for (byte b : now) sum += b;
                o.write(255 - sum & 255);
                o.write(now, 0, now.length);
                end = from + len + 1;
            }
            if (used == 0) throw new IOException("NISDIGI.DAT에 들어갈 번호의 음성이 없습니다");
            o.write(dat, (int) end, (int) (at - end));
            int index = o.size();
            o.write(t, 0, t.length);
            byte[] r = o.toByteArray();
            put(r, 0, index, 4);
            return r;
        } catch (IndexOutOfBoundsException e) {
            throw new IOException("NISDIGI.DAT가 손상되었거나 모르는 구조입니다");
        }
    }

    /** 원래 크기를 넘으면 게임 메모리를 생각해 소리를 조금씩 줄여 맞춘다. 가장 많이 줄여도 원래의 60%이다. */
    private static byte[] pack(byte[] old, byte[] pcm) throws IOException {
        if (old.length < HEAD || pcm.length < 1 || pcm.length > 65535) throw new IOException("게임에 넣기에 소리가 너무 깁니다");
        byte[] best = null;
        for (int k = 0; k <= 5; k++) {   // 먼저 그대로, 그다음 들리지 않는 떨림을 없애고 조금씩 줄인다
            double g = 1 - 0.1 * Math.max(0, k - 1);
            byte[] x = new byte[pcm.length];
            for (int i = 0; i < x.length; i++) {
                double v = ((pcm[i] & 255) - 128) * g;
                x[i] = (byte) (k > 0 && Math.abs(v) <= 1.01 ? 128 : (int) Math.round(v) + 128);
            }
            byte[] bits = encode(x);
            if (best == null || bits.length < best.length - HEAD) {
                best = Arrays.copyOf(old, HEAD + bits.length);
                put(best, HEAD - 3, x.length, 2);
                best[HEAD - 1] = x[0];
                System.arraycopy(bits, 0, best, HEAD, bits.length);
            }
            if (best.length <= old.length) break;
        }
        if (best.length > 65535) throw new IOException("게임에 넣기에 소리가 너무 큽니다");
        return best;
    }

    /** Nis가 푸는 비트열을 만든다. 덩어리를 어디서 바꿀지는 전체가 가장 짧아지게 고른다. */
    public static byte[] encode(byte[] x) {
        int n = x.length - 1;
        final int inf = Integer.MAX_VALUE / 2;
        // cost[w]: 지금까지 쓰고 폭 w인 덩어리가 열려 있을 때의 비트 수. closed: 열린 덩어리가 없을 때
        int[] cost = new int[9];
        Arrays.fill(cost, inf);
        int closed = 0;
        byte[][] from = new byte[n][9];   // 0: 새 덩어리, 1: 이어 씀
        boolean[] flip = new boolean[n];
        byte[] shut = new byte[n + 1];    // i개를 쓴 뒤 닫을 때 가장 짧은 폭(9: 뒤집기)
        for (int i = 0; i < n; i++) {
            int d = (byte) (x[i + 1] - x[i]);
            int[] next = new int[9];
            Arrays.fill(next, inf);
            int c = inf;
            if (d == -128) {
                flip[i] = true;
                c = closed + 3;
                shut[i + 1] = 9;
            } else for (int w = 2; w <= 8; w++) {
                if (Math.abs(d) >= 1 << (w - 1)) continue;
                int go = cost[w] + w, fresh = closed + 3 + w;
                from[i][w] = (byte) (go <= fresh ? 1 : 0);
                next[w] = Math.min(go, fresh);
                if (next[w] + w < c) {
                    c = next[w] + w;
                    shut[i + 1] = (byte) w;
                }
            }
            cost = next;
            closed = c;
        }
        // 뒤에서부터 덩어리를 되짚는다
        int[] width = new int[n];
        boolean[] start = new boolean[n];
        for (int i = n; i > 0; ) {
            int w = shut[i];
            if (w == 9) {
                width[--i] = 9;
                start[i] = true;
                continue;
            }
            while (true) {
                width[--i] = w;
                if (from[i][w] == 0) break;
            }
            start[i] = true;
        }
        byte[] o = new byte[(closed + 7) / 8];
        int at = 0;
        for (int i = 0; i < n; i++) {
            int w = width[i];
            if (start[i]) at = write(o, at, w - 2, 3);
            if (w == 9) continue;
            at = write(o, at, (byte) (x[i + 1] - x[i]) & (1 << w) - 1, w);
            if (i + 1 == n || start[i + 1]) at = write(o, at, 1 << (w - 1), w);
        }
        return o;
    }

    private static int write(byte[] o, int at, int v, int n) {
        for (int k = n - 1; k >= 0; k--, at++) if ((v >> k & 1) != 0) o[at >> 3] |= (byte) (128 >> (at & 7));
        return at;
    }
}
