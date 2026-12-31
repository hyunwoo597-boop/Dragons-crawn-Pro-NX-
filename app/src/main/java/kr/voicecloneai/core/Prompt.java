package kr.voicecloneai.core;

/** 영어나 일본어 대사를 한국어 더빙 대사로 옮길 때 번역 모델에 주는 글. */
public final class Prompt {
    private Prompt() {}

    private static final String[][] EXAMPLES = {
            {"Halt! Who goes there?", "멈춰라! 거기 누구냐?"},
            {"I never wanted this war.", "난 이 전쟁을 원한 적이 없어."},
            {"Captain Aldric sent me. Where is Mira?", "알드릭 대장이 날 보냈어. 미라는 어디 있지?"},
            {"The old king ruled for forty years, and no one dared to speak his name.",
                    "늙은 왕은 사십 년을 다스렸고, 아무도 감히 그 이름을 입에 올리지 못했다."},
    };

    private static final String[][] JAPANESE = {
            {"止まれ！そこにいるのは誰だ？", "멈춰라! 거기 누구냐?"},
            {"私、こんな戦いなんて望んでなかったのに。", "난 이런 싸움 따위 바라지 않았는데."},
            {"ここは任せて！あなたは先に行ってちょうだい。", "여긴 맡겨 줘! 넌 먼저 가."},
            {"しまった、罠だわ！", "이런, 함정이야!"},
            {"古き王は四十年の間この国を治め、その名を口にする者は誰一人いなかった。",
                    "늙은 왕은 사십 년 동안 이 나라를 다스렸고, 그 이름을 입에 올리는 자는 아무도 없었다."},
    };

    private static String turn(String who, String s) {
        return "<|start_header_id|>" + who + "<|end_header_id|>\n\n" + s;
    }

    public static String head() {
        return head(false);
    }

    public static String head(boolean japanese) {
        StringBuilder b = new StringBuilder("<|begin_of_text|>").append(turn("system",
                "You translate " + (japanese ? "Japanese" : "English") + " video game voice lines into Korean for dubbing. "
                        + "Write natural spoken Korean that fits the character and mood. Keep it about as short as the original. "
                        + "Write names and every other word in Hangul. Output only the Korean translation.")).append("<|eot_id|>");
        for (String[] e : japanese ? JAPANESE : EXAMPLES)
            b.append(turn("user", e[0])).append("<|eot_id|>").append(turn("assistant", e[1])).append("<|eot_id|>");
        return b.append(turn("user", "")).toString();
    }

    public static String tail() {
        return "<|eot_id|>" + turn("assistant", "");
    }

    /** 모델이 붙인 따옴표와 군더더기를 걷어 낸다. 한글이 하나도 없으면 빈 글. */
    public static String clean(String s) {
        String t = s.trim().replaceAll("\\s+", " ").replaceAll("^(번역|한국어)\\s*:\\s*", "");
        while (t.length() > 1 && "\"'“‘「".indexOf(t.charAt(0)) >= 0 && "\"'”’」".indexOf(t.charAt(t.length() - 1)) >= 0)
            t = t.substring(1, t.length() - 1).trim();
        return Phrases.hasHangul(t) ? t : "";
    }
}
