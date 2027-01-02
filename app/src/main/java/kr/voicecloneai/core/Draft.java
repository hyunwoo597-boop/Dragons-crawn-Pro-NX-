package kr.voicecloneai.core;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** 고칠 수 있는 더빙 대본. ZIP마다 하나씩 저장해 두고, 받아쓰기와 번역이 빈칸을 채운다. */
public final class Draft {
    public static final String SILENT = "말소리 없음", NOISE = "잡음처럼 보임", BROKEN = "읽지 못함: ";

    public static final class Item {
        public final String file;
        public String ko = "", voice = "", en = "", note = "";
        /** 감정과 세기(‘분노 강하게’). 비어 있으면 앱이 글을 보고 고른다. */
        public String mood = "";
        public double seconds;

        Item(String file) {
            this.file = file;
        }

        /** 아직 듣지 않은 줄. 한국어를 직접 적은 줄은 들을 필요가 없다. */
        public boolean toHear() {
            return en.isEmpty() && ko.isEmpty() && note.isEmpty();
        }

        public boolean toTranslate() {
            return ko.isEmpty() && !en.isEmpty();
        }

        /** 원본 길이에 넣기에는 글자가 너무 많은지. 빨리 말해도 1초에 9글자쯤이다. */
        public boolean tooLong() {
            int n = 0;
            for (int i = 0; i < ko.length(); i++) if (ko.charAt(i) >= 0xAC00 && ko.charAt(i) <= 0xD7A3) n++;
            return seconds > 0 && n > 3 && n / seconds > 9;
        }
    }

    public final List<Item> items = new ArrayList<>();
    private final File store;

    private Draft(File store) {
        this.store = store;
    }

    /** ZIP의 대본을 연다. 전에 만들던 것이 있으면 이어서 쓴다. */
    public static Draft open(File zip, File dir) throws IOException {
        try (ZipFile z = Batch.open(zip)) {
            StringBuilder id = new StringBuilder();
            List<ZipEntry> wavs = new ArrayList<>();
            for (ZipEntry e : Batch.entries(z)) {
                if (!Batch.isWav(e.getName())) continue;
                wavs.add(e);
                id.append(e.getName()).append('\t').append(e.getCrc()).append('\n');
            }
            if (wavs.isEmpty()) throw new IOException("ZIP 안에 WAV 파일이 없습니다");
            if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("대본 폴더를 만들지 못했습니다");
            Draft d = new Draft(new File(dir, Batch.hash(id) + ".tsv"));
            for (ZipEntry e : wavs) d.items.add(new Item(e.getName()));
            if (d.store.isFile()) d.fill(Batch.load(d.store));
            for (int i = 0; i < wavs.size(); i++) {
                Item t = d.items.get(i);
                if (t.seconds > 0 || t.note.startsWith(BROKEN)) continue;
                try {
                    Wav w = Batch.wav(z, wavs.get(i));
                    t.seconds = w.seconds();
                    if (t.note.isEmpty() && t.en.isEmpty() && Dsp.looksLikeNoise(w.mono)) t.note = NOISE;
                } catch (IOException x) {
                    t.note = BROKEN + x.getMessage();
                }
            }
            d.save();
            return d;
        }
    }

    private static int column(List<String> head, String name, int other) {
        for (int i = 0; i < head.size(); i++) if (head.get(i).trim().replace("\uFEFF", "").startsWith(name)) return i;
        return other;
    }

    /** 대본 파일의 내용을 옮겨 담는다. 채운 줄 수를 돌려준다. 파일의 빈칸은 원래 내용을 지우지 않는다. */
    public int fill(byte[] tsv) {
        List<List<String>> rows = Script.rows(Script.decode(tsv));
        java.util.Map<String, Item> by = new java.util.HashMap<>();
        Set<String> twice = new HashSet<>();
        for (Item t : items) {
            String k = Script.key(t.file), base = k.substring(k.lastIndexOf('/') + 1);
            by.put(k, t);
            if (!base.equals(k) && by.putIfAbsent(base, t) != null) twice.add(base);
        }
        int file = 0, ko = 1, voice = 2, len = -1, en = -1, note = -1, mood = -1, n = 0;
        for (List<String> r : rows) {
            if (column(r.subList(0, 1), "파일명", -1) == 0) {
                ko = column(r, "한국어", 1);
                voice = column(r, "목소리", 2);
                len = column(r, "길이", -1);
                en = column(r, "원문", -1);
                note = column(r, "참고", -1);
                mood = column(r, "감정", -1);
                continue;
            }
            String k = Script.key(r.get(file));
            Item t = twice.contains(k) ? null : by.get(k);
            if (t == null) continue;
            n++;
            t.ko = pick(r, ko, t.ko);
            t.voice = pick(r, voice, t.voice);
            t.en = pick(r, en, t.en);
            Mood.Pick p = Mood.of(pick(r, mood, t.mood));
            t.mood = p == null ? "" : p.toString();
            String m = pick(r, note, t.note);
            // 예전 판의 빈 대본에 있던 안내 글은 상태로 읽지 않는다
            if (m.equals(SILENT) || m.startsWith(NOISE) || m.startsWith(BROKEN)) t.note = m.startsWith(NOISE) ? NOISE : m;
            try {
                if (len >= 0) t.seconds = Double.parseDouble(pick(r, len, "0"));
            } catch (NumberFormatException ignored) {
                // 길이는 다시 재면 된다
            }
        }
        return n;
    }

