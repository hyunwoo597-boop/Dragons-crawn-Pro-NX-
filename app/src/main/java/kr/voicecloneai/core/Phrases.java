package kr.voicecloneai.core;

import java.util.ArrayList;
import java.util.List;

/** 녹음에서 말소리 덩어리를 찾고, 목소리를 만들기 좋은 5~9초 구간을 쉼에 맞춰 고른다. */
public final class Phrases {
    public static final class Range {
        public final double from, to;

        public Range(double from, double to) {
            this.from = from;
            this.to = to;
        }

        public double seconds() {
            return to - from;
        }
    }

    private Phrases() {}

    /** minGap초 이상 조용하면 나눈다. */
    static List<Range> find(float[] x, int rate, double minGap) {
        int f = Math.max(1, rate / 100), n = x.length / f;
        double[] e = new double[n], s;
        for (int i = 0; i < n; i++) {
            double v = 0;
            for (int k = i * f; k < (i + 1) * f; k++) v += x[k] * x[k];
            e[i] = 10 * Math.log10(v / f + 1e-9);
        }
        List<Range> out = new ArrayList<>();
        if (n == 0) return out;
        s = e.clone();
        java.util.Arrays.sort(s);
        double loud = s[(int) (0.95 * (n - 1))], quiet = s[(int) (0.05 * (n - 1))];
        if (loud < -60) return out;
        double level = Math.max(loud - 30, Math.min(quiet + 8, loud - 15));
        int gap = (int) Math.round(minGap * 100), start = -1, last = -1;
        for (int i = 0; i < n; i++) {
            if (e[i] <= level) continue;
            if (start >= 0 && i - last > gap) {
                if (last - start >= 12) out.add(new Range(start * 0.01, (last + 1) * 0.01));
                start = -1;
            }
            if (start < 0) start = i;
            last = i;
        }
        if (start >= 0 && last - start >= 12) out.add(new Range(start * 0.01, (last + 1) * 0.01));
        return out;
    }

    /** 좋은 순서로 최대 6개. 말소리를 못 찾으면 처음부터 8초. */
    public static List<Range> candidates(float[] x, int rate) {
        double all = x.length / (double) rate;
        List<Range> p = new ArrayList<>();
        for (double g : new double[]{0.30, 0.18, 0.10, 0.06}) {
            p = find(x, rate, g);
            boolean fine = true;
            for (Range r : p) fine &= r.seconds() <= 9.5;
            if (fine) break;
        }
        List<Range> c = new ArrayList<>();
        List<Double> score = new ArrayList<>();
        for (int i = 0; i < p.size(); i++) {
            double speech = 0, worst = 0;
            for (int j = i; j < p.size(); j++) {
                speech += p.get(j).seconds();
                if (j > i) worst = Math.max(worst, p.get(j).from - p.get(j - 1).to);
                double d = p.get(j).to - p.get(i).from;
                if (d > 14 || worst > 1.5) break;
                double q = -Math.max(0, 5 - d) * 2 - Math.max(0, d - 9) * 2 - Math.abs(d - 7) * 0.1 - worst * 1.5 + speech / d;
                double a = i == 0 ? 0 : (p.get(i - 1).to + p.get(i).from) / 2;
                double b = j == p.size() - 1 ? all : (p.get(j).to + p.get(j + 1).from) / 2;
                c.add(new Range(Math.max(a, p.get(i).from - 0.1), Math.min(b, p.get(j).to + 0.2)));
                score.add(q);
            }
        }
        List<Range> out = new ArrayList<>();
        while (out.size() < 6 && !c.isEmpty()) {
            int best = 0;
            for (int i = 1; i < c.size(); i++) if (score.get(i) > score.get(best)) best = i;
            Range r = c.remove(best);
            score.remove(best);
            boolean same = false;
            for (Range o : out) {
                double over = Math.min(o.to, r.to) - Math.max(o.from, r.from);
                same |= over > 0.5 * Math.min(o.seconds(), r.seconds());
            }
            if (!same && (out.isEmpty() || r.seconds() >= 3)) out.add(r);
        }
        if (out.isEmpty()) out.add(new Range(0, Math.min(all, 8)));
        return out;
    }

    /** 적은 글이 소리에 비해 너무 짧으면 true. 천천히 읽는 대사는 걸리지 않게 넉넉히 잡았다. */
    public static boolean tooLittleText(String text, float[] x, int rate, boolean korean) {
        double speech = 0;
        for (Range r : find(x, rate, 0.30)) speech += r.seconds();
        int n = 0;
        for (int i = 0; i < text.length(); i++) if (Character.isLetterOrDigit(text.charAt(i))) n++;
        return speech > 2 && n < speech * (korean ? 1.8 : 4.5);
    }

    /** 가나가 있거나, 한글 없이 한자만 있으면 일본어로 본다. */
    public static boolean isJapanese(String s) {
        boolean han = false;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c >= 0x3041 && c <= 0x3096 || c >= 0x30A1 && c <= 0x30FA) return true;
            han |= c >= 0x4E00 && c <= 0x9FFF;
        }
        return han && !hasHangul(s);
    }

    public static boolean hasHangul(String s) {
        for (int i = 0; i < s.length(); i++) if (s.charAt(i) >= 0xAC00 && s.charAt(i) <= 0xD7A3) return true;
        return false;
    }
}
