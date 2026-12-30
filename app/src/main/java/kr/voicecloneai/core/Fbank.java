package kr.voicecloneai.core;

/** 화자 비교 모델(WeSpeaker)에 넣는 80채널 로그 멜 특징. 16kHz, 25ms 창, 10ms 간격, 시간 평균 제거. */
public final class Fbank {
    public static final int RATE = 16000, MEL = 80;
    private static final int N = 512, WIN = 400, HOP = 160;
    private static final double[][] FILTER = new double[MEL][N / 2];
    private static final double[] WINDOW = new double[WIN];

    static {
        for (int i = 0; i < WIN; i++) WINDOW[i] = Math.pow(0.5 - 0.5 * Math.cos(2 * Math.PI * i / (WIN - 1)), 0.85);
        double lo = Math.log1p(20 / 700.0), step = (Math.log1p(8000 / 700.0) - lo) / (MEL + 1);
        for (int k = 0; k < N / 2; k++) {
            double m = (Math.log1p(k * (double) RATE / N / 700) - lo) / step;
            for (int b = 0; b < MEL; b++) FILTER[b][k] = Math.max(0, 1 - Math.abs(m - (b + 1)));
        }
    }

    private Fbank() {}

    public static int frames(int samples) {
        return samples < WIN ? 0 : 1 + (samples - WIN) / HOP;
    }

    /** [frames][80]을 한 줄로 편 것. */
    public static float[] compute(float[] x) {
        int n = frames(x.length);
        float[] f = new float[n * MEL];
        double[] re = new double[N], im = new double[N], sum = new double[MEL];
        for (int t = 0; t < n; t++) {
            java.util.Arrays.fill(re, 0);
            java.util.Arrays.fill(im, 0);
            double mean = 0;
            for (int i = 0; i < WIN; i++) mean += x[t * HOP + i];
            mean /= WIN;
            double prev = x[t * HOP] - mean;
            for (int i = 0; i < WIN; i++) {
                double v = x[t * HOP + i] - mean;
                re[i] = 32768 * (v - 0.97 * prev) * WINDOW[i];
                prev = v;
            }
            fft(re, im);
            for (int b = 0; b < MEL; b++) {
                double e = 0;
                for (int k = 0; k < N / 2; k++) if (FILTER[b][k] > 0) e += FILTER[b][k] * (re[k] * re[k] + im[k] * im[k]);
                float v = (float) Math.log(Math.max(1.19209e-7, e));
                f[t * MEL + b] = v;
                sum[b] += v;
            }
        }
        for (int i = 0; i < f.length; i++) f[i] -= (float) (sum[i % MEL] / n);
        return f;
    }

    private static void fft(double[] re, double[] im) {
        for (int i = 1, j = 0; i < N; i++) {
            int bit = N >> 1;
            for (; (j & bit) != 0; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) {
                double t = re[i];
                re[i] = re[j];
                re[j] = t;
            }
        }
        for (int len = 2; len <= N; len <<= 1) {
            for (int k = 0; k < len / 2; k++) {
                double a = -2 * Math.PI * k / len, c = Math.cos(a), s = Math.sin(a);
                for (int i = k; i < N; i += len) {
                    int j = i + len / 2;
                    double u = re[j] * c - im[j] * s, v = re[j] * s + im[j] * c;
                    re[j] = re[i] - u;
                    im[j] = im[i] - v;
                    re[i] += u;
                    im[i] += v;
                }
            }
        }
    }
}
