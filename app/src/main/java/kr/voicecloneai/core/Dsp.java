package kr.voicecloneai.core;

/** 리샘플링, 무음 정리, 음량 맞춤, 음높이를 바꾸지 않는 속도 조절. */
public final class Dsp {
    private Dsp() {}

    /** 창 씌운 sinc 리샘플링. 낮은 주파수로 갈 때 접힘 잡음을 막는다. */
    public static float[] resample(float[] x, int from, int to) {
        if (from == to || x.length == 0) return x.clone();
        int n = (int) Math.max(1, Math.round(x.length * (double) to / from));
        float[] y = new float[n];
        double cut = Math.min(1.0, (double) to / from) * 0.96;
        int half = (int) Math.ceil(24 / cut), g = gcd(from, to), up = to / g, down = from / g;
        // 같은 어긋남이 up개마다 되풀이되므로 창은 한 번씩만 계산한다
        double[][] table = new double[Math.min(up, n)][];
        for (int i = 0; i < n; i++) {
            long at = (long) i * down;
            int whole = (int) (at / up), phase = (int) (at % up), k = i % up;
            double[] h = table[k];
            if (h == null) {
                h = table[k] = new double[2 * half + 2];
                double norm = 0;
                for (int j = 0; j < h.length; j++) {
                    double t = (double) phase / up + half - j;
                    if (Math.abs(t) > half) continue;
                    double w = 0.5 + 0.5 * Math.cos(Math.PI * t / half), u = Math.PI * t * cut;
                    norm += h[j] = (Math.abs(u) < 1e-9 ? 1 : Math.sin(u) / u) * w * w;
                }
                for (int j = 0; j < h.length; j++) h[j] /= norm;
            }
            double sum = 0;
            int first = whole - half;
            for (int j = Math.max(0, -first), e = Math.min(h.length, x.length - first); j < e; j++) sum += x[first + j] * h[j];
            y[i] = (float) sum;
        }
        return y;
    }

    private static int gcd(int a, int b) {
        return b == 0 ? a : gcd(b, a % b);
    }

    public static double rms(float[] x) {
        double s = 0;
        for (float v : x) s += v * v;
        return x.length == 0 ? 0 : Math.sqrt(s / x.length);
    }

    public static double peak(float[] x) {
        double p = 0;
        for (float v : x) p = Math.max(p, Math.abs(v));
        return p;
    }

    /** 소리가 있는 구간만의 음량. 앞뒤 무음 길이에 흔들리지 않는다. */
    public static double activeRms(float[] x, int rate) {
        int f = Math.max(1, rate / 50), k = x.length / f;
        if (k == 0) return rms(x);
        double[] e = new double[k];
        double max = 0;
        for (int i = 0; i < k; i++) {
            double s = 0;
            for (int j = 0; j < f; j++) s += x[i * f + j] * x[i * f + j];
            e[i] = s / f;
            max = Math.max(max, e[i]);
        }
        double sum = 0;
        int c = 0;
        for (double v : e) if (v > max * 0.01) { sum += v; c++; }
        return c == 0 ? 0 : Math.sqrt(sum / c);
    }

    /** 앞뒤 무음을 잘라 낸다. keep초는 남긴다. */
    public static float[] trimSilence(float[] x, int rate, double keep) {
        int f = Math.max(1, rate / 100), k = x.length / f;
        if (k < 3) return x.clone();
        double[] e = new double[k];
        double max = 0;
        for (int i = 0; i < k; i++) {
            double s = 0;
            for (int j = 0; j < f; j++) s += x[i * f + j] * x[i * f + j];
            e[i] = Math.sqrt(s / f);
            max = Math.max(max, e[i]);
        }
        if (max <= 0) return x.clone();
        double th = max * 0.02;
        int a = 0, b = k - 1;
        while (a < k && e[a] < th) a++;
        while (b > a && e[b] < th) b--;
        int pad = (int) (keep * rate);
        int from = Math.max(0, a * f - pad), to = Math.min(x.length, (b + 1) * f + pad);
        return java.util.Arrays.copyOfRange(x, from, to);
    }

