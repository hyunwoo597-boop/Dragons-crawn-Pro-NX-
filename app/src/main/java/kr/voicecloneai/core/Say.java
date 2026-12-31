package kr.voicecloneai.core;

import java.text.Normalizer;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** Chatterbox에 넣을 한국어 글을 다듬는다. */
public final class Say {
    /** 한 번에 만드는 글자 수. 길면 말이 흐트러지고 메모리도 많이 쓴다. */
    static final int MOST = 60;

    private Say() {}

    /** 이 모델은 한글을 자모로 풀어 읽는다. 가나로 적은 일본어도 읽을 수 있다. */
    public static String korean(String s) {
        return (Phrases.isJapanese(s) ? "[ja]" : "[ko]") + Normalizer.normalize(s.toLowerCase(Locale.ROOT), Normalizer.Form.NFKD);
    }

    /** 소리를 max초보다 짧은 조각으로 나눌 자리. 가장 조용한 곳에서 자른다. */
    public static List<int[]> chunks(float[] x, int rate, double max) {
        List<int[]> o = new ArrayList<>();
        int at = 0, most = (int) (max * rate), win = rate / 20;
        while (x.length - at > most) {
            int best = at + most;
            double low = Double.MAX_VALUE;
            for (int i = at + most / 2; i + win <= at + most; i += win / 2) {
                double s = 0;
                for (int k = i; k < i + win; k++) s += x[k] * x[k];
                if (s < low) {
                    low = s;
                    best = i + win / 2;
                }
            }
            o.add(new int[]{at, best});
            at = best;
        }
        o.add(new int[]{at, x.length});
        return o;
    }

    private static final String[] ONE = {"", "한", "두", "세", "네", "다섯", "여섯", "일곱", "여덟", "아홉"}, TEN = {"", "열", "스물", "서른", "마흔", "쉰", "예순", "일흔", "여든", "아흔"},
            SINO = {"", "일", "이", "삼", "사", "오", "육", "칠", "팔", "구"};

    /** 숫자를 읽는 대로 적는다. 3개 → 세 개, 70세 → 칠십 세. */
    public static String numbers(String s) {
        java.util.regex.Matcher m = java.util.regex.Pattern.compile("(\\d+)\\s*(개|명|번|마리|권|가지|시간|살|곳|배|차례|사람)?").matcher(s);
        StringBuffer b = new StringBuffer();
        while (m.find()) {
            String d = m.group(1), u = m.group(2);
            if (d.length() > 4) continue;
            int n = Integer.parseInt(d);
            String r;
            if (u != null && n > 0 && n < 100) r = (n == 20 ? "스무" : TEN[n / 10] + ONE[n % 10]) + " " + u;
            else {
                r = n == 0 ? "영" : "";
                String[] place = {"천", "백", "십", ""};
                for (int i = 0, k = 1000; i < 4; i++, k /= 10) {
                    int x = n / k % 10;
                    if (x > 0) r += (x == 1 && i < 3 ? "" : SINO[x]) + place[i];
                }
                r += u != null ? " " + u : m.end() < s.length() && Character.isLetter(s.charAt(m.end())) ? " " : "";
            }
            m.appendReplacement(b, java.util.regex.Matcher.quoteReplacement(r));
        }
        return m.appendTail(b).toString();
    }

    public static int letters(String s) {
        int n = 0;
        for (int i = 0; i < s.length(); i++) if (Character.isLetterOrDigit(s.charAt(i))) n++;
        return n;
    }

    /** 문장이 끝나는 곳에서 나눈다. 한 문장이 너무 길면 쉼표나 띄어쓰기에서 나눈다. */
    public static List<String> pieces(String text) {
        List<String> o = new ArrayList<>();
        StringBuilder now = new StringBuilder();
        for (String s : text.trim().replaceAll("[\\s\\u00a0]+", " ").split("(?<=[.!?…。])(?=\\s)")) {
            for (String p : cut(s.trim())) {
                if (letters(p) == 0) {   // 부호만 남으면 앞말에 붙인다
                    if (now.length() > 0) now.append(p);
                    continue;
                }
                if (now.length() > 0 && letters(now.toString()) + letters(p) > MOST) {
                    o.add(now.toString());
                    now.setLength(0);
                }
                if (now.length() > 0) now.append(' ');
                now.append(p);
            }
        }
        if (now.length() > 0) o.add(now.toString());
        return o;
    }

    private static List<String> cut(String s) {
        List<String> o = new ArrayList<>();
        while (letters(s) > MOST * 3 / 2) {
            int n = 0, comma = -1, space = -1, i = 0;
            for (; i < s.length() && n < MOST; i++) {
                char c = s.charAt(i);
                if (Character.isLetterOrDigit(c)) n++;
                if (c == ',' && n > MOST / 4) comma = i + 1;
                if (c == ' ' && n > MOST / 4) space = i;
            }
            int at = comma > 0 ? comma : space > 0 ? space : i;
            o.add(s.substring(0, at).trim());
            s = s.substring(at).trim();
        }
        o.add(s);
        return o;
    }
}