    private static String pick(List<String> r, int i, String other) {
        String s = i >= 0 && i < r.size() ? r.get(i).trim() : "";
        return s.isEmpty() ? other : s;
    }

    private static String cell(String s) {
        String t = s.replaceAll("[\\t\\r\\n]+", " ").trim();
        return t.startsWith("\"") ? "\"" + t.replace("\"", "\"\"") + "\"" : t;
    }

    /** 엑셀에서도 열리는 표. */
    public byte[] toTsv() {
        StringBuilder b = new StringBuilder("\uFEFF파일명\t한국어 대사\t목소리\t길이(초)\t원문\t참고\t감정\r\n");
        for (Item t : items)
            b.append(cell(t.file)).append('\t').append(cell(t.ko)).append('\t').append(cell(t.voice)).append('\t')
                    .append(t.seconds > 0 ? String.format(Locale.ROOT, "%.2f", t.seconds) : "").append('\t').append(cell(t.en))
                    .append('\t').append(cell(t.note)).append('\t').append(t.mood).append("\r\n");
        return b.toString().getBytes(StandardCharsets.UTF_8);
    }

    public synchronized void save() throws IOException {
        Batch.save(store, toTsv());
    }

    private static final Set<String> GHOSTS = new HashSet<>(Arrays.asList("thank you", "thanks", "you", "bye", "thanks for watching",
            "thank you for watching", "thank you very much", "please subscribe", "so", "okay", "oh", "the end",
            "ご視聴ありがとうございました", "ありがとうございました", "ご視聴ありがとうございます", "おやすみなさい", "チャンネル登録お願いします", "次回予告", "はい", "ん"));
    /** 기합, 비명, 웃음. 말이 아니므로 원본 연기를 살린다. */
    private static final String SHOUT = "(は+っ*|あ+っ*|う+っ*わ*あ*っ*|く+っ*|ぐ+う*っ*|ぐ+あ*っ*|ふ+っ*ん*|へ+っ*|え+い*っ*|や+あ*っ*|た+あ*っ*|と+う*っ*|お+っ*|ん+|ひ+っ*|きゃ+あ*っ*|む+|せ+い*っ*|りゃ+あ*っ*|ほ+っ*|うふ+|えへ+|い+や+あ+っ*)";

    /** 받아쓴 글에서 효과음 표시를 지운다. 말이 없는 소리에 흔히 지어내는 말이면 빈 글. noSpeech는 말이 없을 확률. */
    public static String speech(String s, double noSpeech) {
        String t = s.replaceAll("\\[[^\\]]*\\]|\\([^)]*\\)|\\*[^*]*\\*|[♪♫]", " ").replaceAll("\\s+", " ").trim();
        String j = kana(t);
        if (j.matches("\\s*" + SHOUT + "(\\s+" + SHOUT + ")*\\s*")) return "";
        String w = t.toLowerCase(Locale.ROOT).replaceAll("[^\\p{L}\\p{N} ]", "").trim();
        if (w.isEmpty() || w.equals("you")) return "";
        if (w.matches("((o+h*|a+h+|u+g*h+|h+a+|h+e+h+|hu+h*|h*m+|u+m+|a+r+g*h*|o+w+|e+h+|o+f+|gr+)( |$))+")) return "";   // 비명과 웃음은 원본 연기를 살린다
        if (noSpeech > 0.35 && GHOSTS.contains(w)) return "";
        return noSpeech > 0.8 && (Phrases.isJapanese(w) ? w.length() <= 12 : w.split(" ").length <= 4) ? "" : t;
    }

    /** 가타카나를 히라가나로, 작은 모음은 큰 모음으로, 부호는 띄어쓰기로. */
    private static String kana(String s) {
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c >= 0x30A1 && c <= 0x30F6) c -= 0x60;
            int k = "ぁぃぅぇぉ".indexOf(c);
            if (k >= 0) c = "あいうえお".charAt(k);
            if (c == 'ー' || c == '〜' || c == '～') continue;
            b.append(Character.isLetterOrDigit(c) ? c : ' ');
        }
        return b.toString();
    }
}
