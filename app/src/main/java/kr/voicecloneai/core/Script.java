package kr.voicecloneai.core;

import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.Charset;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** 일괄 더빙 대본: 파일명, 한국어 대사, 목소리(생략 가능). 탭 또는 쉼표로 나눈다. */
public final class Script {
    public static final class Line {
        public final String file, text, voice, mood;

        public Line(String file, String text, String voice, String mood) {
            this.file = file;
            this.text = text;
            this.voice = voice;
            this.mood = mood;
        }
    }

    public final Map<String, Line> lines = new LinkedHashMap<>();
    public final List<String> problems = new ArrayList<>();

    /** ZIP 안의 경로와 대본의 파일명을 비교할 때 쓰는 형태. */
    public static String key(String name) {
        String s = name.trim().replace('\\', '/').toLowerCase(Locale.ROOT);
        while (s.startsWith("./")) s = s.substring(2);
        return s;
    }

    static String decode(byte[] b) {
        int skip = b.length >= 3 && (b[0] & 0xff) == 0xEF && (b[1] & 0xff) == 0xBB && (b[2] & 0xff) == 0xBF ? 3 : 0;
        if (b.length >= 2 && (b[0] & 0xff) == 0xFF && (b[1] & 0xff) == 0xFE)
            return new String(b, 2, b.length - 2, StandardCharsets.UTF_16LE);
        try {
            return StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT)
                    .onUnmappableCharacter(CodingErrorAction.REPORT)
                    .decode(ByteBuffer.wrap(b, skip, b.length - skip)).toString();
        } catch (CharacterCodingException e) {
            Charset cs;
            try {
                cs = Charset.forName("x-windows-949");
            } catch (Exception x) {
                cs = Charset.forName("EUC-KR");
            }
            return new String(b, cs);
        }
    }

    public static Script parse(byte[] bytes) {
        Script s = new Script();
        List<List<String>> rows = rows(decode(bytes));
        int at = -1;
        for (int i = 0; i < rows.size(); i++) {
            List<String> r = rows.get(i);
            String file = r.get(0).trim();
            if (file.isEmpty() || file.startsWith("#")) continue;
            if (i == 0 && file.equals("파일명")) {
                for (int k = 0; k < r.size(); k++) if (r.get(k).trim().equals("감정")) at = k;
                continue;
            }
            String text = r.size() > 1 ? r.get(1).trim() : "";
            String voice = r.size() > 2 ? r.get(2).trim() : "";
            if (text.isEmpty()) continue;
            if (s.lines.put(key(file), new Line(file, text, voice, at > 0 && at < r.size() ? r.get(at).trim() : "")) != null)
                s.problems.add((i + 1) + "번째 줄: " + file + "이(가) 두 번 나와서 뒤의 것을 씁니다");
        }
        return s;
    }

    /** 이름이 전부 같거나, 폴더 없이 적은 이름이 같으면 찾는다. */
    public Line find(String entry) {
        String k = key(entry);
        Line l = lines.get(k);
        if (l == null) l = lines.get(k.substring(k.lastIndexOf('/') + 1));
        return l;
    }

    static List<List<String>> rows(String t) {
        String first = t.split("\r?\n", 2)[0];
        char sep = first.indexOf('\t') >= 0 || t.indexOf('\t') >= 0 ? '\t' : ',';
        List<List<String>> out = new ArrayList<>();
        List<String> row = new ArrayList<>();
        StringBuilder f = new StringBuilder();
        boolean q = false;
        for (int i = 0; i <= t.length(); i++) {
            char c = i < t.length() ? t.charAt(i) : '\n';
            if (q && i < t.length()) {
                if (c == '"') {
                    if (i + 1 < t.length() && t.charAt(i + 1) == '"') { f.append('"'); i++; }
                    else q = false;
                } else f.append(c == '\n' || c == '\r' ? ' ' : c);
            } else if (c == '"' && f.length() == 0) q = true;
            else if (c == sep) { row.add(f.toString()); f.setLength(0); }
            else if (c == '\n') {
                row.add(f.toString());
                f.setLength(0);
                q = false;
                if (row.size() > 1 || !row.get(0).trim().isEmpty()) out.add(row);
                row = new ArrayList<>();
            } else if (c != '\r') f.append(c);
        }
        return out;
    }
}
