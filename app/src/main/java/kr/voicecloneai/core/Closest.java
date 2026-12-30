package kr.voicecloneai.core;

/** 같은 문장을 여러 번 만들어 원본 목소리와 가장 닮은 것을 고른다. 말이 뭉개진 것은 닮았어도 밀어낸다. */
public final class Closest {
    public interface Maker {
        /** 취소하면 null. */
        float[] speak(double strength, long seed) throws Exception;

        /** 원본과 닮은 정도. 잴 수 없으면 NaN. */
        double like(float[] pcm) throws Exception;

        /** 문장과 다르게 들리는 정도(0~1). 잴 수 없으면 0. */
        double miss(float[] pcm) throws Exception;

        void at(int i, int n, double best);

        boolean cancelled();
    }

    public static final class Take {
        public float[] pcm;
        public double like = Double.NaN, value = Double.NEGATIVE_INFINITY, strength, first = Double.NaN;
        public int tried;
    }

    private Closest() {}

    /** strengths의 길이만큼 만들어 본다. 좋은 점수가 target을 넘으면 거기서 멈춘다. 하나도 못 만들고 취소하면 null. */
    public static Take find(Maker m, double[] strengths, long seed, double target) throws Exception {
        Take best = new Take();
        for (int i = 0; i < strengths.length; i++) {
            if (m.cancelled()) break;
            m.at(i, strengths.length, best.like);
            float[] pcm;
            double like;
            try {
                pcm = m.speak(strengths[i], seed + i);
                if (pcm == null) break;
                like = m.like(pcm);
            } catch (Exception e) {
                if (best.pcm != null) continue;   // 앞에서 만든 것이 있으면 그것을 쓴다
                if (i == strengths.length - 1) throw e;
                continue;
            }
            best.tried++;
            if (best.tried == 1) best.first = like;
            if (Double.isNaN(like)) {   // 너무 짧아 비교할 수 없으면 첫 번째를 쓴다
                if (best.pcm == null) { best.pcm = pcm; best.strength = strengths[i]; }
                break;
            }
            if (best.pcm != null && like <= best.value) continue;   // 들어 볼 필요도 없다
            double value = strengths.length == 1 ? like : like - 0.5 * Math.max(0, m.miss(pcm) - 0.10);
            if (best.pcm != null && value <= best.value) continue;
            best.pcm = pcm;
            best.like = like;
            best.value = value;
            best.strength = strengths[i];
            if (value >= target) break;
        }
        return best.pcm == null ? null : best;
    }

    /** 한글만 자모로 풀어 견준다. 숫자나 외국어처럼 적는 법이 여럿인 것은 빼고 본다. */
    public static double miss(String want, String heard) {
        int[] a = jamo(want), b = jamo(heard);
        if (a.length < 4) return 0;
        int[] p = new int[b.length + 1], q = new int[b.length + 1];
        for (int j = 0; j <= b.length; j++) p[j] = j;
        for (int i = 1; i <= a.length; i++) {
            q[0] = i;
            for (int j = 1; j <= b.length; j++)
                q[j] = Math.min(Math.min(q[j - 1], p[j]) + 1, p[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1));
            int[] t = p; p = q; q = t;
        }
        return Math.min(1, p[b.length] / (double) a.length);
    }

    private static int[] jamo(String s) {
        int[] o = new int[s.length() * 3];
        int n = 0;
        for (int i = 0; i < s.length(); i++) {
            int c = s.charAt(i) - 0xAC00;
            if (c < 0 || c > 11171) continue;
            o[n++] = c / 588;
            o[n++] = 100 + c % 588 / 28;
            if (c % 28 != 0) o[n++] = 200 + c % 28;
        }
        return java.util.Arrays.copyOf(o, n);
    }
}
