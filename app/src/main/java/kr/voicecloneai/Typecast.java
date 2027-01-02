package kr.voicecloneai;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

import kr.voicecloneai.core.Dsp;
import kr.voicecloneai.core.Wav;

/**
 * 타입캐스트 음성 서비스. 이 앱에서 인터넷을 쓰는 곳은 이 파일뿐이다.
 * 보내는 것은 한국어 대사 글과 사용자의 키뿐이고, 게임 소리나 녹음은 보내지 않는다.
 */
final class Typecast {
    static final String CONSOLE = "https://studio.typecast.ai/developers/api";
    private static final String HOST = "https://api.typecast.ai";
    /** 문맥에 맞춰 감정을 알아서 넣는 것(0)과 직접 고르는 것. */
    static final String[] MOODS = {"알아서", "기쁘게", "슬프게", "화나게", "속삭이듯", "들뜨게", "차분하게"};
    private static final String[] PRESETS = {"", "happy", "sad", "angry", "whisper", "toneup", "tonedown"};

    /** 더 해 봐야 소용없는 오류(키, 크레딧, 인터넷). 일괄 작업을 멈춘다. */
    static final class Stop extends IOException {
        Stop(String m) { super(m); }
    }

    static final class Reply {
        final int code, wait;
        final byte[] body;

        Reply(int code, int wait, byte[] body) {
            this.code = code;
            this.wait = wait;
            this.body = body;
        }
    }

    interface Net {
        Reply call(String method, String url, String key, byte[] body) throws IOException;
    }

    /** 시험할 때만 바꾼다. */
    static Net net = Typecast::http;
    private static volatile boolean stop;
    private static volatile HttpURLConnection now;

    static final class Voice {
        final String id, name, model, about, preview;
        final boolean female;
        final int rank;

        Voice(String id, String name, String model, String about, String preview, boolean female, int rank) {
            this.id = id;
            this.name = name;
            this.model = model;
            this.about = about;
            this.preview = preview;
            this.female = female;
            this.rank = rank;
        }

        String save() { return id + "\t" + name + "\t" + model; }

        static Voice of(String s) {
            String[] p = s == null ? new String[0] : s.split("\t", -1);
            return p.length == 3 ? new Voice(p[0], p[1], p[2], "", "", false, 0) : null;
        }
    }

    private final String key;
    /** 이번 달에 남은 크레딧. 넘기면 요금이 더 붙는 요금제가 있어 그 전에 멈춘다. */
    long left;
    String plan = "";

    Typecast(String key) {
        this.key = key;
        stop = false;
    }

    static void cancel() {
        stop = true;
        HttpURLConnection c = now;
        if (c != null) new Thread(c::disconnect).start();
    }

    static boolean looksLikeKey(String s) {
        return s.matches("[\\x21-\\x7e]{8,300}");
    }

