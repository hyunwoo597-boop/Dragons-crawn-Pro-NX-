package kr.voicecloneai;

import android.content.Context;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

import kr.voicecloneai.core.Wav;

/** 만든 목소리 목록. 목소리마다 .mtv(음색), .json(정보), .wav(원본 녹음)를 앱 전용 폴더에 둔다. */
final class VoiceStore {
    final class Voice {
        String id, name, transcript, lang;
        /** 고품질 모델에 함께 들려줄 다른 구간에서 말한 내용. */
        String moreText = "";
        int warnings, sourceRate;
        /** 시험해 보고 고른 세기. 0이면 아직 고르지 않음. */
        double strength, like;
        long made;

        File file() { return new File(dir, id + ".mtv"); }

        File reference() { return new File(dir, id + ".wav"); }

        /** 고른 구간뿐 아니라 받은 소리 전체에서 뽑은 목소리 특징. 0.5.0 전에 만든 목소리에는 없다. */
        File print() { return new File(dir, id + ".spk"); }

        /** 받은 소리 전체(1분까지). */
        File whole() { return new File(dir, id + ".all.wav"); }

        /** 고품질 모델에 함께 들려줄 다른 구간들. 고른 구간과 합쳐 20초쯤. */
        File more() { return new File(dir, id + ".more.wav"); }

        /** 고품질 모델이 뽑아 둔 목소리. */
        File hq() { return new File(dir, id + ".hq"); }

        /** 이 목소리로 한국어를 말한 견본에서 뽑은 것. 한국어를 만들 때는 영어 녹음 대신 이것을 들려준다. */
        File ko() { return new File(dir, id + ".ko"); }

        /** 견본 문장 하나하나. 만들다 멈춰도 이어서 할 수 있게 남겨 둔다. */
        File ko(int i) { return new File(dir, id + ".ko" + i + ".wav"); }

        /** 모델들이 뽑아 둔 것을 버린다. 녹음은 남는다. */
        void forget() {
            hq().delete();
            ko().delete();
            for (int i = 0; i < Hq.KOREAN.length; i++) ko(i).delete();
            cb().delete();
            styled(false).delete();
            styled(true).delete();
            cv().delete();
        }

        /** 자연스러운 모델이 뽑아 둔 목소리. */
        File cb() { return new File(dir, id + ".cb"); }

        /** 음색은 이 목소리, 말투는 한국 사람(mine이면 사용자)에게서 가져온 것. */
        File styled(boolean mine) { return new File(dir, id + (mine ? ".cbm" : ".cbk")); }

        /** 감정 연기 모델이 뽑아 둔 목소리. */
        File cv() { return new File(dir, id + ".cv"); }

        File info() { return new File(dir, id + ".json"); }
    }

    private final File dir;

    VoiceStore(Context c) {
        dir = new File(c.getFilesDir(), "voices");
        dir.mkdirs();
    }

    List<Voice> list() {
        List<Voice> l = new ArrayList<>();
        File[] fs = dir.listFiles((d, n) -> n.endsWith(".json"));
        if (fs == null) return l;
        for (File f : fs) {
            try {
                JSONObject o = new JSONObject(new String(readFile(f), StandardCharsets.UTF_8));
                Voice v = new Voice();
                v.id = f.getName().substring(0, f.getName().length() - 5);
                v.name = o.getString("name");
                v.transcript = o.getString("transcript");
                v.lang = o.getString("lang");
                v.moreText = o.optString("more");
                v.warnings = o.optInt("warnings");
                v.made = o.optLong("made");
                v.sourceRate = o.optInt("rate");
                v.strength = o.optDouble("strength", 0);
                v.like = o.optDouble("like", 0);
                if (v.file().isFile()) l.add(v);
            } catch (IOException | JSONException ignored) {
                // 손상된 항목은 목록에서 뺀다
            }
        }
        l.sort((a, b) -> Long.compare(b.made, a.made));
        return l;
    }

    Voice byName(String name) {
        for (Voice v : list()) if (v.name.equalsIgnoreCase(name.trim())) return v;
        return null;
    }

    Voice draft(String name, String transcript, String lang) {
        Voice v = new Voice();
        v.made = System.currentTimeMillis();
        v.id = "v" + v.made;
        v.name = name;
        v.transcript = transcript;
        v.lang = lang;
        return v;
    }

    void save(Voice v, float[] ref, int rate) throws IOException {
        write(v.reference(), Wav.write(ref, rate, 16, 1, false));
        saveInfo(v);
    }

    void saveInfo(Voice v) throws IOException {
        try {
            JSONObject o = new JSONObject();
            o.put("name", v.name).put("transcript", v.transcript).put("lang", v.lang).put("warnings", v.warnings)
                    .put("made", v.made).put("rate", v.sourceRate).put("strength", v.strength).put("more", v.moreText)
                    .put("like", Double.isNaN(v.like) ? 0 : v.like).put("engine", Engine.version());
            write(v.info(), o.toString().getBytes(StandardCharsets.UTF_8));
        } catch (JSONException e) {
            throw new IOException(e);
        }
    }

    void delete(Voice v) {
        v.info().delete();
        v.file().delete();
        v.reference().delete();
        v.print().delete();
        v.whole().delete();
        v.more().delete();
        v.hq().delete();
        v.ko().delete();
        v.cb().delete();
        v.styled(false).delete();
        v.styled(true).delete();
        v.cv().delete();
        for (int i = 0; i < Hq.KOREAN.length; i++) v.ko(i).delete();
    }

    static byte[] readFile(File f) throws IOException {
        try (InputStream in = new FileInputStream(f)) {
            byte[] b = new byte[(int) f.length()];
            int p = 0, n;
            while (p < b.length && (n = in.read(b, p, b.length - p)) > 0) p += n;
            return b;
        }
    }

    static void write(File f, byte[] b) throws IOException {
        File t = new File(f.getPath() + ".part");
        try (FileOutputStream o = new FileOutputStream(t)) {
            o.write(b);
        }
        if (!t.renameTo(f)) throw new IOException("저장하지 못했습니다");
    }
}