    /** 목표 음량에 맞춘다. 소리가 찌그러지지 않게 최고점은 0.97로 제한한다. */
    public static void matchLoudness(float[] x, int rate, double targetRms) {
        double r = activeRms(x, rate), p = peak(x);
        if (r <= 1e-6 || p <= 0) return;
        float g = (float) Math.min(targetRms / r, 0.97 / p);
        for (int i = 0; i < x.length; i++) x[i] *= g;
    }

    /** 음높이는 그대로 두고 speed배 빠르게(1보다 크면 짧아짐) 만든다. WSOLA 방식. */
    public static float[] stretch(float[] x, int rate, double speed) {
        int win = Math.max(64, rate * 30 / 1000) & ~1, hop = win / 2, seek = Math.max(8, rate * 10 / 1000);
        if (Math.abs(speed - 1) < 0.005 || x.length < win * 2) return x.clone();
        int n = Math.max(1, (int) Math.round(x.length / speed));
        float[] y = new float[n + win * 2], w = new float[n + win * 2];
        float[] hann = new float[win];
        for (int i = 0; i < win; i++) hann[i] = (float) (0.5 - 0.5 * Math.cos(2 * Math.PI * (i + 0.5) / win));
        int prev = 0;
        for (int out = 0; out < n; out += hop) {
            int want = (int) Math.round(out * speed), best = want;
            if (out > 0) {
                int ref = prev + hop;
                double top = -1e18;
                for (int d = -seek; d <= seek; d++) {
                    int s = want + d;
                    if (s < 0 || s + win > x.length || ref + win > x.length) continue;
                    double c = 0, e = 1e-9;
                    for (int i = 0; i < win; i += 2) {
                        c += x[ref + i] * x[s + i];
                        e += x[s + i] * x[s + i];
                    }
                    c = c / Math.sqrt(e);
                    if (c > top) { top = c; best = s; }
                }
            }
            for (int i = 0; i < win; i++) {
                float v = best + i >= 0 && best + i < x.length ? x[best + i] : 0;
                y[out + i] += v * hann[i];
                w[out + i] += hann[i];
            }
            prev = best;
        }
        float[] r = new float[n];
        for (int i = 0; i < n; i++) r[i] = w[i] > 0.05f ? y[i] / w[i] : y[i];
        return r;
    }

    public static final class Fit {
        public final float[] samples;
        /** 실제로 적용한 속도. 1이면 그대로. */
        public final double speed;
        /** 최대 속도로도 다 들어가지 않아 끝이 잘렸다. */
        public final boolean cut;

        Fit(float[] s, double speed, boolean cut) {
            this.samples = s;
            this.speed = speed;
            this.cut = cut;
        }
    }

    /** 정확히 target 샘플로 맞춘다. 길면 maxSpeed까지 빠르게 하고, 짧으면 뒤에 무음을 채운다. */
    public static Fit fitLength(float[] x, int rate, int target, double maxSpeed) {
        double speed = 1;
        float[] y = x;
        if (x.length > target) {
            speed = Math.min(maxSpeed, x.length / (double) Math.max(1, target));
            y = stretch(x, rate, speed);
        }
        boolean cut = y.length > target + Math.max(2, rate / 50);
        float[] r = java.util.Arrays.copyOf(y, target);
        if (y.length > target) {
            int fade = Math.min(target, rate / 100);
            for (int i = 0; i < fade; i++) r[target - 1 - i] *= (float) i / fade;
        }
        return new Fit(r, speed, cut);
    }

    /** 압축이 풀리지 않은 데이터처럼, 말소리가 아니라 꽉 찬 백색잡음이면 true. */
    public static boolean looksLikeNoise(float[] x) {
        if (x.length < 200) return false;
        int n = x.length - 16;
        double mean = 0;
        for (int i = 16; i < x.length; i++) mean += x[i];
        mean /= n;
        double e = 0, c = 0;
        for (int i = 16; i < x.length; i++) {
            double v = x[i] - mean;
            e += v * v;
            if (i > 16) c += v * (x[i - 1] - mean);
        }
        return e > 0 && rms(x) > 0.45 && Math.abs(c / e) < 0.35;
    }
}