    private static Reply http(String method, String url, String key, byte[] body) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        now = c;
        try {
            c.setConnectTimeout(15000);
            c.setReadTimeout(120000);
            c.setInstanceFollowRedirects(false);   // 다른 곳으로 키를 보내지 않는다
            c.setRequestMethod(method);
            if (key != null) c.setRequestProperty("X-API-KEY", key);
            if (body != null) {
                c.setDoOutput(true);
                c.setRequestProperty("Content-Type", "application/json");
                c.setFixedLengthStreamingMode(body.length);
                try (OutputStream o = c.getOutputStream()) {
                    o.write(body);
                }
            }
            int code = c.getResponseCode();
            ByteArrayOutputStream o = new ByteArrayOutputStream();
            try (InputStream in = code >= 400 ? c.getErrorStream() : c.getInputStream()) {
                byte[] b = new byte[1 << 15];
                for (int n; in != null && (n = in.read(b)) > 0; ) {
                    if (o.size() > 64 << 20) throw new IOException("받은 자료가 너무 큽니다");
                    o.write(b, 0, n);
                }
            }
            return new Reply(code, c.getHeaderFieldInt("Retry-After", 0), o.toByteArray());
        } finally {
            now = null;
            c.disconnect();
        }
    }

    private byte[] ask(String method, String path, byte[] body) throws IOException, Engine.Cancelled {
        for (int turn = 0; ; turn++) {
            if (stop) throw new Engine.Cancelled();
            Reply r;
            try {
                r = net.call(method, HOST + path, key, body);
            } catch (java.net.UnknownHostException | java.net.ConnectException | java.net.NoRouteToHostException e) {
                if (stop) throw new Engine.Cancelled();
                throw new Stop("타입캐스트에 연결할 수 없습니다. 인터넷을 확인해 주세요");
            } catch (java.net.SocketTimeoutException e) {
                // 이미 만들어 값을 치렀을 수 있으니 저절로 다시 보내지 않는다
                throw new IOException("타입캐스트가 오래 대답하지 않습니다");
            } catch (IOException e) {
                if (stop) throw new Engine.Cancelled();
                throw e;
            }
            if (r.code == 200) return r.body;
            if (r.code == 429 && turn < 5) {
                long until = android.os.SystemClock.elapsedRealtime() + 1000L * Math.max(1, Math.min(60, r.wait > 0 ? r.wait : 3 << turn));
                while (!stop && android.os.SystemClock.elapsedRealtime() < until) android.os.SystemClock.sleep(200);
                continue;
            }
            if (r.code == 401 || r.code == 403) throw new Stop("API 키가 맞지 않습니다. 키를 다시 넣어 주세요");
            if (r.code == 402) throw new Stop("타입캐스트 크레딧이 모자랍니다");
            if (r.code == 429) throw new Stop("타입캐스트가 지금 바쁩니다. 조금 뒤에 다시 눌러 주세요");
            String m = "";
            try {
                m = new JSONObject(new String(r.body, StandardCharsets.UTF_8)).optString("message", "");
            } catch (JSONException ignored) {
                // 설명이 없는 오류
            }
            if (r.code == 404) throw new Stop("고른 목소리를 쓸 수 없습니다. 다른 목소리를 골라 주세요");
            throw new IOException("타입캐스트 오류 " + r.code + (m.isEmpty() ? "" : ": " + (m.length() > 120 ? m.substring(0, 120) : m)));
        }
    }

    /** 키가 맞는지 보고 요금제와 남은 크레딧을 읽는다. */
    void check() throws IOException, Engine.Cancelled {
        try {
            JSONObject o = new JSONObject(new String(ask("GET", "/v1/users/me/subscription", null), StandardCharsets.UTF_8)), c = o.getJSONObject("credits");
            plan = o.optString("plan", "");
            left = Math.max(0, c.getLong("plan_credits") - c.getLong("used_credits"));
        } catch (JSONException e) {
            throw new IOException("타입캐스트의 대답을 읽지 못했습니다");
        }
    }

    /** 감정을 넣을 수 있는 기본 목소리들. 이야기에 어울리는 것을 앞에 둔다. 복제해 만든 목소리는 빼고 보여 준다. */
    List<Voice> voices() throws IOException, Engine.Cancelled {
        List<Voice> l = new ArrayList<>();
        try {
            JSONArray a = new JSONArray(new String(ask("GET", "/v3/voices", null), StandardCharsets.UTF_8));
            for (int i = 0; i < a.length(); i++) {
                JSONObject v = a.getJSONObject(i);
                if (!"original".equals(v.optString("voice_type", "original"))) continue;
                String model = "";
                JSONArray ms = v.optJSONArray("models");
                for (int k = 0; ms != null && k < ms.length(); k++) {
                    String m = ms.getJSONObject(k).optString("version");
                    if (m.equals("ssfm-v31") || m.equals("ssfm-v30") && model.isEmpty()) model = m;
                }
                if (model.isEmpty()) continue;   // 문맥에 맞춘 감정은 v30부터 된다
                JSONObject n = v.optJSONObject("voice_name");
                String name = n == null ? v.optString("voice_name") : n.optString("kor", n.optString("eng")), use = String.valueOf(v.optJSONArray("use_cases"));
                String age = v.optString("age");
                String about = (age.equals("child") ? "아이" : age.equals("teenager") ? "십 대" : age.equals("young_adult") ? "청년" : age.equals("middle_age") ? "중년" : age.equals("elder") ? "노년" : "")
                        + (use.contains("Audiobook") ? " · 오디오북" : "") + (use.contains("Game") ? " · 게임" : "") + (use.contains("Anime") ? " · 애니" : "") + (use.contains("Documentary") ? " · 다큐" : "");
                int rank = use.contains("Audiobook") ? 0 : use.contains("Game") ? 1 : use.contains("Anime") || use.contains("Documentary") ? 2 : 3;
                l.add(new Voice(v.getString("voice_id"), name.replaceAll("\\s+", " "), model, about.replaceAll("^ · ", ""), v.isNull("preview_url") ? "" : v.optString("preview_url"),
                        "female".equals(v.optString("gender")), rank));
            }
        } catch (JSONException e) {
            throw new IOException("타입캐스트의 목소리 목록을 읽지 못했습니다");
        }
        l.sort((x, y) -> x.rank != y.rank ? x.rank - y.rank : x.name.compareTo(y.name));
        return l;
    }

    /** 미리 듣기 소리. 키는 보내지 않는다. */
    static byte[] preview(String url) throws IOException {
        URL u = new URL(url);
        if (!u.getProtocol().equals("https") || !u.getHost().endsWith(".typecast.ai")) throw new IOException("미리 듣기 주소가 이상합니다");
        Reply r = net.call("GET", url, null, null);
        if (r.code != 200) throw new IOException("미리 듣기를 받지 못했습니다");
        return r.body;
    }

    /** 24kHz로 만든다. before와 after는 앞뒤 대사로, 감정을 짐작하는 데만 쓰인다. */
    float[] speak(Voice v, String text, String before, String after, int mood, float tempo) throws IOException, Engine.Cancelled {
        if (text.length() > 2000) throw new IOException("대사가 너무 깁니다");
        if (text.length() > left) throw new Stop("이번 달 크레딧을 거의 다 썼습니다. 만든 것은 남아 있으니 다음 달에 이어서 만들 수 있습니다");
        byte[] b;
        try {
            JSONObject p = new JSONObject();
            if (mood == 0) p.put("emotion_type", "smart").put("previous_text", before).put("next_text", after);
            else p.put("emotion_type", "preset").put("emotion_preset", PRESETS[mood]).put("emotion_intensity", 1.2);
            b = new JSONObject().put("voice_id", v.id).put("text", text).put("model", v.model).put("language", "kor").put("prompt", p)
                    .put("output", new JSONObject().put("audio_format", "wav").put("audio_tempo", Math.round(tempo * 100) / 100.0)).toString().getBytes(StandardCharsets.UTF_8);
        } catch (JSONException e) {
            throw new IOException(e);
        }
        byte[] r = ask("POST", "/v1/text-to-speech", b);
        left -= text.length();
        Wav w = Wav.parse(r);
        if (Dsp.peak(w.mono) < 0.001) throw new IOException("빈 소리를 받았습니다");
        return Dsp.resample(Dsp.trimSilence(w.mono, w.sampleRate, 0.05), w.sampleRate, Engine.RATE);
    }

    // ---- 키 보관: 폰의 보안 저장소에 있는 열쇠로 잠가 둔다 ----

    private static SecretKey lock() throws GeneralSecurityException, IOException {
        KeyStore s = KeyStore.getInstance("AndroidKeyStore");
        s.load(null);
        SecretKey k = (SecretKey) s.getKey("typecast", null);
        if (k != null) return k;
        KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        g.init(new KeyGenParameterSpec.Builder("typecast", KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build());
        return g.generateKey();
    }

    private static SharedPreferences box(Context c) {
        return c.getSharedPreferences("typecast", Context.MODE_PRIVATE);
    }

    static void saveKey(Context c, String key) throws IOException {
        if (key == null) {
            box(c).edit().clear().apply();
            return;
        }
        try {
            Cipher x = Cipher.getInstance("AES/GCM/NoPadding");
            x.init(Cipher.ENCRYPT_MODE, lock());
            byte[] b = x.doFinal(key.getBytes(StandardCharsets.UTF_8));
            box(c).edit().putString("iv", Base64.encodeToString(x.getIV(), Base64.NO_WRAP)).putString("key", Base64.encodeToString(b, Base64.NO_WRAP)).apply();
        } catch (GeneralSecurityException e) {
            throw new IOException("키를 안전하게 저장하지 못했습니다");
        }
    }

    static boolean hasKey(Context c) {
        return box(c).contains("key");
    }

    static Typecast open(Context c) throws IOException {
        try {
            Cipher x = Cipher.getInstance("AES/GCM/NoPadding");
            x.init(Cipher.DECRYPT_MODE, lock(), new GCMParameterSpec(128, Base64.decode(box(c).getString("iv", ""), Base64.NO_WRAP)));
            return new Typecast(new String(x.doFinal(Base64.decode(box(c).getString("key", ""), Base64.NO_WRAP)), StandardCharsets.UTF_8));
        } catch (GeneralSecurityException | RuntimeException e) {
            throw new Stop("저장해 둔 키를 읽지 못했습니다. 키를 다시 넣어 주세요");
        }
    }

    /** 같은 설정으로 만든 것을 모아 두는 폴더 이름. */
    static String folder(Voice v, float tempo) {
        return "narration-cloud-" + Integer.toHexString((v.id + " " + v.model + " " + Math.round(tempo * 100)).hashCode());
    }
}
