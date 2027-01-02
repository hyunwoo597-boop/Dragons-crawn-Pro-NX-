package kr.voicecloneai.core;

/** 대사를 어떤 감정으로 얼마나 세게 읽을지. 모델이 영어와 중국어 지시를 잘 알아들어 그 말로 시킨다. */
public final class Mood {
    private Mood() {}

    public static final String[] LEVELS = {"약하게", "보통", "강하게"};
    public static final String[] NAMES = {"이야기꾼", "기쁨", "슬픔", "분노", "두려움", "놀람", "다급함", "비장함", "속삭임"};
    /** 감정마다 약하게, 보통, 강하게. 공개 음성(FLEURS 한국어)으로 만들어 높이와 흥분한 정도가 차례로 커지는 것을 골랐다. */
    private static final String[][] ORDERS = {
            {"Speak like a calm, warm storyteller.", "Narrate like a seasoned storyteller, dramatic and engaging.", "Narrate an epic legend with a grand, solemn, powerful voice."},
            {"Speak happily, with excitement.", "请非常开心地说一句话。", "请兴高采烈地大声说一句话。"},
            {"Speak sadly and slowly.", "Speak very sadly and slowly, voice choking with tears.", "请用哭泣的声音说一句话。"},
            {"Speak with slight irritation.", "Speak angrily.", "Shout in furious anger."},
            {"Speak in fear.", "Speak fearfully, with a shaking voice.", "请用非常恐惧、颤抖的声音说。"},
            {"Speak in great surprise.", "请用惊讶的语气说一句话。", "请用非常震惊的语气大声说一句话。"},
            {"请用紧急的语气快速地说。", "Speak quickly and urgently.", "Shout a desperate warning, fast and urgent."},
            {"Speak solemnly, in a low, heavy voice.", "Narrate an epic legend with a grand, solemn, powerful voice.", "Speak with heroic resolve, strong and determined."},
            {"Speak softly.", "请用耳语的方式轻声说。", "请用非常轻的气声悄悄说。"}};

    /** 고른 감정과 세기. */
    public static final class Pick {
        public final int kind, level;

        public Pick(int kind, int level) {
            this.kind = Math.max(0, Math.min(NAMES.length - 1, kind));
            this.level = Math.max(0, Math.min(2, level));
        }

        /** 모델에 시킬 말. */
        public String order() {
            return ORDERS[kind][level];
        }

        /** 대본에 적는 꼴: ‘분노 강하게’. */
        @Override
        public String toString() {
            return NAMES[kind] + " " + LEVELS[level];
        }
    }

    /** 대본에 적힌 것을 읽는다. 세기를 안 적었으면 보통. 모르는 말이면 null. */
    public static Pick of(String s) {
        String t = s == null ? "" : s.trim();
        for (int i = 0; i < NAMES.length; i++) {
            if (!t.startsWith(NAMES[i])) continue;
            String r = t.substring(NAMES[i].length()).trim();
            for (int k = 0; k < 3; k++) if (r.startsWith(LEVELS[k].substring(0, 1))) return new Pick(i, k);
            return r.isEmpty() ? new Pick(i, 1) : null;
        }
        return null;
    }

    /** NAMES의 번호, 그리고 그 감정이 드러나는 말. */
    private static final String[][] WORDS = {
            {"2", "슬픔", "슬프", "눈물", "울고", "울었", "죽음을 맞", "목숨을 잃", "비극", "애도", "안타깝", "불쌍", "가엾", "숨을 거두"},
            {"4", "공포", "두려움", "두렵", "무서", "섬뜩", "비명", "소름", "끔찍", "악몽", "불길한"},
            {"1", "축하", "훌륭", "멋지", "멋진", "승리", "해냈", "기쁨", "기쁘", "기뻐", "영광스"},
            {"3", "감히", "분노", "격노", "용서할 수 없", "용서치"},
            {"5", "놀랍", "놀라", "믿을 수 없", "이럴 수가", "세상에나"},
            {"6", "피해라", "피하라", "도망쳐", "도망가", "조심해", "조심하라", "서둘러라", "서둘러야", "빠져나가라", "숨겨라", "멈추지 마", "습격"},
            {"7", "쓰러트려라", "쓰러뜨려라", "무찔러라", "물리쳐라", "맞서라", "싸워라", "지켜라", "구해내", "결전", "각오"}};

    /**
     * 글을 보고 어울리는 감정을 고른다. 뚜렷한 말이 없으면 이야기꾼. level은 사용자가 정한 세기.
     * 줄마다 말투가 널뛰지 않게, 긴 설명에 낱말 하나가 섞인 정도로는 바꾸지 않는다.
     */
    public static Pick guess(String text, int level) {
        int best = 0, top = 0, n = Say.letters(text);
        boolean loud = text.indexOf('!') >= 0;
        for (String[] w : WORDS) {
            int k = 0;
            for (int i = 1; i < w.length; i++) if (text.contains(w[i])) k++;
            if (k > top) { top = k; best = Integer.parseInt(w[0]); }
        }
        if (top == 1 && n > 60 && !loud) best = 0;
        if (top == 0 && loud && n < 40) best = text.contains("?!") ? 5 : 7;
        return new Pick(best, level);
    }
}
