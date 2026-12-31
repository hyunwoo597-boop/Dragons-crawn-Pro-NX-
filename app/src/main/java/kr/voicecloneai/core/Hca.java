package kr.voicecloneai.core;

import java.io.IOException;
import java.util.Arrays;

/**
 * CRI HCA(모노) 풀기와 만들기. VGAudio(MIT, Alex Barney)의 CriHca 코드를 Java로 옮겼다.
 * 암호가 없고 고음 복원을 쓰지 않는 소리만 다룬다.
 */
public final class Hca {
    private static final byte[][] BITS = {
            {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
            {0, 0, 0, 0, 0, 0, 0, 2, 1, 2, 0, 0, 0, 0, 0, 0},
            {0, 0, 0, 0, 0, 0, 3, 2, 2, 2, 3, 0, 0, 0, 0, 0},
            {0, 0, 0, 0, 0, 3, 3, 3, 2, 3, 3, 3, 0, 0, 0, 0},
            {0, 0, 0, 0, 4, 3, 3, 3, 3, 3, 3, 3, 4, 0, 0, 0},
            {0, 0, 0, 4, 4, 4, 3, 3, 3, 3, 3, 4, 4, 4, 0, 0},
            {0, 0, 4, 4, 4, 4, 4, 3, 3, 3, 4, 4, 4, 4, 4, 0},
            {0, 4, 4, 4, 4, 4, 4, 4, 3, 4, 4, 4, 4, 4, 4, 4}};
    private static final byte[][] CODE = {
            {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
            {0, 0, 0, 0, 0, 0, 0, 3, 0, 2, 0, 0, 0, 0, 0, 0},
            {0, 0, 0, 0, 0, 0, 7, 2, 0, 1, 6, 0, 0, 0, 0, 0},
            {0, 0, 0, 0, 0, 7, 5, 3, 0, 2, 4, 6, 0, 0, 0, 0},
            {0, 0, 0, 0, 15, 6, 4, 2, 0, 1, 3, 5, 14, 0, 0, 0},
            {0, 0, 0, 15, 13, 11, 4, 2, 0, 1, 3, 10, 12, 14, 0, 0},
            {0, 0, 15, 13, 11, 9, 7, 2, 0, 1, 6, 8, 10, 12, 14, 0},
            {0, 15, 13, 11, 9, 7, 5, 3, 0, 2, 4, 6, 8, 10, 12, 14}};
    private static final byte[][] READ_BITS = {
            {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
            {1, 1, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
            {2, 2, 2, 2, 2, 2, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0},
            {2, 2, 3, 3, 3, 3, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0},
            {3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4},
            {3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4},
            {3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
            {3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4}};
    private static final byte[][] READ = {
            {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
            {0, 0, 1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
            {0, 0, 1, 1, -1, -1, 2, -2, 0, 0, 0, 0, 0, 0, 0, 0},
            {0, 0, 1, -1, 2, -2, 3, -3, 0, 0, 0, 0, 0, 0, 0, 0},
            {0, 0, 1, 1, -1, -1, 2, 2, -2, -2, 3, 3, -3, -3, 4, -4},
            {0, 0, 1, 1, -1, -1, 2, 2, -2, -2, 3, -3, 4, -4, 5, -5},
            {0, 0, 1, 1, -1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6, -6},
            {0, 0, 1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6, -6, 7, -7}};
    private static final int[] MAX_BITS = {0, 2, 3, 3, 4, 4, 4, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    private static final int[] CURVE = {15, 14, 14, 14, 14, 14, 14, 13, 13, 13, 13, 13, 13, 12, 12, 12, 12, 12, 12, 11, 11, 11, 11, 11, 11, 10, 10, 10, 10, 10, 10, 10, 9, 9, 9, 9, 9, 9, 8, 8, 8, 8, 8, 8, 7, 6, 6, 5, 4, 4, 4, 3, 3, 3, 2, 2, 2, 2, 1};
    private static final String WINDOW = "3a3504f03b0183b83b70c5383bbb92683c04a8093c3082003c61284c3c8b3f173ca839923cc77fbd3ce911103d0677cd3d198fc43d2dd35c3d434643"
            + "3d59ecc13d71cba83d85741e3d92a4133da078b43daef5223dbe1c9e3dcdf27b3dde7a1d3defb6ed3e00d62b3e0a2eda3e13e72a3e1e00b13e287cf2"
            + "3e335d553e3ea3213e4a4f753e56633f3e62df373e6fc3d13e7d11383e8563a23e8c72b73e93b5613e9b2aef3ea2d26f3eaaaaab3eb2b2223ebae706"
            + "3ec347373ecbd03d3ed47f463edd51283ee6425c3eef4eff3ef872d73f00d4a93f0576ca3f0a1d3b3f0ec5483f136c253f180ef23f1caac23f213ca2"
            + "3f25c1a53f2a36e73f2e99983f32e7053f371c9e3f3b37fe3f3f36f23f4317803f46d7e63f4a76a43f4df27c3f514a6f3f547dc53f578c033f5a74ee"
            + "3f5d38873f5fd7073f6250da3f64a6993f66d9083f68e90e3f6ad7b13f6ca6113f6e55623f6fe6e73f715bef3f72b5d13f73f5e63f751d893f762e13"
            + "3f7728d73f780f203f78e2343f79a34c3f7a53973f7af4393f7b86483f7c0ace3f7c82c83f7cef263f7d50cb3f7da88e3f7df7373f7e3d863f7e7c2a"
            + "3f7eb3cc3f7ee5073f7f106c3f7f36833f7f57ca3f7f74b63f7f8db63f7fa32e3f7fb57b3f7fc4f63f7fd1ed3f7fdcad3f7fe5793f7fec903f7ff22e"
            + "3f7ff6883f7ff9d03f7ffc323f7ffdda3f7ffeed3f7fff8f3f7fffdf3f7ffffc";
    private static final double[] WIN = new double[128], SCALE = new double[64], UNSCALE = new double[64], STEP = new double[16], INV = new double[16],
            DEAD = new double[16];
    private static final double[][] SIN = new double[8][], COS = new double[8][];
    private static final int[] SHUFFLE = new int[128];
    private static final int[] CRC = new int[256];

    static {
        for (int i = 0; i < 128; i++) WIN[i] = Float.intBitsToFloat((int) Long.parseLong(WINDOW.substring(i * 8, i * 8 + 8), 16));
        for (int i = 0; i < 64; i++) {
            SCALE[i] = Math.sqrt(128) * Math.pow(Math.pow(2, 53.0 / 128), i - 63);
            UNSCALE[i] = 1 / SCALE[i];
        }
        for (int i = 0; i < 16; i++) {
            int m = i < 8 ? i : (1 << i - 4) - 1;
            INV[i] = m + 0.5;
            STEP[i] = i == 0 ? 0 : 1 / INV[i];
            DEAD[i] = Double.longBitsToDouble(Double.doubleToLongBits(STEP[i] / 2) - (m + 1));
        }
        for (int b = 0; b < 8; b++) {
            int n = 1 << b;
            SIN[b] = new double[n];
            COS[b] = new double[n];
            for (int i = 0; i < n; i++) {
                double v = Math.PI * (4 * i + 1) / (4 * n);
                SIN[b][i] = Math.sin(v);
                COS[b][i] = Math.cos(v);
            }
        }
        for (int i = 0; i < 128; i++) SHUFFLE[i] = Integer.reverse(i ^ i / 2) >>> 25;
        for (int i = 0; i < 256; i++) {
            int c = i << 8;
            for (int j = 0; j < 8; j++) c = (c & 0x8000) != 0 ? c << 1 ^ 0x8005 : c << 1;
            CRC[i] = c & 0xFFFF;
        }
    }

    private Hca() {}

    private static int crc(byte[] b, int at, int n) {
        int c = 0;
        for (int i = at; i < at + n; i++) c = (c << 8 ^ CRC[c >> 8 ^ b[i] & 255]) & 0xFFFF;
        return c;
    }

    private static int be(byte[] b, int at, int n) {
        int v = 0;
        for (int i = 0; i < n; i++) v = v << 8 | b[at + i] & 255;
        return v;
    }

    private static void put(byte[] b, int at, int n, int v) {
        for (int i = 0; i < n; i++) b[at + i] = (byte) (v >> 8 * (n - 1 - i));
    }

    /** 머리에 적힌 내용. */
    public static final class Info {
        public int channels, rate, frames, samples, frameSize, head;

        public double seconds() {
            return samples / (double) rate;
        }
    }

    /** 앞부분(96바이트쯤)만 있어도 된다. */
    public static Info info(byte[] b, int at) throws IOException {
        if (b.length < at + 0x30 || (be(b, at, 4) & 0x7F7F7F7F) != 0x48434100) throw new IOException("HCA 소리가 아닙니다");
        Info h = new Info();
        h.head = be(b, at + 6, 2);
        if (b.length < at + h.head || h.head < 0x30 || crc(b, at, h.head) != 0) throw new IOException("HCA 머리가 깨졌습니다");
        if (be(b, at + 8, 4) != 0x666D7400 || be(b, at + 24, 4) != 0x636F6D70) throw new IOException("암호가 걸렸거나 모르는 HCA입니다");
        int ch = b[at + 12] & 255;
        h.channels = ch;
        h.rate = be(b, at + 13, 3);
        h.frames = be(b, at + 16, 4);
        h.samples = h.frames * 1024 - be(b, at + 20, 2) - be(b, at + 22, 2);
        h.frameSize = be(b, at + 28, 2);
        int c = at + 30;
        if (ch < 1 || ch > 2 || b[c] != 1 || b[c + 1] != 15 || (b[c + 4] & 255) != 128 || (b[c + 5] & 255) != 128 || b[c + 7] != 0 || b[c + 6] != 0)
            throw new IOException("다룰 수 없는 HCA 설정입니다");
        for (int i = at + 38; i + 6 <= at + h.head; i++)
            if (be(b, i, 4) == 0x63697068 && be(b, i + 4, 2) != 0) throw new IOException("암호가 걸린 HCA입니다");
        if (h.samples < 0) h.samples = 0;
        return h;
    }

    private static final class Dct {
        private final double[] before = new double[128], in = new double[128], t = new double[128], o = new double[128];

        void forward(double[] x, double[] y) {
            for (int i = 0; i < 64; i++) {
                in[i] = WIN[63 - i] * -x[64 + i] - WIN[64 + i] * x[63 - i];
                in[64 + i] = WIN[i] * before[i] - WIN[127 - i] * before[127 - i];
            }
            dct4(in, y);
            System.arraycopy(x, 0, before, 0, 128);
        }

        void inverse(double[] x, double[] y) {
            dct4(x, o);
            for (int i = 0; i < 64; i++) {
                y[i] = WIN[i] * o[i + 64] + before[i];
                y[i + 64] = WIN[i + 64] * -o[127 - i] - before[i + 64];
                before[i] = WIN[127 - i] * -o[63 - i];
                before[i + 64] = WIN[63 - i] * o[i];
            }
        }

        private void dct4(double[] x, double[] y) {
            double[] s = SIN[7], c = COS[7];
            for (int i = 0; i < 64; i++) {
                int k = i * 2;
                double a = x[k], b = x[127 - k];
                t[k] = a * c[i] + b * s[i];
                t[k + 1] = a * s[i] - b * c[i];
            }
            for (int stage = 0; stage < 6; stage++) {
                int blocks = 1 << stage, size = 1 << 6 - stage, half = size / 2;
                s = SIN[5 - stage];
                c = COS[5 - stage];
                for (int b = 0; b < blocks; b++) for (int i = 0; i < half; i++) {
                    int f = (b * size + i) * 2, k = f + size;
                    double p = t[f] - t[k], q = t[f + 1] - t[k + 1];
                    t[f] += t[k];
                    t[f + 1] += t[k + 1];
                    t[k] = p * c[i] + q * s[i];
                    t[k + 1] = p * s[i] - q * c[i];
                }
            }
            for (int i = 0; i < 128; i++) y[i] = t[SHUFFLE[i]] * 0.125;
        }
    }

    private static final class Reader {
        private final byte[] b;
        private int at;
        private final int end;

        Reader(byte[] b, int from, int bytes) {
            this.b = b;
            at = from * 8;
            end = (from + bytes) * 8;
        }

        int peek(int n) {
            int v = 0;
            for (int i = 0, p = at; i < n; i++, p++) v = v << 1 | (p < end ? b[p >> 3] >> 7 - (p & 7) & 1 : 0);
            return v;
        }

        int read(int n) {
            int v = peek(n);
            at += n;
            return v;
        }
    }

    private static int resolution(int scale, int noise) {
        return scale == 0 ? 0 : CURVE[Math.max(0, Math.min(58, noise - 5 * scale / 2 + 2))];
    }

    /** b의 at부터 시작하는 HCA 하나를 푼다. 값은 -1~1. */
    public static float[] decode(byte[] b, int at) throws IOException {
        Info h = info(b, at);
        if (b.length < at + h.head + (long) h.frames * h.frameSize) throw new IOException("HCA 소리가 중간에 끊겼습니다");
        float[] out = new float[h.samples];
        int delay = be(b, at + 20, 2);
        int ch = h.channels;
        Dct[] d = new Dct[ch];
        for (int c = 0; c < ch; c++) d[c] = new Dct();
        int[] scale = new int[128], res = new int[128];
        int[][] of = new int[ch][128];
        double[][] gain = new double[ch][128];
        double[] pcm = new double[128], spec = new double[128];
        for (int f = 0; f < h.frames; f++) {
            int from = at + h.head + f * h.frameSize;
            if (be(b, from, 2) != 0xFFFF || crc(b, from, h.frameSize) != 0) throw new IOException("HCA 소리가 깨졌습니다");
            Reader r = new Reader(b, from, h.frameSize - 2);
            r.read(16);
            int noise = r.read(9), edge = r.read(7);
            for (int c = 0; c < ch; c++) {
                int delta = r.read(3);
                if (delta == 0) Arrays.fill(scale, 0);
                else if (delta >= 6) for (int i = 0; i < 128; i++) scale[i] = r.read(6);
                else {
                    scale[0] = r.read(6);
                    int max = 1 << delta - 1, bias = max - 1;
                    for (int i = 1; i < 128; i++) {
                        int v = r.read(delta) - bias;
                        scale[i] = v < max ? scale[i - 1] + v : r.read(6);
                        if (scale[i] < 0 || scale[i] > 63) throw new IOException("HCA 소리가 깨졌습니다");
                    }
                }
                for (int i = 0; i < 128; i++) {
                    of[c][i] = resolution(scale[i], i < edge ? noise - 1 : noise);
                    gain[c][i] = SCALE[scale[i]] * STEP[of[c][i]];
                }
            }
            for (int s = 0; s < 8; s++) for (int c = 0; c < ch; c++) {
                res = of[c];
                for (int i = 0; i < 128; i++) {
                    int n = MAX_BITS[res[i]], k = r.peek(n), q;
                    if (res[i] < 8) {
                        n = READ_BITS[res[i]][k];
                        q = READ[res[i]][k];
                    } else {
                        q = k / 2 * (1 - k % 2 * 2);
                        if (q == 0) n--;
                    }
                    r.at += n;
                    spec[i] = q * gain[c][i];
                }
                d[c].inverse(spec, pcm);
                int o = f * 1024 + s * 128 - delay;
                for (int i = 0; i < 128; i++) if (o + i >= 0 && o + i < out.length) out[o + i] += (float) (Math.max(-1, Math.min(1, pcm[i])) / ch);
            }
        }
        return out;
    }

    private static final class Writer {
        private final byte[] b;
        private int at;

        Writer(byte[] b, int from) {
            this.b = b;
            at = from * 8;
        }

        void write(int v, int n) {
            for (int i = n - 1; i >= 0; i--, at++) if ((v >> i & 1) != 0) b[at >> 3] |= (byte) (0x80 >> (at & 7));
        }
    }

    /** 소리를 HCA로 만든다. frameSize는 1024샘플마다 쓰는 바이트 수. */
    public static byte[] encode(float[] x, int rate, int frameSize) throws IOException {
        int frames = (x.length + 128 + 1023) / 1024, head = 0x60;
        byte[] b = new byte[head + frames * frameSize];
        put(b, 0, 4, 0x48434100);
        put(b, 4, 2, 0x0200);
        put(b, 6, 2, head);
        put(b, 8, 4, 0x666D7400);
        b[12] = 1;
        put(b, 13, 3, rate);
        put(b, 16, 4, frames);
        put(b, 20, 2, 128);
        put(b, 22, 2, frames * 1024 - 128 - x.length);
        put(b, 24, 4, 0x636F6D70);
        put(b, 28, 2, frameSize);
        byte[] set = {1, 15, 1, 1, (byte) 128, (byte) 128, 0, 0};
        System.arraycopy(set, 0, b, 30, 8);
        put(b, 40, 4, 0x63697068);
        put(b, 46, 4, 0x70616400);
        put(b, head - 2, 2, crc(b, 0, head - 2));

        Dct d = new Dct();
        double[] pcm = new double[128];
        double[][] spec = new double[8][128], in = new double[128][8];
        int[] scale = new int[128], res = new int[128];
        for (int f = 0; f < frames; f++) {
            for (int s = 0; s < 8; s++) {
                for (int i = 0; i < 128; i++) {
                    int p = f * 1024 + s * 128 + i;
                    pcm[i] = p < x.length ? Math.max(-1, Math.min(32767 / 32768.0, x[p])) : 0;
                }
                d.forward(pcm, spec[s]);
            }
            for (int i = 0; i < 128; i++) {
                double m = 0;
                for (int s = 0; s < 8; s++) m = Math.max(m, Math.abs(spec[s][i]));
                int lo = 0, hi = 63;
                while (lo < hi) {
                    int mid = (lo + hi) / 2;
                    if (SCALE[mid] <= m) lo = mid + 1;
                    else hi = mid;
                }
                scale[i] = lo;
                for (int s = 0; s < 8; s++) in[i][s] = lo == 0 ? 0 : Math.max(-0.999999999999, Math.min(0.999999999999, spec[s][i] * UNSCALE[lo]));
            }
            int room = frameSize * 8, top = 127, noise;
            int[] delta = delta(scale);
            while ((noise = level(scale, in, delta[1], room)) < 0) {   // 자리가 모자라면 높은 소리부터 버린다
                top -= 2;
                if (top < 0) throw new IOException("음질을 너무 낮게 잡았습니다");
                scale[top + 1] = scale[top + 2] = 0;
                for (int s = 0; s < 8; s++) in[top + 1][s] = in[top + 2][s] = 0;
                delta = delta(scale);
            }
            int edge = 0;
            if (noise > 0) {
                int lo = 0, hi = 127;
                while (lo < hi) {
                    int mid = (lo + hi + 1) / 2;
                    if (used(scale, in, delta[1], noise, mid) <= room) lo = mid;
                    else hi = mid - 1;
                }
                edge = lo;
            }
            int from = head + f * frameSize;
            Writer w = new Writer(b, from);
            w.write(0xFFFF, 16);
            w.write(noise, 9);
            w.write(edge, 7);
            int db = delta[0];
            w.write(db, 3);
            if (db == 6) for (int v : scale) w.write(v, 6);
            else if (db > 0) {
                w.write(scale[0], 6);
                int max = (1 << db - 1) - 1;
                for (int i = 1; i < 128; i++) {
                    int v = scale[i] - scale[i - 1];
                    if (Math.abs(v) > max) {
                        w.write((1 << db) - 1, db);
                        w.write(scale[i], 6);
                    } else w.write(max + v, db);
                }
            }
            for (int i = 0; i < 128; i++) res[i] = resolution(scale[i], i < edge ? noise - 1 : noise);
            for (int s = 0; s < 8; s++) for (int i = 0; i < 128; i++) {
                if (res[i] == 0) continue;
                int q = quantize(in[i][s], res[i]);
                if (res[i] < 8) w.write(CODE[res[i]][q + 8], BITS[res[i]][q + 8]);
                else {
                    w.write(Math.abs(q), MAX_BITS[res[i]] - 1);
                    if (q != 0) w.write(q > 0 ? 0 : 1, 1);
                }
            }
            if (w.at > (from + frameSize - 2) * 8) throw new IOException("HCA를 만드는 중 자리가 넘쳤습니다");
            put(b, from + frameSize - 2, 2, crc(b, from, frameSize - 2));
        }
        return b;
    }

    private static int quantize(double v, int r) {
        return (int) (v * INV[r] + INV[r] + 1) - (int) (INV[r] + 0.5);
    }

    /** {한 칸 차이를 적을 비트 수, 머리에 드는 비트 수} */
    private static int[] delta(int[] scale) {
        boolean empty = true;
        for (int v : scale) empty &= v == 0;
        if (empty) return new int[]{0, 3};
        int best = 6, len = 3 + 6 * 128;
        for (int n = 1; n < 6; n++) {
            int max = (1 << n - 1) - 1, l = 9;
            for (int i = 1; i < 128; i++) l += Math.abs(scale[i] - scale[i - 1]) > max ? n + 6 : n;
            if (l < len) {
                len = l;
                best = n;
            }
        }
        return new int[]{best, len};
    }

    private static int level(int[] scale, double[][] in, int head, int room) {
        int lo = 0, hi = 255;
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (used(scale, in, head, mid, 0) > room) lo = mid + 1;
            else hi = mid;
        }
        return lo == 255 && used(scale, in, head, 255, 0) > room ? -1 : lo;
    }

    private static int used(int[] scale, double[][] in, int head, int noise, int edge) {
        int n = 48 + head;
        for (int i = 0; i < 128; i++) {
            int r = resolution(scale[i], i < edge ? noise - 1 : noise);
            if (r == 0) continue;
            if (r >= 8) for (double v : in[i]) n += MAX_BITS[r] - 1 + (Math.abs(v) >= DEAD[r] ? 1 : 0);
            else for (double v : in[i]) n += BITS[r][quantize(v, r) + 8];
        }
        return n;
    }
}
