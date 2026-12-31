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
