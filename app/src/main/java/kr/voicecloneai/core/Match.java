package kr.voicecloneai.core;

import java.io.IOException;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Comparator;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** 다른 곳에서 만든 소리 파일을 대사와 짝짓는다. */
public final class Match {
    private static final Pattern NUMBER = Pattern.compile("\\d+");

    private Match() {}

    /** 사람이 보는 차례: 2.mp3가 10.mp3보다 앞이다. */
    public static final Comparator<String> NATURAL = (a, b) -> {
        Matcher x = Pattern.compile("\\d+|\\D+").matcher(a.toLowerCase()), y = Pattern.compile("\\d+|\\D+").matcher(b.toLowerCase());
        while (true) {
            boolean p = x.find(), q = y.find();
            if (!p || !q) return p ? 1 : q ? -1 : a.compareTo(b);
            String s = x.group(), t = y.group();
            int c;
            if (Character.isDigit(s.charAt(0)) && Character.isDigit(t.charAt(0))) c = new java.math.BigInteger(s).compareTo(new java.math.BigInteger(t));
            else c = s.compareTo(t);
            if (c != 0) return c;
        }
    };

    /** 이름에 대사 번호가 들어 있으면 그 대사 파일 이름(70003.wav). 없으면 null. */
    public static String byNumber(String name, Collection<String> files) {
        Matcher m = NUMBER.matcher(name);
        while (m.find()) if (m.group().length() >= 5 && files.contains(m.group() + ".wav")) return m.group() + ".wav";
        return null;
    }

    /**
     * 여러 대사를 이어 읽은 소리를 대사마다 자른다. 쉬는 곳 가운데, 글 길이에 어울리고 오래 쉰 곳을 고른다.
     * 돌려주는 값은 대사마다 시작과 끝.
     */
    public static List<int[]> split(float[] x, int rate, List<String> texts) throws IOException {
        int n = texts.size(), hop = Math.max(1, rate / 100), frames = x.length / hop;
        double[] e = new double[frames];
        double loud = Dsp.activeRms(x, rate);
        for (int i = 0; i < frames; i++) {
            double s = 0;
            for (int k = i * hop; k < (i + 1) * hop; k++) s += x[k] * x[k];
            e[i] = Math.sqrt(s / hop);
        }
        double quiet = loud * 0.04;
        int first = 0, last = frames - 1;
        while (first < frames && e[first] < quiet) first++;
        while (last > first && e[last] < quiet) last--;
        if (first >= last) throw new IOException("말소리가 없습니다");
        List<int[]> gap = new ArrayList<>();   // 쉬는 곳의 시작과 끝
        gap.add(new int[]{0, first});
        for (int i = first; i <= last; i++) {
            if (e[i] >= quiet) continue;
            int j = i;
            while (j <= last && e[j] < quiet) j++;
            if (j - i >= 12) gap.add(new int[]{i, j});
            i = j;
        }
        gap.add(new int[]{last + 1, frames});
        int g = gap.size();
        if (g - 1 < n) throw new IOException("대사 사이에 쉬는 곳이 모자라 " + n + "줄로 나눌 수 없습니다. 한 줄씩 따로 만들어 주세요");
        double[] want = new double[n];
        double sum = 0;
        for (int i = 0; i < n; i++) sum += want[i] = 2 + Say.letters(texts.get(i));
        double[][] cost = new double[n + 1][g];
        int[][] from = new int[n + 1][g];
        for (double[] c : cost) java.util.Arrays.fill(c, Double.MAX_VALUE);
        cost[0][0] = 0;
        for (int k = 1; k <= n; k++) for (int b = k; b < g; b++) {
            if (k == n && b != g - 1) continue;
            for (int a = k - 1; a < b; a++) {
                if (cost[k - 1][a] == Double.MAX_VALUE) continue;
                double len = gap.get(b)[0] - gap.get(a)[1], exp = want[k - 1] / sum * (last - first), off = Math.log((len + 20) / (exp + 20));
                double c = cost[k - 1][a] + off * off * 12 - (b < g - 1 ? Math.min(1.5, (gap.get(b)[1] - gap.get(b)[0]) / 100.0) * 2 : 0);
                if (c < cost[k][b]) {
                    cost[k][b] = c;
                    from[k][b] = a;
                }
            }
        }
        List<int[]> o = new ArrayList<>();
        for (int k = n, b = g - 1; k > 0; b = from[k--][b]) {
            int a = from[k][b];
            int s = Math.max(gap.get(a)[0], gap.get(a)[1] - 5), t = Math.min(gap.get(b)[1], gap.get(b)[0] + 8);
            o.add(0, new int[]{s * hop, Math.min(x.length, t * hop)});
        }
        return o;
    }
}
