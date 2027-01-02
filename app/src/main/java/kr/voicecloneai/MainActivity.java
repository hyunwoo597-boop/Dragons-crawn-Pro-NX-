package kr.voicecloneai;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.net.Uri;
import android.os.Bundle;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

import kr.voicecloneai.core.Album;
import kr.voicecloneai.core.Batch;
import kr.voicecloneai.core.Closest;
import kr.voicecloneai.core.Cpk;
import kr.voicecloneai.core.Draft;
import kr.voicecloneai.core.Dsp;
import kr.voicecloneai.core.GameVoice;
import kr.voicecloneai.core.Narration;
import kr.voicecloneai.core.Phrases;
import kr.voicecloneai.core.Script;
import kr.voicecloneai.core.Wav;

public final class MainActivity extends Activity {
    private static final int PICK_MODEL = 1, PICK_SOUND = 2, PICK_ORIGINAL = 3, PICK_ZIP = 4, PICK_SCRIPT = 5, SAVE = 6,
            SAVE_BATCH = 7, ASK_MIC = 8, PICK_CPK = 9, SAVE_CPK = 10, PICK_GAME = 11, SAVE_MOD = 12, PICK_LISTEN = 13, PICK_VOICES = 14, PICK_LINE = 15;
    private static final String[] TABS = {"목소리", "말하기", "일괄 더빙", "설정"};
    private static final String[] LANGS = {"ko", "en", "ja"}, LANG_NAMES = {"한국어", "영어", "일본어"};
    /** 엔진 2.1.0과 짝이 맞는 모델 판. */
    private static final String MODEL_URL =
            "https://huggingface.co/neuphonic/neutts-mini-1/resolve/0d00c58515ae2063ef41a9781a64005a0bab6ed0/";
    private static final String MODEL_PAGE = "https://huggingface.co/neuphonic/neutts-mini-1";

    private App app;
    private Ui ui;
    private SharedPreferences prefs;
    private final Player player = new Player();
    private LinearLayout page, tabs;
    private TextView status;
    private ProgressBar bar;
    private TextView cancel;
    private int tab;
    private int workKind;
    private long since;
    private TextView clock;
    private boolean busy;
    private volatile boolean cancelled;

    // 새 목소리
    private AudioIn.Clip clip;
    private String newName = "", newText = "";
    private int newLang;
    private double cutFrom, cutTo;
    /** 자동으로 찾은 좋은 구간들과 지금 보는 번호. */
    private List<Phrases.Range> ranges = new ArrayList<>();
    private int rangeAt;
    /** 자동 받아쓰기를 한 구간. 구간을 바꾸면 다시 받아쓰라고 알린다. */
    private double heardFrom = -1, heardTo = -1;
    /** 받아쓴 글의 한국어 뜻. 글을 고치면 지운다. */
    private String meaning = "";
    // 말하기
    private String say = "";
    private long seed;
    private float[] spoken;
    private double likeness;
    private String picked = "";
    /** 여러 번 만들어 고르기: 새 목소리, 말하기, 일괄 더빙. */
    private boolean manyVoice = true, manySpeak = true, manyBatch = true;
    // 일괄
    private int draftPage;
    /** 파일을 넣을 줄. */
    private String lineFor;
    private boolean draftOpen;
    private boolean exact = true, keep = true;
    private String batchResult = "";
    // 저장 대기
    private byte[] pending;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        app = (App) getApplication();
        ui = new Ui(this);
        prefs = getSharedPreferences("app", MODE_PRIVATE);
        say = prefs.getString("say", "");

        LinearLayout root = ui.column();
        root.setBackgroundColor(Ui.BG);
        root.setOnApplyWindowInsetsListener((v, in) -> {
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets i = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.ime()
                        | WindowInsets.Type.displayCutout());
                v.setPadding(i.left, i.top, i.right, i.bottom);
            } else v.setPadding(in.getSystemWindowInsetLeft(), in.getSystemWindowInsetTop(), in.getSystemWindowInsetRight(),
                    in.getSystemWindowInsetBottom());
            return in;
        });
        ScrollView sv = new ScrollView(this);
        sv.setFillViewport(true);
        page = ui.column();
        page.setPadding(ui.px(16), ui.px(8), ui.px(16), ui.px(24));
        sv.addView(page);
        root.addView(sv, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        LinearLayout st = ui.row();
        st.setPadding(ui.px(16), ui.px(6), ui.px(8), ui.px(6));
        LinearLayout sc = ui.column();
        status = ui.text("", 14, Ui.MUTED);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        status.setMaxLines(3);
        sc.addView(status);
        clock = ui.text("", 13, Ui.MUTED);
        clock.setVisibility(View.GONE);
        sc.addView(clock);
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setProgressTintList(android.content.res.ColorStateList.valueOf(Ui.ACCENT));
        bar.setIndeterminateTintList(android.content.res.ColorStateList.valueOf(Ui.ACCENT));
        bar.setVisibility(View.GONE);
        sc.addView(bar);
        ui.cell(st, sc, 1);
        cancel = ui.button("취소", false, v -> {
            cancelled = true;
            Engine.cancel(true);
            Asr.cancel();
            Mt.cancel();
            Hq.cancel();
            Cb.cancel();
            PhoneVoice p = speaking;
            if (p != null) p.cancel();
            Typecast.cancel();
            status("취소하는 중…", Ui.MUTED);
        });
        cancel.setVisibility(View.GONE);
        ui.cell(st, cancel, 0);
        root.addView(st);

        tabs = ui.row();
        tabs.setBackgroundColor(Ui.CARD);
        tabs.setPadding(ui.px(6), ui.px(4), ui.px(6), ui.px(4));
        for (int i = 0; i < TABS.length; i++) {
            final int k = i;
            TextView t = ui.button(TABS[i], false, v -> show(k));
            t.setBackground(ui.box(Ui.CARD, 12));
            t.setPadding(0, ui.px(8), 0, ui.px(8));
            t.setTextSize(14);
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, ui.px(50), 1);
            tabs.addView(t, p);
        }
        root.addView(tabs);
        setContentView(root);
        explainDeath();
        show(app.engine.installed() ? (app.voices.list().isEmpty() ? 0 : 1) : 3);
    }

    @Override
    protected void onPause() {
        super.onPause();
        app.audioIn.stop();
        prefs.edit().putString("say", say).apply();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (BuildConfig.DEBUG && app.testClip != null) {
            AudioIn.Clip k = app.testClip;
            app.testClip = null;
            use(k);
        }
        if (BuildConfig.DEBUG && app.testDraft) {
            app.testDraft = false;
            draftOpen = app.narration == null;
            show(2);
            if (app.testBring != null) {
                Uri b = app.testBring;
                app.testBring = null;
                bring(java.util.Collections.singletonList(b), null);
            }
        }
    }

    @Override
    protected void onStop() {
        super.onStop();
        saveDraft();
    }

    @Override
    protected void onDestroy() {
        closeAlbum();
        loader.shutdown();
        player.stop();
        super.onDestroy();
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (album != null && tab == 2) {
            closeAlbum();
            show(2);
        } else if (busy) moveTaskToBack(true);
        else super.onBackPressed();
    }

    // ---- 공통 ----

    private void show(int t) {
        tab = t;
        if (t != 2 && sounding) {   // 다른 화면으로 가면 듣기를 멈춘다
            loading++;
            player.stop();
            sounding = false;
        }
        for (int i = 0; i < tabs.getChildCount(); i++) {
            TextView v = (TextView) tabs.getChildAt(i);
            v.setTextColor(i == t ? Ui.ACCENT : Ui.MUTED);
            v.setSelected(i == t);
        }
        page.removeAllViews();
        if (t == 0) voicesPage();
        else if (t == 1) speakPage();
        else if (t == 2) batchPage();
        else settingsPage();
    }

    /** 멈춘 것처럼 보이지 않게, 걸린 시간을 1초마다 보여 준다. */
    private final Runnable tick = new Runnable() {
        @Override
        public void run() {
            if (!busy || isDestroyed()) return;
            long t = (android.os.SystemClock.elapsedRealtime() - since) / 1000;
            double made = workKind == HQ ? Hq.done() : workKind == NATURAL ? Cb.done() : 0;
            clock.setText((t >= 60 ? t / 60 + "분 " : "") + t % 60 + "초째" + (made > 0 ? String.format(Locale.ROOT, " · 소리 %.1f초 만듦", made) : ""));
            clock.setVisibility(t >= 3 ? View.VISIBLE : View.GONE);
            app.ui.postDelayed(this, 1000);
        }
    };

    /** 지난번 작업 도중에 앱이 꺼졌으면 이유를 알려 준다. */
    private void explainDeath() {
        String doing = prefs.getString("doing", "");
        if (doing.isEmpty() || app.started) return;
        prefs.edit().remove("doing").apply();
        String why = "휴대폰이 앱을 껐습니다.";
        if (android.os.Build.VERSION.SDK_INT >= 30) try {
            List<android.app.ApplicationExitInfo> l = getSystemService(android.app.ActivityManager.class)
                    .getHistoricalProcessExitReasons(null, 0, 1);
            if (!l.isEmpty()) {
                int k = l.get(0).getReason();
                boolean kill = k == android.app.ApplicationExitInfo.REASON_SIGNALED && l.get(0).getStatus() == 9;
                if (k == android.app.ApplicationExitInfo.REASON_LOW_MEMORY || kill) why = "메모리가 부족해서 휴대폰이 앱을 껐습니다. 다른 앱을 모두 닫고 다시 해 보세요.";
                else if (k == android.app.ApplicationExitInfo.REASON_CRASH_NATIVE || k == android.app.ApplicationExitInfo.REASON_CRASH)
                    why = "앱 오류로 꺼졌습니다. 이 화면을 찍어 보내 주세요.";
                else if (k == android.app.ApplicationExitInfo.REASON_USER_REQUESTED) return;
                why += String.format(Locale.ROOT, "\n\n(코드 %d-%d, 쓴 메모리 %dMB, 휴대폰 메모리 %.1fGB)", k, l.get(0).getStatus(), l.get(0).getRss() / 1024,
                        app.hq.ram() / 1e9);
            }
        } catch (RuntimeException ignored) {
            // 이유를 못 읽어도 알림은 보여 준다
        }
        new AlertDialog.Builder(this).setTitle("지난번 작업이 도중에 꺼졌어요").setMessage(doing + "\n\n" + why).setPositiveButton("확인", null).show();
    }

    private void status(String s, int color) {
        status.setText(s);
        status.setTextColor(color);
    }

    private void toast(String s) {
        Toast.makeText(this, s, Toast.LENGTH_SHORT).show();
    }

    private static String why(Throwable e) {
        if (e instanceof OutOfMemoryError) return "메모리가 부족합니다. 다른 앱을 닫고 다시 해 보세요";
        if (e instanceof LinkageError) return "이 기기에서는 엔진을 쓸 수 없습니다(64비트 ARM 필요)";
        String m = e.getMessage();
        return m == null || m.isEmpty() ? e.getClass().getSimpleName() : m;
    }

    /** 오래 걸리는 일을 뒤에서 한다. 끝나면 화면을 새로 그린다. */
    private void work(String doing, boolean canCancel, App.Job job, Runnable ok) {
        if (busy) {
            toast("앞의 작업이 끝난 뒤에 해 주세요");
            return;
        }
        busy = true;
        cancelled = false;
        since = android.os.SystemClock.elapsedRealtime();
        app.started = true;
        prefs.edit().putString("doing", doing).apply();
        if (canCancel) {
            if (android.os.Build.VERSION.SDK_INT >= 33 && !prefs.getBoolean("askedNotice", false)
                    && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
                prefs.edit().putBoolean("askedNotice", true).apply();
                requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 99);
            }
            Keep.start(this, doing);
        }
        app.ui.removeCallbacks(tick);
        app.ui.post(tick);
        status(doing, Ui.MUTED);
        bar.setIndeterminate(true);
        bar.setVisibility(View.VISIBLE);
        cancel.setVisibility(canCancel ? View.VISIBLE : View.GONE);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        app.work(() -> {
            if (canCancel) Engine.cancel(cancelled);
            job.run();
        }, e -> {
            busy = false;
            workKind = FAST;
            Keep.stop();
            prefs.edit().remove("doing").apply();
            clock.setVisibility(View.GONE);
            bar.setVisibility(View.GONE);
            cancel.setVisibility(View.GONE);
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            if (isDestroyed()) return;
            if (e == null) {
                status("", Ui.MUTED);
                ok.run();
            } else status(why(e), Ui.WARN);
        });
    }

    private void progress(int done, int total, String what) {
        app.ui.post(() -> {
            if (cancelled || !busy) return;
            bar.setIndeterminate(false);
            bar.setMax(Math.max(1, total));
            bar.setProgress(done);
            status(done + " / " + total + "  " + what, Ui.MUTED);
        });
    }

    private void pick(int code, String type, boolean many) {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType(type)
                .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, many);
        start(i, code);
    }

    private void saveAs(int code, String name, String type) {
        start(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType(type)
                .putExtra(Intent.EXTRA_TITLE, name), code);
    }

    @SuppressWarnings("deprecation")
    private void start(Intent i, int code) {
        try {
            startActivityForResult(i, code);
        } catch (ActivityNotFoundException e) {
            toast("이 작업을 할 수 있는 앱이 없습니다");
        }
    }

    private void open(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (ActivityNotFoundException e) {
            toast("브라우저를 열 수 없습니다");
        }
    }

    private boolean needModel() {
        if (app.engine.installed()) return false;
        LinearLayout c = ui.card(page);
        c.addView(ui.title("모델 설치가 먼저예요"));
        ui.add(c, ui.note("음성 AI 모델 파일 3개(약 130MB)를 한 번만 설치하면 그 뒤로는 인터넷 없이 됩니다."), 6);
        ui.add(c, ui.button("설정으로 가기", true, v -> show(3)), 12);
        return true;
    }

    private static String langName(String l) {
        for (int i = 0; i < LANGS.length; i++) if (LANGS[i].equals(l)) return LANG_NAMES[i];
        return l;
    }

    private interface Text {
        void set(String s);
    }

    private static void watch(EditText e, Text t) {
        e.addTextChangedListener(new android.text.TextWatcher() {
            public void beforeTextChanged(CharSequence s, int a, int b, int c) { }

            public void onTextChanged(CharSequence s, int a, int b, int c) { }

            public void afterTextChanged(android.text.Editable s) { t.set(s.toString()); }
        });
    }

    // ---- 목소리 ----

    private void voicesPage() {
        if (needModel()) return;
        newVoiceCard();
        List<VoiceStore.Voice> l = app.voices.list();
        ui.add(page, ui.title("내 목소리 " + l.size() + "개"), 22);
        if (l.isEmpty()) ui.add(page, ui.note("아직 없습니다. 위에서 첫 목소리를 만들어 보세요."), 6);
        for (VoiceStore.Voice v : l) {
            LinearLayout c = ui.card(page);
            c.addView(ui.title(v.name));
            ui.add(c, ui.note((langName(v.lang)) + " 녹음 · “" + v.transcript + "”"), 4);
            if (v.like > 0) ui.add(c, ui.note(String.format(Locale.ROOT, "시험 문장의 닮은 정도 %.2f", v.like)), 4);
            if (v.moreText.isEmpty()) ui.add(c, ui.note("같은 사람의 녹음 5~10개로 다시 만들면 닮은 모델에서 더 닮아요."), 4);
            if (v.warnings != 0) ui.add(c, ui.text(warnings(v.warnings), 14, Ui.WARN), 6);
            LinearLayout r = ui.row();
            ui.cell(r, ui.button("원본 듣기", false, x -> playReference(v)), 1);
            ui.cell(r, ui.button("이 목소리로 말하기", false, x -> {
                prefs.edit().putString("voice", v.id).apply();
                show(1);
            }), 1.4f);
            ui.add(c, r, 12);
            LinearLayout r2 = ui.row();
            ui.cell(r2, ui.button("삭제", false, x -> confirmDelete(v)), 1);
            ui.add(c, r2, 8);
        }
    }

    private void confirmDelete(VoiceStore.Voice v) {
        new AlertDialog.Builder(this).setTitle("‘" + v.name + "’ 목소리를 삭제할까요?")
                .setMessage("목소리 파일과 원본 녹음이 함께 지워지고 되돌릴 수 없습니다.")
                .setNegativeButton("그만두기", null)
                .setPositiveButton("삭제", (d, w) -> work("삭제하는 중…", false, () -> {
                    app.engine.forgetVoice(v.id);
                    app.voices.delete(v);
                }, () -> show(tab))).show();
    }

    static String warnings(int w) {
        StringBuilder s = new StringBuilder();
        String[] m = {"말한 시간이 3초보다 짧아 덜 닮을 수 있어요", "15초보다 길어 만드는 속도가 느려져요", "앞이나 뒤에 다른 소리가 섞인 것 같아요",
                "단어 위치가 조금 어긋날 수 있어요", "적은 내용이 녹음과 다른 것 같아요. 들은 그대로 적었는지 확인하세요", "잡음이 있어 만든 목소리에도 들려요",
                "전화 음질이라 만든 목소리도 비슷하게 들려요", "울림이 커서 만든 목소리도 울려요"};
        for (int i = 0; i < m.length; i++) if ((w >> i & 1) != 0) s.append(s.length() > 0 ? "\n" : "").append("• ").append(m[i]);
        return s.toString();
    }

    private void playReference(VoiceStore.Voice v) {
        try {
            Wav w = Wav.parse(VoiceStore.readFile(v.reference()));
            player.play(w.mono, w.sampleRate);
        } catch (IOException e) {
            status(why(e), Ui.WARN);
        }
    }

    private void newVoiceCard() {
        LinearLayout c = ui.card(page);
        c.addView(ui.title("새 목소리 만들기"));
        ui.add(c, ui.note("한 사람이 조용한 곳에서 5~8초 말한 소리가 가장 잘 닮습니다. 같은 사람의 짧은 파일은 여러 개를 함께 고르면 이름순으로 이어집니다."), 6);
        LinearLayout r = ui.row();
        ui.cell(r, ui.button(app.audioIn.isRecording() ? "녹음 끝내기" : "녹음하기", app.audioIn.isRecording(), v -> toggleRecord()), 1);
        ui.cell(r, ui.button("파일 고르기", false, v -> pick(PICK_SOUND, "*/*", true)), 1);
        ui.add(c, r, 12);
        if (clip == null) return;

        WaveView wv = new WaveView(this, Ui.ACCENT, 0xFF4A505B);
        wv.setLayoutParams(new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ui.px(64)));
        ui.add(c, wv, 14);
        wv.show(clip.x);
        TextView len = ui.note("");
        TextView stale = ui.text("구간이 바뀌었어요. ‘자동 받아쓰기’를 다시 눌러 주세요.", 14, Ui.WARN);
        Runnable upd = () -> {
            double d = cutTo - cutFrom;
            wv.range(cutFrom / clip.seconds(), cutTo / clip.seconds());
            len.setText(String.format(Locale.ROOT, "전체 %.1f초 중 %.1f초 사용%s", clip.seconds(), Math.max(0, d),
                    d > 20 ? " · 20초 이하로 줄여 주세요" : ""));
            len.setTextColor(d > 20 || d <= 0 ? Ui.WARN : Ui.MUTED);
            stale.setVisibility(heardFrom >= 0 && (Math.abs(cutFrom - heardFrom) > 0.06 || Math.abs(cutTo - heardTo) > 0.06)
                    ? View.VISIBLE : View.GONE);
        };
        LinearLayout t = ui.row();
        EditText a = seconds(cutFrom), b = seconds(cutTo);
        ui.cell(t, ui.note("시작(초)"), 0);
        ui.cell(t, a, 1);
        ui.cell(t, ui.note("끝(초)"), 0);
        ui.cell(t, b, 1);
        watch(a, s -> { cutFrom = number(s, 0); upd.run(); });
        watch(b, s -> { cutTo = number(s, clip.seconds()); upd.run(); });
        ui.add(c, t, 8);
        ui.add(c, len, 6);
        upd.run();
        if (Dsp.looksLikeNoise(clip.x))
            ui.add(c, ui.text("말소리가 아니라 잡음처럼 보입니다. 게임에서 꺼낸 파일이면 압축이 덜 풀렸을 수 있어요.", 14, Ui.WARN), 6);
        LinearLayout pr = ui.row();
        ui.cell(pr, ui.button("구간 듣기", false, v -> {
            AudioIn.Clip k = clip.cut(cutFrom, cutTo);
            player.play(k.x, k.rate);
        }), 1);
        if (ranges.size() > 1) ui.cell(pr, ui.button("다른 구간 " + (rangeAt + 1) + "/" + ranges.size(), false, v -> {
            rangeAt = (rangeAt + 1) % ranges.size();
            takeRange();
            hear(LANGS[newLang]);
        }), 1);
        ui.add(c, pr, 8);

        ui.add(c, ui.note("녹음에서 말한 언어"), 16);
        LinearLayout lr = ui.row();
        for (int i = 0; i < LANGS.length; i++) {
            final int k = i;
            ui.cell(lr, ui.button(LANG_NAMES[i], newLang == i, v -> { newLang = k; show(0); }), 1);
        }
        ui.add(c, lr, 6);
        if (newLang == 1) ui.add(c, ui.note("영어 녹음으로도 한국어를 말하게 할 수 있지만, 한국어 녹음보다 발음이 불안정할 수 있어요."), 6);
        if (newLang == 2) ui.add(c, ui.note("일본어 목소리는 ‘자연스러운’ 모델로 만드는 것이 좋습니다. ‘빠른’ 모델은 일본어를 못 읽어요."), 6);
        ui.add(c, ui.note("고른 구간에서 말한 내용. 들어 보고 틀린 단어만 고쳐 주세요."), 16);
        EditText tx = ui.field("‘자동 받아쓰기’를 누르거나 들은 그대로 적어 주세요", 2);
        tx.setText(newText);
        TextView mean = ui.text("뜻: " + meaning, 15, Ui.OK);
        mean.setVisibility(meaning.isEmpty() ? View.GONE : View.VISIBLE);
        watch(tx, s -> {
            if (!s.equals(newText)) { meaning = ""; mean.setVisibility(View.GONE); }
            newText = s;
        });
        ui.add(c, tx, 6);
        ui.add(c, mean, 6);
        ui.add(c, stale, 6);
        ui.add(c, ui.button("자동 받아쓰기", newText.trim().isEmpty(), v -> hear(LANGS[newLang])), 8);
        if (newLang != 0 && !newText.trim().isEmpty()) ui.add(c, ui.button("한국어 뜻 보기", false, v -> {
            final String en = newText.trim();
            if (en.isEmpty()) return;
            translate(en, ko -> {
                if (!en.equals(newText.trim())) return;
                meaning = ko;
                if (say.trim().isEmpty()) say = ko;   // 말하기 화면에서 바로 써 볼 수 있게
                if (tab == 0) show(0);
            });
        }), 8);
        EditText nm = ui.field("목소리 이름 (예: 내 목소리)", 1);
        nm.setText(newName);
        watch(nm, s -> newName = s);
        ui.add(c, nm, 10);
        CheckBox own = ui.check("내 목소리이거나, 목소리 주인에게 사용 허락을 받았습니다", false);
        ui.add(c, own, 8);
        CheckBox many = ui.check("여러 구간으로 만들어 보고 가장 닮은 것 고르기 (몇 분 걸려요)", manyVoice);
        many.setOnCheckedChangeListener((b0, on) -> manyVoice = on);
        ui.add(c, many, 0);
        ui.add(c, ui.button("목소리 만들기", true, v -> {
            if (!own.isChecked()) status("목소리 사용 허락 여부를 확인해 주세요", Ui.WARN);
            else createVoice();
        }), 8);
    }

    private EditText seconds(double v) {
        EditText e = ui.field("", 1);
        e.setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL);
        e.setText(String.format(Locale.ROOT, "%.1f", v));
        return e;
    }

    private static double number(String s, double other) {
        try {
            return Double.parseDouble(s.trim());
        } catch (NumberFormatException e) {
            return other;
        }
    }

    private void createVoice() {
        String name = newName.trim(), text = newText.trim().replaceAll("\\s+", " ");
        if (text.isEmpty()) { status("녹음에서 말한 내용을 적어 주세요", Ui.WARN); return; }
        if (name.isEmpty()) { status("목소리 이름을 적어 주세요", Ui.WARN); return; }
        if (app.voices.byName(name) != null) { status("같은 이름의 목소리가 이미 있습니다", Ui.WARN); return; }
        AudioIn.Clip k = clip.cut(cutFrom, cutTo);
        if (k.seconds() > 20.05) { status("20초 이하로 줄여 주세요", Ui.WARN); return; }
        if (k.seconds() < 1) { status("소리가 너무 짧습니다", Ui.WARN); return; }
        if (newLang != 0 && Phrases.hasHangul(text)) {
            status(LANG_NAMES[newLang] + " 녹음이면 번역하지 말고 들리는 " + LANG_NAMES[newLang] + " 그대로 적어 주세요. ‘자동 받아쓰기’를 누르면 채워 줍니다", Ui.WARN);
            return;
        }
        if (Phrases.tooLittleText(text, k.x, k.rate, newLang != 1)) {
            status("적은 글이 소리보다 짧습니다. 고른 구간의 말을 모두 적거나 ‘자동 받아쓰기’를 눌러 주세요", Ui.WARN);
            return;
        }
        final AudioIn.Clip whole = clip;
        final String lang = LANGS[newLang];
        // 빠른 모델은 일본어를 읽지 못해, 일본어 목소리는 다른 모델로 시험해 본다
        final int kind = lang.equals("ja") ? slow() : FAST;
        if (lang.equals("ja") && kind == FAST) { choose(NATURAL); return; }
        final boolean many = manyVoice;
        final List<Phrases.Range> spots = new ArrayList<>();
        spots.add(new Phrases.Range(cutFrom, cutTo));
        if (many) for (Phrases.Range r : ranges) {
            double over = Math.min(r.to, cutTo) - Math.max(r.from, cutFrom);
            if (spots.size() < 4 && over < 0.5 * r.seconds()) spots.add(r);
        }
        final VoiceStore.Voice[] got = new VoiceStore.Voice[1];
        final int[] made = new int[1];
        player.stop();
        work("목소리의 음색을 분석하는 중…", many, () -> {
            app.mt.close();
            app.hq.close();
            app.cb.close();
            if (!many) app.asr.close();
            app.hq.step = learning;
            final float[] print = app.similarity.print(whole, k);
            Exception why = null;
            double top = Double.NEGATIVE_INFINITY;
            final List<AudioIn.Clip> heard = new ArrayList<>();   // 받아쓴 구간과 그 글, 만든 목소리 번호
            final List<String> said = new ArrayList<>(), owner = new ArrayList<>();
            for (int i = 0; i < spots.size() && !cancelled; i++) {
                if (many) progress(i, spots.size() + 1, "구간 비교 중" + (got[0] != null && got[0].like > 0
                        ? String.format(Locale.ROOT, " · 지금 최고 %.2f", got[0].like) : ""));
                AudioIn.Clip c = i == 0 ? k : whole.cut(spots.get(i).from, spots.get(i).to);
                VoiceStore.Voice v = null;
                try {
                    String t = i == 0 ? text : app.asr.run(c.x, c.rate, lang).text;
                    if (t.isEmpty() || i > 0 && (Phrases.tooLittleText(t, c.x, c.rate, !lang.equals("en"))
                            || !lang.equals("ko") && Phrases.hasHangul(t))) continue;
                    v = app.voices.draft(name, t, lang);
                    v.id += "_" + i;
                    double same = print == null || i == 0 ? 1 : app.similarity.score(print, c.sourceRate, c.x, c.rate);
                    if (same >= 0.5) {   // 다른 사람이 말한 구간은 함께 들려주지 않는다
                        heard.add(c);
                        said.add(t);
                        owner.add(v.id);
                    }
                    v.sourceRate = c.sourceRate;
                    if (kind == FAST) v.warnings = app.engine.createVoice(c.x, c.rate, t, lang, v.file());
                    else VoiceStore.write(v.file(), new byte[]{1});
                    VoiceStore.write(v.reference(), Wav.write(c.x, c.rate, 16, 1, false));   // 정보 파일은 고른 뒤에 저장한다
                    if (print != null) VoiceStore.write(v.print(), Similarity.pack(print));
                    made[0]++;
                    Closest.Take a = many ? Closest.find(maker(v, TEST, null, kind), kind == FAST ? new double[]{0.5, 1.0} : new double[]{0.5}, 0, 9) : null;
                    double value = a == null || Double.isNaN(a.like) ? -1 : a.value;
                    if (a != null) {
                        v.like = a.like;
                        v.strength = a.strength;
                    }
                    if (got[0] == null || value > top) {
                        if (got[0] != null) drop(got[0]);
                        got[0] = v;
                        top = value;
                    } else drop(v);
                } catch (IOException | RuntimeException | Engine.Cancelled e) {
                    if (why == null) why = e;
                    if (v != null && v != got[0]) drop(v);
                }
            }
            if (got[0] == null) throw why != null ? why : new Engine.Cancelled();
            VoiceStore.Voice v = got[0];
            if (kind == FAST && many && !cancelled && v.like > 0) {   // 고른 구간에서 더 세게도 해 본다
                progress(spots.size(), spots.size() + 1, String.format(Locale.ROOT, "세기 맞추는 중 · 지금 최고 %.2f", v.like));
                Closest.Take a = Closest.find(maker(v, TEST, null, FAST), new double[]{0.75, 1.5}, 7, 9);
                if (a != null && a.value > top) {
                    v.like = a.like;
                    v.strength = a.strength;
                }
            }
            app.asr.close();
            // 고품질 모델에는 다른 구간도 함께 들려준다. 모두 합쳐 21초까지
            List<AudioIn.Clip> more = new ArrayList<>();
            StringBuilder words = new StringBuilder();
            double total = Wav.parse(VoiceStore.readFile(v.reference())).seconds();
            for (int i = 0; i < heard.size(); i++) {
                AudioIn.Clip c = heard.get(i);
                if (owner.get(i).equals(v.id) || total + c.seconds() > 21) continue;
                total += c.seconds() + 0.25;
                more.add(c);
                String t = said.get(i);
                words.append(words.length() > 0 ? " " : "").append(t).append(t.matches("(?s).*[.!?…]$") ? "" : ".");
            }
            if (!more.isEmpty()) {
                AudioIn.Clip c = AudioIn.Clip.join(more);
                VoiceStore.write(v.more(), Wav.write(c.x, c.rate, 16, 1, false));
                v.moreText = words.toString();
                v.forget();   // 한 구간만으로 뽑아 둔 것은 버리고 다음에 모두 들려준다
            }
            // 고품질 모델이 음색을 뽑을 때 쓴다. 1분이면 충분하다
            AudioIn.Clip most = whole.cut(0, 60);
            VoiceStore.write(v.whole(), Wav.write(most.x, most.rate, 16, 1, false));
            app.voices.saveInfo(v);
        }, () -> {
            clip = null;
            newName = newText = meaning = "";
            heardFrom = heardTo = -1;
            prefs.edit().putString("voice", got[0].id).apply();
            show(0);
            status("‘" + name + "’ 목소리를 만들었습니다" + (got[0].like > 0 ? String.format(Locale.ROOT, " · 닮은 정도 %.2f", got[0].like) : "")
                    + (made[0] > 1 ? " (" + made[0] + "곳 중 가장 닮은 구간)" : ""), Ui.OK);
        });
    }

    private static final String TEST = "어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.";

    private void drop(VoiceStore.Voice v) {
        app.engine.forgetVoice(v.id);
        app.voices.delete(v);
    }

    /** 이 목소리로 만들어 보고, 닮은 정도와 또렷함을 재는 일. what이 null이면 진행률을 따로 알리지 않는다. */
    private Closest.Maker maker(VoiceStore.Voice v, String text, String what, int kind) {
        return maker(v, text, what, kind, null);
    }

    /** orig는 일괄 더빙에서 바꿔 넣을 원본 대사. 그 말투를 따라가게 한다. */
    private Closest.Maker maker(VoiceStore.Voice v, String text, String what, int kind, Wav orig) {
        final int k = kindFor(v, kind);
        final Hq.Line hl = k == HQ && orig != null ? new Hq.Line(orig) : null;
        final Cb.Line cl = k == NATURAL && orig != null ? new Cb.Line(orig) : null;
        final int tone = tone();
        return new Closest.Maker() {
            @Override
            public float[] speak(double strength, long seed) throws Exception {
                try {
                    if (k == HQ && Hq.fresh(v)) app.hq.step = learning;
                    return k == NATURAL ? app.cb.speak(v, text, seed, cl, tone) : k == HQ ? app.hq.speak(v, text, seed, hl)
                            : app.engine.speak(v, text, seed, strength);
                } catch (Engine.Cancelled e) {
                    return null;
                }
            }

            @Override
            public double like(float[] pcm) throws Exception {
                return k == NATURAL ? app.cb.like(v, pcm, cl) : app.similarity.score(v, pcm, Engine.RATE);
            }

            @Override
            public double miss(float[] pcm) throws Exception {
                try {
                    return Closest.miss(text, app.asr.run(pcm, Engine.RATE, "ko").text);
                } catch (Engine.Cancelled e) {
                    return 1;   // 들어 보지 못한 것은 앞에서 고른 것을 밀어내지 못하게 한다
                }
            }

            @Override
            public void at(int i, int n, double best) {
                if (what != null && n > 1) progress(i, n, what + (Double.isNaN(best) ? "" : String.format(Locale.ROOT, " · 지금 최고 %.2f", best)));
            }

            @Override
            public boolean cancelled() { return cancelled; }
        };
    }

    private final Hq.Step learning = (i, n) -> progress(i, n, "처음 한 번만 한국어 발음을 익히는 중");

    private static final int FAST = 0, HQ = 1, NATURAL = 2;

    /** 목소리를 만들 모델을 고르는 단추. */
    private void enginePicker(LinearLayout c) {
        final int now = kindFor(chosen(), kind());
        LinearLayout r = ui.row();
        ui.cell(r, ui.button("빠른", now == FAST, v -> {
            VoiceStore.Voice x = chosen();
            if (x != null && x.lang.equals("ja")) toast("일본어 목소리에는 쓸 수 없어요");
            else choose(FAST);
        }), 1);
        ui.cell(r, ui.button("닮은", now == HQ, v -> choose(HQ)), 1);
        ui.cell(r, ui.button("자연스러운", now == NATURAL, v -> choose(NATURAL)), 1);
        ui.add(c, r, 10);
        ui.add(c, ui.note(now == FAST ? "금방 만들지만 덜 닮습니다." : now == HQ ? "목소리가 닮는 쪽입니다. 느립니다."
                : "한국어 발음이 가장 자연스럽습니다. 느립니다."), 4);
        if (now != NATURAL) return;
        LinearLayout f = ui.row();
        final int tone = tab != 2 && tone() == Cb.FOLLOW ? Cb.KOREAN : tone();
        for (int i = 0; i < Cb.TONE.length; i++) {
            if (i == Cb.FOLLOW && tab != 2) continue;   // 따라 할 원본이 없다
            final int k = i;
            ui.cell(f, ui.button(Cb.TONE[i], tone == i, v -> {
                if (k == Cb.MINE && !app.cb.mine().isFile()) { sampleTone(); return; }
                prefs.edit().putInt("tone", k).apply();
                show(tab);
            }), 1);
        }
        ui.add(c, ui.note("말투"), 10);
        ui.add(c, f, 4);
        ui.add(c, ui.note(tone == Cb.KOREAN ? "목소리는 그대로, 억양은 한국 사람처럼 말합니다." : tone == Cb.MINE ? "녹음해 둔 내 말투를 따라 말합니다. 실감 나게 녹음할수록 좋아요."
                : "원본 대사를 따라 합니다. 외국어 억양이 섞일 수 있어요."), 4);
        if (tone == Cb.MINE) ui.add(c, ui.button("내 말투 다시 녹음하기", false, v -> sampleTone()), 8);
    }

    private static final String TONE_TEXT = "아주 먼 옛날, 깊은 숲속에 무시무시한 용이 살고 있었지. 우와, 저것 좀 봐! 정말 엄청나게 크잖아? 쉿… 조용히 해. 지금 움직이면 우린 끝장이야!";

    /** 사용자의 말투 견본을 녹음한다. 목소리는 쓰지 않고 말투만 쓴다. */
    private void sampleTone() {
        record("이야기꾼처럼 실감 나게 읽어 주세요", TONE_TEXT, "목소리는 쓰지 않고 말투만 가져옵니다. 앞 6초가 가장 중요하니 처음부터 감정을 넣어 주세요.", k -> {
            float[] x = Dsp.trimSilence(k.x, k.rate, 0.05);
            if (x.length < 5 * k.rate) { status("너무 짧아요. 끝까지 읽어 주세요", Ui.WARN); return; }
            work("말투를 저장하는 중…", false, () -> VoiceStore.write(app.cb.mine(), Wav.write(x, k.rate, 16, 1, false)), () -> {
                prefs.edit().putInt("tone", Cb.MINE).apply();
                show(tab);
                status("내 말투를 저장했습니다", Ui.OK);
            });
        });
    }

    private void choose(int k) {
        if (k == HQ && !app.hq.installed() || k == NATURAL && !app.cb.installed()) {
            new AlertDialog.Builder(this).setTitle(k == HQ ? "닮은 모델이 필요해요" : "자연스러운 모델이 필요해요")
                    .setMessage("파일 2개(모두 " + (k == HQ ? "1.3GB" : "0.9GB") + ")를 한 번만 설치하면 됩니다. 만드는 데 훨씬 오래 걸려요.")
                    .setNegativeButton("나중에", null).setPositiveButton("설정으로 가기", (d, w) -> show(3)).show();
            return;
        }
        prefs.edit().putInt("kind", k).apply();
        show(tab);
    }

    private int kind() {
        int k = prefs.getInt("kind", prefs.getBoolean("hq", false) ? HQ : FAST);
        return k == HQ && app.hq.installed() || k == NATURAL && app.cb.installed() ? k : FAST;
    }

    /** 설치된 느린 모델. 없으면 FAST. */
    private int slow() {
        return app.cb.installed() ? NATURAL : app.hq.installed() ? HQ : FAST;
    }

    /** 이 목소리에 실제로 쓸 모델. 빠른 모델은 일본어 목소리를 못 쓴다. */
    private int kindFor(VoiceStore.Voice v, int kind) {
        return kind == FAST && v != null && v.lang.equals("ja") ? slow() : kind;
    }

    private int tone() {
        int t = prefs.getInt("tone", Cb.KOREAN);
        return t == Cb.MINE && !app.cb.mine().isFile() || t < 0 || t > 2 ? Cb.KOREAN : t;
    }

    /** 만들어 볼 세기들. 목소리를 만들 때 고른 세기를 중심으로 한다. */
    private static double[] strengths(VoiceStore.Voice v, int n) {
        double b = v.strength > 0 ? v.strength : 0.5;
        if (n == 1) return new double[]{b};
        double[] all = v.strength > 0 ? new double[]{b, b, Math.min(2, b * 1.4), b, Math.max(0.5, b * 0.75), Math.min(2, b * 1.4)}
                : new double[]{0.5, 1.0, 1.5, 0.75, 1.0, 1.5};
        return java.util.Arrays.copyOf(all, Math.min(n, all.length));
    }

    private void toggleRecord() {
        if (app.audioIn.isRecording()) {
            app.audioIn.stop();
            return;
        }
        if (busy) { toast("앞의 작업이 끝난 뒤에 해 주세요"); return; }
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO}, ASK_MIC);
            return;
        }
        player.stop();
        busy = true;
        final AudioIn.Clip[] got = new AudioIn.Clip[1];
        app.work(() -> {
            app.ui.postDelayed(() -> { if (tab == 0) show(0); }, 150);
            got[0] = app.audioIn.record(20, (s, p) -> app.ui.post(() -> {
                if (app.audioIn.isRecording()) status(String.format(Locale.ROOT, "녹음 중 %.1f초 %s", s,
                        p > 0.98 ? "· 소리가 너무 커요" : p < 0.02 ? "· 소리가 작아요" : ""), p > 0.98 ? Ui.WARN : Ui.ACCENT);
            }));
        }, e -> {
            busy = false;
            if (isDestroyed()) return;
            if (e != null) status(why(e), Ui.WARN);
            else {
                status("", Ui.MUTED);
                use(got[0]);
                return;
            }
            if (tab == 0) show(0);
        });
    }

    private void use(AudioIn.Clip k) {
        clip = k;
        newText = meaning = "";
        heardFrom = heardTo = -1;
        ranges = k.seconds() < 1 ? new ArrayList<>() : Phrases.candidates(k.x, k.rate);
        rangeAt = 0;
        cutFrom = 0;
        cutTo = Math.min(k.seconds(), 20);
        if (!ranges.isEmpty()) takeRange();
        show(0);
        // 소리를 읽는 작업이 끝난 표시까지 마친 다음에 받아쓴다
        app.ui.post(() -> { if (clip == k && !busy && k.seconds() >= 1 && !Dsp.looksLikeNoise(k.x)) hear(null); });
    }

    private void takeRange() {
        Phrases.Range r = ranges.get(rangeAt);
        cutFrom = Math.round(r.from * 10) / 10.0;
        cutTo = Math.min(clip.seconds(), Math.round(r.to * 10) / 10.0);
        newText = meaning = "";
        heardFrom = heardTo = -1;
    }

    /** 고른 구간을 받아써서 글 칸을 채운다. lang이 null이면 언어도 알아낸다. */
    private void hear(String lang) {
        if (clip == null) return;
        if (busy) { toast("앞의 작업이 끝난 뒤에 해 주세요"); return; }
        final AudioIn.Clip whole = clip, k = clip.cut(cutFrom, cutTo);
        final double from = cutFrom, to = cutTo;
        if (k.seconds() < 0.5 || k.seconds() > 28) { status("받아쓸 구간을 20초 이하로 골라 주세요", Ui.WARN); return; }
        player.stop();
        final Asr.Text[] t = new Asr.Text[1];
        show(0);
        work("말한 내용을 받아쓰는 중…", true, () -> t[0] = app.asr.run(k.x, k.rate, lang), () -> {
            if (clip != whole) return;
            newText = t[0].text;
            meaning = "";
            heardFrom = from;
            heardTo = to;
            String l = t[0].lang;
            boolean known = false;
            for (int i = 0; i < LANGS.length; i++) if (LANGS[i].equals(l)) { newLang = i; known = true; }
            if (tab == 0) show(0);
            if (!known) status("한국어, 영어, 일본어가 아닌 것 같습니다(" + l + "). 이 세 언어 녹음만 쓸 수 있어요", Ui.WARN);
            else if (newText.isEmpty()) status("말소리를 알아듣지 못했습니다. 다른 구간을 골라 보세요", Ui.WARN);
            else status("받아썼습니다. 들어 보고 틀린 단어만 고쳐 주세요", Ui.OK);
        });
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] p, int[] r) {
        super.onRequestPermissionsResult(code, p, r);
        if (code != ASK_MIC) return;
        if (r.length > 0 && r[0] == PackageManager.PERMISSION_GRANTED) {
            if (tab == 0) toggleRecord();
            else status("이제 다시 눌러 녹음해 주세요", Ui.OK);
        }
        else status("녹음하려면 휴대폰 설정에서 마이크 권한을 허용해 주세요. 파일 고르기는 권한 없이 됩니다", Ui.WARN);
    }

    // ---- 말하기 ----

    private VoiceStore.Voice chosen() {
        String id = prefs.getString("voice", "");
        List<VoiceStore.Voice> l = app.voices.list();
        for (VoiceStore.Voice v : l) if (v.id.equals(id)) return v;
        return l.isEmpty() ? null : l.get(0);
    }

    /** 목소리 고르기 단추. 목소리가 없으면 만들라고 안내하고 false. */
    private boolean voicePicker(LinearLayout c) {
        VoiceStore.Voice v = chosen();
        if (v == null) {
            c.addView(ui.title("목소리를 먼저 만들어 주세요"));
            ui.add(c, ui.button("목소리 만들기", true, x -> show(0)), 12);
            return false;
        }
        c.addView(ui.note("목소리"));
        ui.add(c, ui.button(v.name + "  ▾", false, x -> {
            List<VoiceStore.Voice> l = app.voices.list();
            String[] n = new String[l.size()];
            for (int i = 0; i < n.length; i++) n[i] = l.get(i).name;
            new AlertDialog.Builder(this).setTitle("목소리 고르기").setItems(n, (d, i) -> {
                prefs.edit().putString("voice", l.get(i).id).apply();
                spoken = null;
                show(tab);
            }).show();
        }), 6);
        return true;
    }

    private void speakPage() {
        if (needModel()) return;
        LinearLayout c = ui.card(page);
        if (!voicePicker(c)) return;
        EditText t = ui.field("이 목소리로 말할 문장. 영어나 일본어로 적으면 번역할 수 있어요", 4);
        t.setText(say);
        watch(t, s -> say = s);
        ui.add(c, t, 12);
        ui.add(c, ui.button("한국어로 번역", false, v -> {
            String en = say.trim();
            if (!Phrases.isJapanese(en) && !en.matches("(?s).*[A-Za-z].*")) { status("번역할 영어나 일본어 문장을 적어 주세요", Ui.WARN); return; }
            translate(en, ko -> { say = ko; if (tab == 1) show(1); });
        }), 10);
        enginePicker(c);
        CheckBox many = ui.check((kindFor(chosen(), kind()) != FAST ? "4" : "6") + "번까지 만들어 가장 닮은 것 고르기", manySpeak);
        many.setOnCheckedChangeListener((b, on) -> manySpeak = on);
        ui.add(c, many, 6);
        ui.add(c, ui.button("음성 만들기", true, v -> { seed = 0; speak(); }), 4);
        if (spoken == null) return;

        LinearLayout r = ui.card(page);
        r.addView(ui.title("결과"));
        WaveView wv = new WaveView(this, Ui.OK, 0xFF4A505B);
        wv.setLayoutParams(new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ui.px(64)));
        ui.add(r, wv, 8);
        wv.show(spoken);
        ui.add(r, ui.text(Similarity.text(likeness), 16, Double.isNaN(likeness) ? Ui.MUTED : likeness >= Similarity.CLOSE ? Ui.OK
                : likeness >= Similarity.FAIR ? Ui.TEXT : Ui.WARN), 8);
        if (!picked.isEmpty()) ui.add(r, ui.note(picked), 4);
        ui.add(r, ui.note(String.format(Locale.ROOT, "%.1f초 · 24kHz", spoken.length / (double) Engine.RATE)), 4);
        LinearLayout p = ui.row();
        VoiceStore.Voice v = chosen();
        ui.cell(p, ui.button("만든 음성", true, x -> player.play(spoken, Engine.RATE)), 1);
        ui.cell(p, ui.button("원본 녹음", false, x -> playReference(v)), 1);
        ui.add(r, p, 10);
        ui.add(r, ui.button("다른 느낌으로 다시 만들기", false, x -> { seed += 100; speak(); }), 8);
        ui.add(r, ui.button("WAV로 저장", false, x -> {
            pending = Wav.write(spoken, Engine.RATE, 16, 1, false);
            saveAs(SAVE, "voice.wav", "audio/x-wav");
        }), 8);
        ui.add(r, ui.button("게임 원본 WAV에 맞춰 저장", false, x -> pick(PICK_ORIGINAL, "*/*", false)), 8);
        ui.add(r, ui.note("원본 WAV를 고르면 같은 음질 규격, 음량, 길이로 맞춰 저장합니다."), 6);
    }

    private interface Got {
        void ko(String s);
    }

    private boolean needTranslator() {
        if (app.mt.installed()) return false;
        new AlertDialog.Builder(this).setTitle("번역 모델이 필요해요")
                .setMessage("번역 모델 파일(1.4GB)을 한 번만 설치하면 인터넷 없이 번역합니다. 와이파이에서 받아 주세요.")
                .setNegativeButton("나중에", null).setPositiveButton("설정으로 가기", (d, w) -> show(3)).show();
        return true;
    }

    private void translate(String en, Got g) {
        if (needTranslator()) return;
        final String[] ko = {""};
        work("번역하는 중…", true, () -> {
            app.asr.close();
            app.hq.close();
            app.cb.close();
            app.engine.close();
            ko[0] = app.mt.korean(en);
        }, () -> {
            if (ko[0].isEmpty()) status("번역하지 못했습니다. 문장을 나누어 다시 해 보세요", Ui.WARN);
            else {
                g.ko(ko[0]);
                status("번역했습니다. 어색하면 고쳐 주세요", Ui.OK);
            }
        });
    }

    private void speak() {
        String text = say.trim();
        VoiceStore.Voice v = chosen();
        if (text.isEmpty()) { status("말할 문장을 적어 주세요", Ui.WARN); return; }
        if (v == null) return;
        player.stop();
        final Closest.Take[] got = new Closest.Take[1];
        final int kind = kindFor(v, kind());
        if (v.lang.equals("ja") && kind == FAST) { choose(NATURAL); return; }
        final double[] st = strengths(v, !manySpeak ? 1 : kind != FAST ? 4 : 6);
        final long s = seed;
        if (!busy) workKind = kind;
        work(kind == HQ && Hq.fresh(v) ? "처음 한 번만 한국어 발음을 익히는 중…" : "음성을 만드는 중…", true, () -> {
            app.mt.close();
            if (kind != HQ) app.hq.close();
            if (kind != NATURAL) app.cb.close();
            app.hq.step = learning;
            got[0] = Closest.find(maker(v, text, "가장 닮은 것을 찾는 중", kind), st, s, kind != FAST ? Similarity.VERY : 0.80);
            if (got[0] == null) throw new Engine.Cancelled();
        }, () -> {
            spoken = got[0].pcm;
            likeness = got[0].like;
            picked = got[0].tried > 1 ? String.format(Locale.ROOT, "%d번 만들어 골랐어요 · 첫 번째는 %.2f", got[0].tried, got[0].first) : "";
            if (tab == 1) show(1);
            player.play(spoken, Engine.RATE);
        });
    }

    // ---- 일괄 더빙 ----

    private static final int ROWS = 12;

    private void batchPage() {
        if (album != null) {
            listenPage();
            return;
        }
        if (needModel()) return;
        final Draft d = app.draft;
        if (d != null && draftOpen) {
            draftPage(d);
            return;
        }
        final Narration na = d == null ? null : app.narration;
        if (d == null) gameCard();
        LinearLayout f = ui.card(page);
        if (na != null) {
            f.addView(ui.title("드래곤즈 크라운 해설 · " + na.name()));
            ui.add(f, ui.note("음성 " + d.items.size() + "개. 한국어 대사는 게임의 정식 자막으로 채웠습니다."), 6);
            ui.add(f, ui.button("다른 해설이나 ZIP 고르기", false, v -> {
                saveDraft();
                app.draft = null;
                app.narration = null;
                batchResult = "";
                show(2);
            }), 10);
        } else {
            f.addView(ui.title("1. 음성 ZIP"));
            ui.add(f, ui.button(d == null ? "ZIP 고르기" : app.zipName, false, v -> pick(PICK_ZIP, "*/*", false)), 10);
            ui.add(f, ui.note(d == null ? "영어나 일본어 WAV가 든 ZIP을 골라 주세요." : "WAV " + d.items.size() + "개"), 6);
        }
        if (d == null) {
            listenCard();
            cpkCard();
            return;
        }

        int hear = 0, tr = 0, ko = 0, silent = 0;
        for (Draft.Item t : d.items) {
            if (t.toHear()) hear++;
            else if (t.toTranslate()) tr++;
            if (!t.ko.isEmpty()) ko++;
            else if (t.note.equals(Draft.SILENT)) silent++;
        }
        LinearLayout s = ui.card(page);
        s.addView(ui.title(na != null ? "한국어 대본" : "2. 한국어 대본"));
        ui.add(s, ui.note("한국어 대사 " + ko + "개" + (silent > 0 ? " · 말소리 없음 " + silent + "개" : "")
                + (hear + tr > 0 ? " · 남은 것 " + (hear + tr) + "개" : "")), 6);
        if (hear + tr > 0) {
            if (hear > 0) {
                ui.add(s, ui.note("원본이 말하는 언어"), 10);
                LinearLayout lr = ui.row();
                for (int i = 1; i < LANGS.length; i++) {
                    final String l = LANGS[i];
                    ui.cell(lr, ui.button(LANG_NAMES[i], l.equals(source()), v -> { prefs.edit().putString("source", l).apply(); show(2); }), 1);
                }
                ui.add(s, lr, 6);
            }
            ui.add(s, ui.button(ko > 0 ? "이어서 자동 번역" : "듣고 자동 번역", true, v -> auto()), 10);
            ui.add(s, ui.note("대사를 받아쓰고 한국어로 옮겨 대본을 채웁니다. 취소해도 다시 누르면 이어집니다. 하는 동안 앱을 켜 두세요."), 6);
        }
        ui.add(s, ui.button("대사 보고 고치기", hear + tr == 0 && na == null, v -> { draftOpen = true; draftPage = 0; show(2); }), 8);
        LinearLayout sr = ui.row();
        ui.cell(sr, ui.button("대본 불러오기", false, v -> pick(PICK_SCRIPT, "*/*", false)), 1);
        ui.cell(sr, ui.button("대본 저장", false, v -> {
            pending = d.toTsv();
            saveAs(SAVE, "대본.tsv", "text/tab-separated-values");
        }), 1);
        ui.add(s, sr, 8);

        LinearLayout o = ui.card(page);
        o.addView(ui.title(na != null ? "더빙" : "3. 더빙"));
        if (na != null) {
            for (int[] line : new int[][]{{CLOUD, PHONE}, {BRING, CLONE}}) {
                LinearLayout w = ui.row();
                for (int k : line) ui.cell(w, ui.button(WAY[k], way() == k, v -> { prefs.edit().putInt("way", k).apply(); show(2); }), 1);
                ui.add(o, w, 8);
            }
            ui.add(o, ui.note(WAY_NOTE[way()]), 6);
            if (way() != CLONE) {
                if (way() == PHONE) phonePicker(o);
                else if (way() == CLOUD) cloudPicker(o);
                else bringButtons(o, na, d);
                narrationButtons(o, na, d);
                return;
            }
        }
        if (!voicePicker(o)) return;
        ui.add(o, ui.note("대본에서 목소리를 따로 고른 줄은 그 목소리로 만듭니다."), 6);
        enginePicker(o);
        if (na != null) {
            narrationButtons(o, na, d);
            return;
        }
        CheckBox ex = ui.check("원본과 똑같은 길이로 맞추기", exact);
        ex.setOnCheckedChangeListener((b, on) -> exact = on);
        ui.add(o, ex, 6);
        CheckBox kp = ui.check("대사가 없는 파일은 원본 그대로 넣기", keep);
        kp.setOnCheckedChangeListener((b, on) -> keep = on);
        ui.add(o, kp, 0);
        CheckBox mb = ui.check("대사마다 3번까지 만들어 가장 닮은 것 고르기 (느림)", manyBatch);
        mb.setOnCheckedChangeListener((b, on) -> manyBatch = on);
        ui.add(o, mb, 0);
        TextView go = ui.button("더빙 시작", hear + tr == 0, v -> saveAs(SAVE_BATCH, "더빙_" + app.zipName, "application/zip"));
        Ui.enable(go, ko > 0);
        ui.add(o, go, 10);
        ui.add(o, ui.note("도중에 취소하거나 앱이 꺼져도, 같은 ZIP과 대본으로 다시 시작하면 이어서 합니다. 하는 동안 앱을 켜 두세요."), 8);
        resultCard();
        listenCard();
    }

    private void resultCard() {
        if (batchResult.isEmpty()) return;
        LinearLayout r = ui.card(page);
        r.addView(ui.title("결과"));
        ui.add(r, ui.text(batchResult, 15, Ui.TEXT), 6);
    }

    /** 대사를 한 화면에 몇 개씩 보며 고친다. */
    private void draftPage(Draft d) {
        int pages = (d.items.size() + ROWS - 1) / ROWS;
        draftPage = Math.max(0, Math.min(draftPage, pages - 1));
        ui.add(page, ui.button("‹ 일괄 더빙으로", false, v -> { saveDraft(); draftOpen = false; show(2); }), 8);
        ui.add(page, ui.note("비워 둔 줄(비명, 웃음, 효과음 등)은 더빙하지 않고 원본을 그대로 씁니다."), 10);
        List<VoiceStore.Voice> voices = app.voices.list();
        for (int i = draftPage * ROWS; i < Math.min(d.items.size(), (draftPage + 1) * ROWS); i++) {
            final Draft.Item t = d.items.get(i);
            LinearLayout c = ui.card(page);
            c.addView(ui.text(t.file + (t.seconds > 0 ? String.format(Locale.ROOT, " · %.1f초", t.seconds) : ""), 14, Ui.MUTED));
            if (!t.en.isEmpty()) ui.add(c, ui.text(t.en, 15, Ui.TEXT), 6);
            else if (!t.note.isEmpty()) ui.add(c, ui.text(t.note, 14, Ui.WARN), 6);
            EditText e = ui.field("한국어 대사", 2);
            e.setText(t.ko);
            TextView big = ui.text("원본보다 길어요. 줄이면 더 자연스러워요.", 14, Ui.WARN);
            big.setVisibility(t.tooLong() && app.narration == null ? View.VISIBLE : View.GONE);
            watch(e, x -> { t.ko = x.replaceAll("\\s+", " ").trim(); big.setVisibility(t.tooLong() && app.narration == null ? View.VISIBLE : View.GONE); });
            ui.add(c, e, 8);
            ui.add(c, big, 6);
            LinearLayout r = ui.row();
            ui.cell(r, ui.button("원본 듣기", false, v -> playOriginal(t.file)), 1);
            final Narration na = app.narration;
            if (na != null) {
                if (na.made.containsKey(t.file)) ui.cell(r, ui.button("더빙 듣기", true, v -> playMade(t.file)), 1);
                ui.cell(r, ui.button(na.made.containsKey(t.file) ? "다시" : "만들기", false, v -> redo(t)), 1);
                ui.add(c, r, 8);
                LinearLayout r2 = ui.row();
                ui.cell(r2, ui.button(na.own(t.file) ? "다시 말하기" : "직접 말하기", false, v -> act(t)), 1);
                ui.cell(r2, ui.button(na.brought(t.file) ? "파일 바꾸기" : "파일 넣기", false, v -> { lineFor = t.file; pick(PICK_LINE, "*/*", false); }), 1);
                ui.add(c, r2, 8);
                continue;
            }
            if (voices.size() > 1) ui.cell(r, ui.button((t.voice.isEmpty() ? "기본 목소리" : t.voice) + "  ▾", false, v -> {
                String[] n = new String[voices.size() + 1];
                n[0] = "기본 목소리";
                for (int k = 1; k < n.length; k++) n[k] = voices.get(k - 1).name;
                new AlertDialog.Builder(this).setTitle("이 대사의 목소리").setItems(n, (x, k) -> {
                    t.voice = k == 0 ? "" : n[k];
                    ((TextView) v).setText(n[k] + "  ▾");
                }).show();
            }), 1);
            ui.add(c, r, 8);
        }
        LinearLayout r = ui.row();
        TextView back = ui.button("이전", false, v -> turn(-1)), next = ui.button("다음", false, v -> turn(1));
        Ui.enable(back, draftPage > 0);
        Ui.enable(next, draftPage < pages - 1);
        ui.cell(r, back, 1);
        TextView at = ui.note((draftPage + 1) + " / " + pages);
        at.setGravity(Gravity.CENTER);
        ui.cell(r, at, 1);
        ui.cell(r, next, 1);
        ui.add(page, r, 14);
    }

    private void turn(int by) {
        saveDraft();
        draftPage += by;
        show(2);
        ((ScrollView) page.getParent()).scrollTo(0, 0);
    }

    private void saveDraft() {
        final Draft d = app.draft;
        if (d == null || busy) return;
        try {
            d.save();
        } catch (IOException e) {
            status(why(e), Ui.WARN);
        }
    }

    private void playOriginal(String file) {
        final File z = app.zip;
        final Wav[] w = new Wav[1];
        player.stop();
        work("소리를 꺼내는 중…", false, () -> {
            if (!z.isFile()) throw new IOException("임시 파일이 지워졌습니다. ZIP을 다시 골라 주세요");
            try (Batch.Source s = new Batch.Source(z)) {
                w[0] = s.wav(file);
            }
        }, () -> player.play(w[0].mono, w[0].sampleRate));
    }

    private String source() {
        return prefs.getString("source", "en");
    }

    // ---- 드래곤즈 크라운 해설 ----

    private final Map<String, Uri> gameParts = new java.util.TreeMap<>(String.CASE_INSENSITIVE_ORDER);
    private boolean manyLines;

    private static boolean korean(String name) {
        return name.toUpperCase(Locale.ROOT).contains("_CK");
    }

    /** DRACRO.CPK(korean이 false)나 DRACRO_CK.CPK 조각들. 이름 순서대로다. */
    private List<Uri> parts(boolean korean) {
        List<Uri> l = new ArrayList<>();
        for (Map.Entry<String, Uri> e : gameParts.entrySet()) if (korean(e.getKey()) == korean) l.add(e.getValue());
        return l;
    }

    private void gameCard() {
        LinearLayout c = ui.card(page);
        c.addView(ui.title("드래곤즈 크라운 해설 더빙"));
        ui.add(c, ui.note("일본어 해설을 그 목소리 그대로 한국어로 바꿉니다. 게임 파일 DRACRO.CPK와 DRACRO_CK.CPK를 함께 골라 주세요. 저장 공간이 1.5GB쯤 필요해요."), 6);
        if (Narration.exists(Narrator.dir(app))) ui.add(c, ui.button("하던 해설 이어서 하기", true, v -> openNarration(0)), 10);
        ui.add(c, ui.button("게임 파일 고르기", !Narration.exists(Narrator.dir(app)), v -> pick(PICK_GAME, "*/*", true)), 10);
        if (!gameParts.isEmpty()) ui.add(c, ui.note((parts(false).isEmpty() ? "아직 없음: DRACRO.CPK" : "DRACRO.CPK 고름") + "\n"
                + (parts(true).isEmpty() ? "아직 없음: DRACRO_CK.CPK" : "DRACRO_CK.CPK 고름")), 8);
    }

    private void pickedGame(List<Uri> us) {
        for (Uri u : us) {
            String n = Files.name(this, u);
            if (n.toUpperCase(Locale.ROOT).contains("CPK")) gameParts.put(n, u);
        }
        show(2);
        if (parts(false).isEmpty() || parts(true).isEmpty()) {
            status((parts(true).isEmpty() ? "DRACRO_CK.CPK" : "DRACRO.CPK") + "도 골라 주세요", Ui.WARN);
            return;
        }
        new AlertDialog.Builder(this).setTitle("누구의 해설을 더빙할까요?").setItems(Narration.NAMES, (d, i) ->
                new AlertDialog.Builder(this).setTitle(Narration.NAMES[i] + " 해설")
                        .setMessage("성우의 목소리를 복제해 만든 음성은 혼자 즐기는 용도로만 쓰고, 허락 없이 공개하거나 팔지 않아야 합니다.")
                        .setNegativeButton("취소", null)
                        .setPositiveButton("그렇게 할게요", (x, w) -> openNarration(Narration.IDS[i])).show()).show();
    }

    /** id가 0이면 전에 풀어 둔 해설을 이어서 연다. */
    private void openNarration(int id) {
        final File dir = Narrator.dir(app);
        final Narration[] n = new Narration[1];
        final Draft[] d = new Draft[1];
        final VoiceStore.Voice[] v = new VoiceStore.Voice[1];
        player.stop();
        work("해설을 여는 중…", true, () -> {
            app.draft = null;
            app.narration = null;
            if (id != 0) {
                if (getFilesDir().getUsableSpace() < 1200L << 20) throw new IOException("저장 공간이 모자랍니다. 1.5GB쯤 비워 주세요");
                withCpk(parts(false), s -> withCpk(parts(true), k -> {
                    if (!Narration.prepare(s, k, id, dir, telling())) throw new Engine.Cancelled();
                }));
            }
            n[0] = new Narration(dir);
            d[0] = Draft.open(n[0].zip(), new File(getFilesDir(), "drafts"));
            n[0].fill(d[0]);
            if (slow() != FAST) v[0] = Narrator.voice(app, n[0], d[0], telling());   // 복제에 쓸 모델이 없으면 폰 목소리나 파일만 쓴다
        }, () -> {
            app.narration = n[0];
            app.zip = n[0].zip();
            app.zipName = "해설 " + n[0].name() + ".zip";
            app.draft = d[0];
            if (v[0] != null) prefs.edit().putString("voice", v[0].id).putInt("kind", kind() == FAST ? slow() : kind()).apply();
            batchResult = "";
            draftOpen = false;
            show(2);
            status("준비됐습니다. 처음 5줄부터 만들어 들어 보세요", Ui.OK);
        });
    }

    private void narrationButtons(LinearLayout o, Narration n, Draft d) {
        java.util.Set<String> first = new java.util.LinkedHashSet<>();
        int all = 0;
        for (Draft.Item t : d.items) {
            if (t.ko.isEmpty()) continue;
            all++;
            if (first.size() < 5) first.add(t.file);
        }
        if (way() == CLONE) {
            CheckBox mb = ui.check("대사마다 3번까지 만들어 가장 닮은 것 고르기 (느림)", manyLines);
            mb.setOnCheckedChangeListener((b, on) -> manyLines = on);
            ui.add(o, mb, 6);
        }
        ui.add(o, ui.note("만든 대사 " + n.made.size() + " / " + all), 8);
        if (!n.made.isEmpty()) ui.add(o, ui.button("▶  만든 대사 이어 듣기", true, v -> listenMade()), 8);
        if (way() != BRING && (way() != CLOUD || Typecast.hasKey(this))) {
            ui.add(o, ui.button("처음 5줄만 먼저 만들기", n.made.isEmpty(), v -> narrate(first, false)), 8);
            ui.add(o, ui.button("전체 만들기", false, v -> narrate(null, false)), 8);
            ui.add(o, ui.note(way() != CLONE ? "직접 말한 대사와 파일로 넣은 대사는 바꾸지 않습니다. 멈춰도 다시 누르면 이어집니다."
                    : "전체는 몇 시간이 걸립니다. 충전기를 꽂고 앱을 켜 두세요. 멈춰도 다시 누르면 이어집니다. 마음에 안 드는 줄은 ‘대사 보고 고치기’에서 그 줄만 다시 만들 수 있어요."), 8);
        }
        resultCard();
        if (n.made.isEmpty()) {
            listenCard();
            return;
        }
        LinearLayout c = ui.card(page);
        c.addView(ui.title("게임에 넣기"));
        ui.add(c, ui.note("만든 대사는 한국어로, 나머지는 일본어 그대로 담습니다. 넣는 방법은 ZIP 안에 적혀 있어요."), 6);
        ui.add(c, ui.button("스위치 모드로 저장", true, v -> saveAs(SAVE_MOD, "드래곤즈크라운_해설_" + n.name().replace(" ", "") + ".zip", "application/zip")), 10);
        listenCard();
    }

    /** 해설을 만든다. only가 null이면 모두. again이면 전에 만든 것이 있어도 다시 만든다. */
    private void narrate(java.util.Set<String> only, boolean again) {
        final Narration n = app.narration;
        final Draft d = app.draft;
        final VoiceStore.Voice base = chosen();
        if (n == null || d == null) return;
        if (way() == CLOUD) { cloud(n, d, only, again, 0); return; }
        final boolean phone = way() != CLONE;
        final PhoneVoice.Kind pk = PhoneVoice.Kind.of(prefs.getString("phoneVoice", null));
        if (phone && pk == null) { findPhoneVoices(); return; }
        if (!phone && base == null) { show(0); return; }
        final int kind = phone ? FAST : kindFor(base, kind());
        if (!phone && base.lang.equals("ja") && kind == FAST) { choose(NATURAL); return; }
        if (!busy) workKind = kind;
        final float rate = phoneRate();
        final Batch.Options o = new Batch.Options();
        o.exactLength = false;
        o.tries = manyLines && !phone ? 3 : 1;
        if (only == null) {
            only = new java.util.HashSet<>();
            for (Draft.Item t : d.items) if (!t.ko.isEmpty() && !n.kept(t.file)) only.add(t.file);
        }
        o.only = only;
        o.again = again;
        o.made = n::keep;
        halt = null;
        final Batch.Report[] rep = new Batch.Report[1];
        player.stop();
        work("준비하는 중…", true, () -> {
            if (!n.zip().isFile()) throw new IOException("풀어 둔 해설이 없습니다. 게임 파일을 다시 골라 주세요");
            d.save();
            if (phone) {
                readyFor(FAST);
                Script sc = Script.parse(d.toTsv());
                try (PhoneVoice p = PhoneVoice.open(this, pk, Locale.KOREAN, rate)) {
                    speaking = p;
                    rep[0] = Batch.run(n.zip(), sc, phoneSynth(p, pk, rate), o, Narrator.phone(app), null, telling());
                } finally {
                    speaking = null;
                }
                return;
            }
            readyFor(kind);
            Script sc = Script.parse(d.toTsv());
            rep[0] = Batch.run(n.zip(), sc, synth(base, kind, again ? 3 : o.tries, again ? System.currentTimeMillis() & 0xFFFFFF : 0), o,
                    Narrator.made(app), null, telling());
        }, () -> finished(rep[0], again));
    }

    /** 타입캐스트 쪽 사정으로 멈춘 까닭. */
    private volatile String halt;

    private void finished(Batch.Report r, boolean again) {
        StringBuilder t = new StringBuilder("이번에 만든 대사 " + r.made + "개");
        if (r.reused > 0) t.append(", 전에 만든 것 ").append(r.reused).append("개");
        if (r.scored > 0) t.append(String.format(Locale.ROOT, "\n닮은 정도 평균 %.2f", r.sum / r.scored));
        if (r.low > 0) t.append("\n다른 목소리에 가까운 대사 ").append(r.low).append("개");
        if (r.failed > 0) t.append("\n실패 ").append(r.failed).append("개: ").append(r.rows.stream().filter(x -> x.contains("\t실패\t")).findFirst().orElse("").replaceAll("\t+", " "));
        batchResult = t.toString();
        show(2);
        if (r.failed > 0 && r.made + r.reused == 0) status("만들지 못했습니다", Ui.WARN);
        else if (r.cancelled && halt != null) status(halt, Ui.WARN);
        else if (r.cancelled) status("멈췄습니다. 만든 것은 남아 있으니 다시 누르면 이어집니다", Ui.WARN);
        else status(again ? "만들었습니다. ‘더빙 듣기’로 들어 보세요" : "다 만들었습니다. ‘대사 보고 고치기’에서 들어 보세요", Ui.OK);
    }

    // 해설을 누구의 목소리로 만들지
    private static final int CLONE = 0, PHONE = 1, BRING = 2, CLOUD = 3;
    private static final String[] WAY = {"성우 복제", "폰 목소리", "파일 넣기", "타입캐스트"};
    private static final String[] WAY_NOTE = {
            "일본 성우의 목소리로 한국어를 말합니다. AI 느낌이 남을 수 있어요.",
            "폰에 들어 있는 한국어 목소리가 읽습니다. 무료이고 인터넷이 필요 없습니다.",
            "다른 앱이나 사이트에서 만든 한국어 음성을 가져와 대사마다 넣습니다.",
            "타입캐스트의 한국어 목소리가 문맥에 맞는 감정으로 읽습니다. 인터넷이 필요하고, 한국어 대사 글만 보냅니다."};
    private static final String[] RATE_NAMES = {"천천히", "보통", "빠르게"};
    private static final float[] RATES = {0.85f, 1f, 1.15f};
    private volatile PhoneVoice speaking;

    private int way() {
        return Math.max(0, Math.min(3, prefs.getInt("way", PHONE)));
    }

    private float phoneRate() {
        return RATES[Math.max(0, Math.min(2, prefs.getInt("phoneRate", 1)))];
    }

    private List<Typecast.Voice> cloudVoices;
    private long cloudLeft = -1;

    private void cloudPicker(LinearLayout o) {
        if (!Typecast.hasKey(this)) {
            ui.add(o, ui.note("타입캐스트에 가입하면 나오는 API 키를 한 번만 넣으면 됩니다. 무료 요금제로 시작할 수 있어요."), 8);
            ui.add(o, ui.button("1. 키 만들러 가기", false, v -> open(Typecast.CONSOLE)), 8);
            ui.add(o, ui.button("2. 키 넣기", true, v -> askKey()), 8);
            return;
        }
        Typecast.Voice k = Typecast.Voice.of(prefs.getString("cloudVoice", null));
        ui.add(o, ui.button(k == null ? "목소리 고르기" : k.name + "  ▾", k == null, v -> cloudVoices()), 8);
        rateRow(o);
        if (cloudLeft >= 0) ui.add(o, ui.note(String.format(Locale.ROOT, "남은 크레딧 %,d (한 글자에 1)", cloudLeft)), 8);
        ui.add(o, ui.button("API 키 바꾸기", false, v -> askKey()), 8);
    }

    private void askKey() {
        final EditText e = ui.field("여기에 키를 붙여 넣으세요", 1);
        e.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD);
        LinearLayout box = new LinearLayout(this);
        int p = Math.round(20 * getResources().getDisplayMetrics().density);
        box.setPadding(p, p / 2, p, 0);
        box.addView(e, new LinearLayout.LayoutParams(-1, -2));
        AlertDialog.Builder b = new AlertDialog.Builder(this).setTitle("타입캐스트 API 키").setView(box)
                .setMessage("키는 이 폰에만 잠가서 저장합니다. 다른 사람에게 보여 주지 마세요.").setNegativeButton("취소", null)
                .setPositiveButton("저장", (x, w) -> {
                    final String key = e.getText().toString().trim();
                    if (!Typecast.looksLikeKey(key)) { status("키가 아닌 것 같습니다. 다시 복사해 주세요", Ui.WARN); return; }
                    final Typecast t = new Typecast(key);
                    work("키를 확인하는 중…", false, () -> {
                        t.check();
                        Typecast.saveKey(this, key);
                    }, () -> {
                        cloudLeft = t.left;
                        cloudVoices = null;
                        show(2);
                        status("연결했습니다. 목소리를 골라 주세요", Ui.OK);
                    });
                });
        if (Typecast.hasKey(this)) b.setNeutralButton("키 지우기", (x, w) -> {
            try {
                Typecast.saveKey(this, null);
            } catch (IOException ignored) {
                // 지우기는 실패하지 않는다
            }
            cloudLeft = -1;
            show(2);
        });
        b.show();
    }

    private void cloudVoices() {
        if (cloudVoices != null) { cloudSex(); return; }
        final List<Typecast.Voice> l = new ArrayList<>();
        work("목소리 목록을 받는 중…", false, () -> l.addAll(Typecast.open(this).voices()), () -> {
            if (l.isEmpty()) { status("쓸 수 있는 목소리가 없습니다", Ui.WARN); return; }
            cloudVoices = l;
            cloudSex();
        });
    }

    private void cloudSex() {
        new AlertDialog.Builder(this).setTitle("어떤 목소리를 찾으세요?").setItems(new String[]{"여자 목소리", "남자 목소리", "전체"}, (x, i) -> {
            List<Typecast.Voice> l = new ArrayList<>();
            for (Typecast.Voice v : cloudVoices) if (i == 2 || v.female == (i == 0)) l.add(v);
            cloudList(l);
        }).show();
    }

    private void cloudList(List<Typecast.Voice> l) {
        if (l.isEmpty()) { status("그런 목소리가 없습니다", Ui.WARN); return; }
        String[] n = new String[l.size()];
        for (int i = 0; i < n.length; i++) n[i] = l.get(i).name + (l.get(i).about.isEmpty() ? "" : "\n" + l.get(i).about);
        new AlertDialog.Builder(this).setTitle("누르면 들려드려요").setItems(n, (x, i) -> {
            final Typecast.Voice v = l.get(i);
            final AudioIn.Clip[] k = new AudioIn.Clip[1];
            player.stop();
            work("미리 듣기를 받는 중…", false, () -> {
                if (v.preview.isEmpty()) return;
                File f = new File(getCacheDir(), "preview.mp3");
                VoiceStore.write(f, Typecast.preview(v.preview));
                k[0] = AudioIn.load(this, Uri.fromFile(f));
            }, () -> {
                if (k[0] != null) player.play(k[0].x, k[0].rate);
                new AlertDialog.Builder(this).setTitle(v.name).setMessage(k[0] == null ? "미리 듣기가 없는 목소리입니다." : "이 목소리로 할까요?")
                        .setNegativeButton("다른 목소리", (a, b) -> { player.stop(); cloudList(l); })
                        .setPositiveButton("이 목소리로", (a, b) -> {
                            player.stop();
                            prefs.edit().putString("cloudVoice", v.save()).apply();
                            show(2);
                            status("처음 5줄부터 만들어 들어 보세요", Ui.OK);
                        }).show();
            });
        }).show();
    }

    /** 한 줄만 다시 만든다. 타입캐스트면 감정을 고르게 한다. */
    private void redo(Draft.Item t) {
        final java.util.Set<String> one = java.util.Collections.singleton(t.file);
        if (way() != CLOUD || app.narration == null) { narrate(one, true); return; }
        new AlertDialog.Builder(this).setTitle("어떤 감정으로 읽을까요?").setItems(Typecast.MOODS, (x, i) -> cloud(app.narration, app.draft, one, true, i)).show();
    }

    /** 쓸 글자 수를 먼저 알려 주고 타입캐스트로 만든다. */
    private void cloud(Narration n, Draft d, java.util.Set<String> only, boolean again, int mood) {
        if (!Typecast.hasKey(this)) { askKey(); return; }
        final Typecast.Voice v = Typecast.Voice.of(prefs.getString("cloudVoice", null));
        if (v == null) { cloudVoices(); return; }
        final float tempo = phoneRate();
        final File dir = new File(getFilesDir(), mood == 0 ? Typecast.folder(v, tempo) : "narration-cloud-mood");
        final java.util.Set<String> files = new java.util.HashSet<>(), texts = new java.util.HashSet<>();
        int cost = 0;
        for (Draft.Item t : d.items) {
            if (t.ko.isEmpty() || (only == null ? n.kept(t.file) : !only.contains(t.file))) continue;
            files.add(t.file);
            File f = n.made.get(t.file);
            boolean have = !again && f != null && dir.equals(f.getParentFile());
            if (!have && texts.add(t.ko)) cost += t.ko.length();
        }
        if (files.isEmpty()) { status("만들 대사가 없습니다", Ui.OK); return; }
        final int need = cost;
        final Typecast[] tc = new Typecast[1];
        player.stop();
        work("남은 크레딧을 확인하는 중…", false, () -> (tc[0] = Typecast.open(this)).check(), () -> {
            cloudLeft = tc[0].left;
            show(2);
            new AlertDialog.Builder(this).setTitle(v.name + "(으)로 만들기")
                    .setMessage(String.format(Locale.ROOT, "대사 %d줄, 크레딧 약 %,d\n남은 크레딧 %,d", files.size(), need, cloudLeft)
                            + (need > cloudLeft ? "\n\n남은 만큼만 만들고 멈춥니다. 추가 요금은 생기지 않게 합니다." : ""))
                    .setNegativeButton("취소", null).setPositiveButton("만들기", (x, w) -> cloudRun(n, d, v, tempo, dir, files, again, mood)).show();
        });
    }

    private void cloudRun(Narration n, Draft d, Typecast.Voice v, float tempo, File dir, java.util.Set<String> files, boolean again, int mood) {
        final Batch.Options o = new Batch.Options();
        o.exactLength = false;
        o.tries = 1;
        o.only = files;
        o.again = again;
        o.made = n::keep;
        halt = null;
        final Batch.Report[] rep = new Batch.Report[1];
        final Typecast[] tc = new Typecast[1];
        // 앞뒤 대사를 함께 알려 주면 감정을 더 잘 짐작한다
        final Map<String, String[]> around = new HashMap<>();
        for (int i = 0; i < d.items.size(); i++) around.putIfAbsent(d.items.get(i).ko.trim(), new String[]{near(d, i, -1), near(d, i, 1)});
        work("준비하는 중…", true, () -> {
            if (!n.zip().isFile()) throw new IOException("풀어 둔 해설이 없습니다. 게임 파일을 다시 골라 주세요");
            d.save();
            readyFor(FAST);
            final Typecast t = tc[0] = Typecast.open(this);
            t.check();
            rep[0] = Batch.run(n.zip(), Script.parse(d.toTsv()), new Batch.Synth() {
                private int bad;

                @Override
                public float[] speak(String text, String voice, Wav orig) throws Exception {
                    if (cancelled) throw new Engine.Cancelled();
                    String[] a = around.getOrDefault(text.trim(), new String[]{"", ""});
                    try {
                        float[] y = t.speak(v, text, a[0], a[1], mood, tempo);
                        bad = 0;
                        return y;
                    } catch (Engine.Cancelled e) {
                        throw e;
                    } catch (Typecast.Stop e) {
                        halt = e.getMessage();
                        cancelled = true;
                        throw e;
                    } catch (IOException e) {
                        if (++bad >= 5) {   // 계속 안 되면 나머지도 안 된다
                            halt = "여러 줄이 잇달아 실패해 멈췄습니다. " + why(e);
                            cancelled = true;
                        }
                        throw e;
                    }
                }

                @Override
                public String voiceId(String voice) { return v.id + " " + v.model + " " + tempo + " " + mood; }

                @Override
                public double similarity(float[] speech, String voice) { return Double.NaN; }
            }, o, dir, null, telling());
        }, () -> {
            cloudLeft = tc[0].left;
            finished(rep[0], again);
        });
    }

    /** 바로 앞이나 뒤의 대사. 번호가 이어지지 않으면 다른 장면이므로 비운다. */
    private static String near(Draft d, int i, int step) {
        int k = i + step;
        if (k < 0 || k >= d.items.size()) return "";
        try {
            if (Integer.parseInt(number(d.items.get(k).file)) - Integer.parseInt(number(d.items.get(i).file)) != step) return "";
        } catch (NumberFormatException e) {
            return "";
        }
        String s = d.items.get(k).ko;
        return s.length() > 2000 ? "" : s;
    }

    private void phonePicker(LinearLayout o) {
        PhoneVoice.Kind k = PhoneVoice.Kind.of(prefs.getString("phoneVoice", null));
        ui.add(o, ui.button(k == null ? "폰 목소리 고르기" : k.label + "  ▾", k == null, v -> findPhoneVoices()), 8);
        rateRow(o);
    }

    private void rateRow(LinearLayout o) {
        LinearLayout r = ui.row();
        for (int i = 0; i < RATES.length; i++) {
            final int x = i;
            ui.cell(r, ui.button(RATE_NAMES[i], RATES[i] == phoneRate(), v -> {
                prefs.edit().putInt("phoneRate", x).apply();
                show(2);
            }), 1);
        }
        ui.add(o, r, 8);
    }

    private void findPhoneVoices() {
        final List<PhoneVoice.Kind> l = new ArrayList<>();
        work("폰의 목소리를 찾는 중…", false, () -> l.addAll(PhoneVoice.list(this, Locale.KOREAN)), () -> {
            if (l.isEmpty()) {
                new AlertDialog.Builder(this).setTitle("한국어 목소리가 없어요")
                        .setMessage("폰 설정의 ‘텍스트 음성 변환’에서 한국어 음성 데이터를 먼저 받아 주세요.").setNegativeButton("닫기", null)
                        .setPositiveButton("설정 열기", (x, w) -> {
                            try {
                                startActivity(new Intent("com.android.settings.TTS_SETTINGS"));
                            } catch (android.content.ActivityNotFoundException e) {
                                toast("설정에서 ‘텍스트 음성 변환’을 찾아 주세요");
                            }
                        }).show();
                return;
            }
            String[] n = new String[l.size()];
            for (int i = 0; i < n.length; i++) n[i] = l.get(i).label;
            new AlertDialog.Builder(this).setTitle("고르면 들려드려요").setItems(n, (x, i) -> {
                prefs.edit().putString("phoneVoice", l.get(i).id()).apply();
                show(2);
                tryPhone(l.get(i));
            }).show();
        });
    }

    private void tryPhone(PhoneVoice.Kind k) {
        final float[][] y = new float[1][];
        final float rate = phoneRate();
        player.stop();
        work("들려드릴 소리를 만드는 중…", false, () -> {
            try (PhoneVoice p = PhoneVoice.open(this, k, Locale.KOREAN, rate)) {
                y[0] = p.speak("그대는 낡은 여관의 문을 열고 들어섰다. 이런, 열쇠를 잃어버렸군. 이제 어쩌면 좋지?");
            }
        }, () -> {
            player.play(y[0], Engine.RATE);
            status("마음에 안 들면 목소리를 다시 골라 보세요", Ui.OK);
        });
    }

    private Batch.Synth phoneSynth(PhoneVoice p, PhoneVoice.Kind k, float rate) {
        return new Batch.Synth() {
            @Override
            public float[] speak(String text, String voice, Wav orig) throws Exception {
                if (cancelled) throw new Engine.Cancelled();
                return p.speak(text);
            }

            @Override
            public String voiceId(String voice) { return k.engine + " " + k.voice + " " + rate; }

            @Override
            public double similarity(float[] speech, String voice) { return Double.NaN; }
        };
    }

    /** 다른 곳에서 만들 대사를 복사하고, 만든 파일을 가져온다. */
    private void bringButtons(LinearLayout o, Narration n, Draft d) {
        List<String> copied = copied();
        ui.add(o, ui.note("1. 대사를 복사해 음성 만드는 곳에 붙여 넣습니다."), 10);
        LinearLayout r = ui.row();
        for (int k : new int[]{5, 20}) ui.cell(r, ui.button("다음 " + k + "줄 복사", copied.isEmpty() && k == 5, v -> copyLines(n, d, k)), 1);
        ui.add(o, r, 6);
        ui.add(o, ui.note((copied.isEmpty() ? "" : "복사한 대사: " + number(copied.get(0)) + " ~ " + number(copied.get(copied.size() - 1)) + " (" + copied.size() + "줄)\n")
                + "2. 만든 파일을 가져옵니다. 한 줄에 한 파일이 가장 정확하고, 이어서 읽은 파일 하나도 쉬는 곳에서 나눠 넣습니다."), 10);
        ui.add(o, ui.button("만든 파일 가져오기", !copied.isEmpty(), v -> pick(PICK_VOICES, "*/*", true)), 6);
    }

    private static String number(String file) {
        return file.replaceAll("(?i)\\.wav$", "");
    }

    private List<String> copied() {
        List<String> l = new ArrayList<>();
        for (String s : prefs.getString("copied", "").split("\n")) if (!s.isEmpty()) l.add(s);
        return l;
    }

    /** 아직 파일을 넣지 않은 대사를 앞에서부터 복사한다. */
    private void copyLines(Narration n, Draft d, int most) {
        StringBuilder text = new StringBuilder(), files = new StringBuilder();
        int k = 0;
        for (Draft.Item t : d.items) {
            if (k == most) break;
            if (t.ko.isEmpty() || n.brought(t.file) || n.own(t.file)) continue;
            text.append(k == 0 ? "" : "\n\n").append(t.ko);
            files.append(t.file).append('\n');
            k++;
        }
        if (k == 0) { status("넣을 대사가 남아 있지 않습니다", Ui.OK); return; }
        getSystemService(android.content.ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("대사", text));
        prefs.edit().putString("copied", files.toString()).apply();
        show(2);
        status(k + "줄을 복사했습니다. 음성을 만드는 곳에 붙여 넣으세요", Ui.OK);
    }

    /** 가져온 소리 하나. */
    private static final class Brought {
        final String name;
        final Uri uri;

        Brought(String name, Uri uri) {
            this.name = name;
            this.uri = uri;
        }
    }

    /** ZIP이 있으면 풀어서 소리 파일만 늘어놓는다. */
    private List<Brought> unpack(List<Uri> us) throws IOException {
        List<Brought> l = new ArrayList<>();
        File dir = new File(getCacheDir(), "brought");
        File[] old = dir.listFiles();
        if (old != null) for (File f : old) f.delete();
        dir.mkdirs();
        for (Uri u : us) {
            String name = Files.name(this, u);
            if (!name.toLowerCase(Locale.ROOT).endsWith(".zip")) {
                l.add(new Brought(name, u));
                continue;
            }
            File z = new File(getCacheDir(), "brought.zip");
            Files.copy(this, u, z);
            for (File f : Batch.extract(z, dir, ".*\\.(wav|mp3|m4a|aac|ogg|opus|flac)", 1000)) l.add(new Brought(f.getName().substring(5), Uri.fromFile(f)));
            z.delete();
        }
        l.sort((a, b) -> kr.voicecloneai.core.Match.NATURAL.compare(a.name, b.name));
        return l;
    }

    /** 가져온 파일을 대사에 넣는다. line이 있으면 그 줄에만 넣는다. */
    private void bring(List<Uri> us, String line) {
        final Narration n = app.narration;
        final Draft d = app.draft;
        if (n == null || d == null || us.isEmpty()) return;
        final List<String> copied = copied();
        final Map<String, File> put = new java.util.TreeMap<>();
        final boolean[] cutUp = new boolean[1];
        player.stop();
        work("가져온 소리를 읽는 중…", true, () -> {
            List<Brought> l = unpack(us);
            if (l.isEmpty()) throw new IOException("소리 파일이 없습니다");
            Map<String, String> say = new HashMap<>();
            for (Draft.Item t : d.items) say.put(t.file, t.ko);
            List<String> to = new ArrayList<>();
            if (line != null) {
                if (l.size() != 1) throw new IOException("이 줄에 넣을 파일 하나만 골라 주세요");
                to.add(line);
            } else {
                for (Brought b : l) to.add(kr.voicecloneai.core.Match.byNumber(b.name, say.keySet()));
                if (to.contains(null) || new java.util.HashSet<>(to).size() != to.size()) {
                    to.clear();
                    if (copied.isEmpty()) throw new IOException("어느 대사인지 알 수 없습니다. 먼저 대사를 복사하거나, 파일 이름에 대사 번호를 넣어 주세요");
                    if (l.size() == copied.size()) to.addAll(copied);
                    else if (l.size() > 1) throw new IOException("복사한 대사는 " + copied.size() + "줄인데 고른 파일은 " + l.size() + "개입니다. 수를 맞춰 주세요");
                }
            }
            try (Batch.Source src = new Batch.Source(n.zip())) {
                if (to.isEmpty()) {
                    // 이어서 읽은 파일 하나를 대사마다 나눈다
                    cutUp[0] = true;
                    AudioIn.Clip k = AudioIn.load(this, l.get(0).uri);
                    List<String> texts = new ArrayList<>();
                    for (String f : copied) texts.add(say.getOrDefault(f, ""));
                    List<int[]> p = kr.voicecloneai.core.Match.split(k.x, k.rate, texts);
                    for (int i = 0; i < p.size(); i++) put(n, src, copied.get(i), java.util.Arrays.copyOfRange(k.x, p.get(i)[0], p.get(i)[1]), k.rate, put);
                } else for (int i = 0; i < l.size(); i++) {
                    if (cancelled) throw new Engine.Cancelled();
                    progress(i, l.size(), l.get(i).name);
                    AudioIn.Clip k = AudioIn.load(this, l.get(i).uri);
                    put(n, src, to.get(i), k.x, k.rate, put);
                }
            }
        }, () -> {
            if (line == null) prefs.edit().remove("copied").apply();
            try {
                startListening(Album.of("방금 넣은 대사", put, lines()));
            } catch (IOException e) {
                show(2);
            }
            status(put.size() + "줄을 넣었습니다. " + (cutUp[0] ? "대사와 소리가 맞는지 들어 보세요" : "들어 보세요"), Ui.OK);
        });
    }

    private void put(Narration n, Batch.Source src, String file, float[] x, int rate, Map<String, File> done) throws IOException {
        if (x.length < rate / 10 || Dsp.peak(x) < 0.003) throw new IOException(number(file) + "에 넣을 소리가 비어 있습니다");
        Batch.Options o = new Batch.Options();
        o.exactLength = false;
        byte[] b = Batch.conform(Dsp.resample(x, rate, Engine.RATE), src.wav(file), o, new boolean[1]);
        File f = new File(Narrator.made(app), "ext_" + file.replaceAll("\\W", "_") + "_" + System.currentTimeMillis() + ".wav");
        f.getParentFile().mkdirs();
        VoiceStore.write(f, b);
        n.keep(file, f);
        done.put(file, f);
    }

    /** 사용자가 직접 연기한 대사를 해설자의 목소리로 바꾼다. */
    private void act(Draft.Item t) {
        final Narration n = app.narration;
        final VoiceStore.Voice v = chosen();
        if (n == null || v == null) return;
        if (!app.cb.installed()) { choose(NATURAL); return; }
        record("감정을 살려 말해 보세요", t.ko, "억양과 감탄사는 말한 대로 따라가고 목소리만 바뀝니다. 조용한 곳에서 말해 주세요.", k -> change(n, v, t, k));
    }

    /** text를 보여 주며 녹음한다. */
    private void record(String title, String text, String note, java.util.function.Consumer<AudioIn.Clip> then) {
        if (busy) { toast("앞의 작업이 끝난 뒤에 해 주세요"); return; }
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO}, ASK_MIC);
            return;
        }
        player.stop();
        new AlertDialog.Builder(this).setTitle(title).setMessage(text + "\n\n" + note)
                .setNegativeButton("취소", null).setPositiveButton("녹음 시작", (x, w) -> recordNow(text, then)).show();
    }

    private void recordNow(String text, java.util.function.Consumer<AudioIn.Clip> then) {
        if (busy) return;
        final AudioIn.Clip[] got = new AudioIn.Clip[1];
        final boolean[] drop = new boolean[1], end = new boolean[1];
        busy = true;
        final AlertDialog box = new AlertDialog.Builder(this).setTitle("녹음 중").setMessage(text).setCancelable(false)
                .setNegativeButton("취소", (x, w) -> { drop[0] = end[0] = true; app.audioIn.stop(); })
                .setPositiveButton("다 말했어요", (x, w) -> { end[0] = true; app.audioIn.stop(); }).show();
        app.work(() -> got[0] = app.audioIn.record(30, (s, p) -> app.ui.post(() -> {
            if (end[0]) app.audioIn.stop();   // 마이크가 켜지기 전에 누른 경우
            if (app.audioIn.isRecording()) box.setTitle(String.format(Locale.ROOT, "녹음 중 %.0f초%s", s, p > 0.98 ? " · 너무 커요" : ""));
        })), e -> {
            busy = false;
            if (isDestroyed()) return;
            if (box.isShowing()) box.dismiss();
            if (e != null) status(why(e), Ui.WARN);
            else if (!drop[0]) then.accept(got[0]);
        });
    }

    private void change(Narration n, VoiceStore.Voice v, Draft.Item t, AudioIn.Clip k) {
        final Wav[] out = new Wav[1];
        work("해설자의 목소리로 바꾸는 중…", false, () -> {
            readyFor(NATURAL);
            Wav orig;
            try (Batch.Source s = new Batch.Source(n.zip())) {
                orig = s.wav(t.file);
            }
            Batch.Options o = new Batch.Options();
            o.exactLength = false;
            byte[] b = Batch.conform(app.cb.convert(v, k.x, k.rate), orig, o, new boolean[1]);
            out[0] = Wav.parse(b);
            File f = new File(Narrator.made(app), "own_" + t.file.replaceAll("\\W", "_") + "_" + System.currentTimeMillis() + ".wav");
            f.getParentFile().mkdirs();
            VoiceStore.write(f, b);
            n.keep(t.file, f);
        }, () -> {
            show(2);
            status("바꿨습니다. 마음에 안 들면 다시 말해 보세요", Ui.OK);
            player.play(out[0].mono, out[0].sampleRate);
        });
    }

    // ---- 완성된 파일 듣기 ----

    private Album album;
    private final java.util.concurrent.ExecutorService loader = java.util.concurrent.Executors.newSingleThreadExecutor();
    /** 지금 보여 주는 소리들의 번호. 더빙한 것만 볼 때는 그것만 들어 있다. */
    private final List<Integer> shown = new ArrayList<>();
    private int now, loading;
    private boolean onlyDubbed, going = true, paused, sounding;
    /** 방금 저장한 결과. */
    private Uri saved;

    private void listenCard() {
        LinearLayout c = ui.card(page);
        c.addView(ui.title("완성된 파일 듣기"));
        ui.add(c, ui.note("저장한 결과 ZIP이나 게임 음성 파일(.awb), WAV를 열어 차례로 들어 봅니다."), 6);
        if (saved != null) ui.add(c, ui.button("방금 저장한 파일 듣기", true, v -> listen(saved)), 10);
        ui.add(c, ui.button("파일 골라서 듣기", false, v -> pick(PICK_LISTEN, "*/*", false)), saved != null ? 8 : 10);
    }

    /** 화면에서 고친 대사까지 담은 글. */
    private Map<String, String> lines() {
        Map<String, String> m = new HashMap<>();
        if (app.draft != null) for (Draft.Item t : app.draft.items) m.put(t.file, t.ko);
        return m;
    }

    private void listenMade() {
        try {
            startListening(Album.of("만든 대사", app.narration.made, lines()));
        } catch (IOException e) {
            status(why(e), Ui.WARN);
        }
    }

    private void listen(Uri u) {
        final Album[] a = new Album[1];
        final String name = Files.name(this, u);
        final Map<String, String> say = lines();
        if (!busy) closeAlbum();
        work("파일을 여는 중…", false, () -> {
            File f = new File(getCacheDir(), "listen.bin");
            Files.copy(this, u, f);
            Narration n = Narration.exists(Narrator.dir(app)) ? new Narration(Narrator.dir(app)) : null;
            a[0] = Album.open(f, name, new File(getCacheDir(), "listen.awb"), n, say);
        }, () -> startListening(a[0]));
    }

    private void startListening(Album a) {
        closeAlbum();
        album = a;
        onlyDubbed = false;
        for (Album.Track t : a.tracks) onlyDubbed |= t.dubbed != null && t.dubbed;
        fillShown();
        now = 0;
        going = true;
        show(2);
        ((ScrollView) page.getParent()).scrollTo(0, 0);
        hearTrack(0);
    }

    private void fillShown() {
        shown.clear();
        for (int i = 0; i < album.tracks.size(); i++) if (!onlyDubbed || Boolean.TRUE.equals(album.tracks.get(i).dubbed)) shown.add(i);
    }

    private void closeAlbum() {
        if (album == null) return;
        player.stop();
        loading++;
        sounding = false;
        final Album a = album;
        album = null;
        loader.execute(() -> {
            try {
                a.close();
            } catch (IOException ignored) {
                // 닫는 중의 오류는 쓸 곳이 없다
            }
        });
    }

    private void hearTrack(int i) {
        if (album == null || i < 0 || i >= shown.size()) return;
        now = i;
        final int turn = ++loading;
        final Album.Track t = album.tracks.get(shown.get(i));
        player.stop();
        sounding = true;
        paused = false;
        redraw();
        loader.execute(() -> {
            Wav w = null;
            Throwable bad = null;
            try {
                w = t.sound();
            } catch (IOException | RuntimeException | OutOfMemoryError e) {
                bad = e;
            }
            final Wav got = w;
            final Throwable why = bad;
            app.ui.post(() -> {
                if (isDestroyed() || turn != loading || album == null) return;
                if (got == null) {
                    sounding = false;
                    status(why(why), Ui.WARN);
                    redraw();
                    return;
                }
                player.play(got.mono, got.sampleRate, () -> {
                    if (turn != loading) return;
                    if (going && now + 1 < shown.size()) app.ui.postDelayed(() -> { if (turn == loading) hearTrack(now + 1); }, 400);
                    else {
                        sounding = false;
                        redraw();
                    }
                });
                if (paused) player.pause(true);
            });
        });
    }

    private void redraw() {
        if (tab == 2 && album != null) show(2);
    }

    private void listenPage() {
        ui.add(page, ui.button("‹ 일괄 더빙으로", false, v -> { closeAlbum(); show(2); }), 8);
        int known = 0;
        for (Album.Track t : album.tracks) if (Boolean.TRUE.equals(t.dubbed)) known++;
        final boolean some = known > 0 && known < album.tracks.size();
        final int n = shown.size();
        final Album.Track t = album.tracks.get(shown.get(now));
        LinearLayout c = ui.card(page);
        c.addView(ui.note(album.title));
        ui.add(c, ui.title(t.name), 6);
        if (!t.text.isEmpty()) ui.add(c, ui.text(t.text, 16, Ui.TEXT), 6);
        ui.add(c, ui.note((now + 1) + " / " + n + (t.seconds > 0 ? String.format(Locale.ROOT, " · %.1f초", t.seconds) : "")
                + (some ? Boolean.TRUE.equals(t.dubbed) ? " · 한국어" : " · 원본" : "")), 6);
        LinearLayout b = ui.row();
        TextView back = ui.button("이전", false, v -> hearTrack(now - 1)), next = ui.button("다음", false, v -> hearTrack(now + 1));
        Ui.enable(back, now > 0);
        Ui.enable(next, now + 1 < n);
        ui.cell(b, back, 1);
        ui.cell(b, ui.button(!sounding ? "▶ 듣기" : paused ? "▶ 계속" : "멈춤", true, v -> {
            if (!sounding) {
                hearTrack(now);
                return;
            }
            paused = !paused;
            player.pause(paused);
            redraw();
        }), 1);
        ui.cell(b, next, 1);
        ui.add(c, b, 10);
        CheckBox go = ui.check("끝나면 다음 것 이어서 듣기", going);
        go.setOnCheckedChangeListener((x, on) -> going = on);
        ui.add(c, go, 6);
        if (some) {
            CheckBox only = ui.check("한국어로 만든 것만 듣기 (" + known + "개)", onlyDubbed);
            only.setOnCheckedChangeListener((x, on) -> {
                int at = shown.get(now);
                onlyDubbed = on;
                fillShown();
                now = Math.max(0, shown.indexOf(at));
                if (shown.get(now) != at) {   // 듣던 것이 목록에서 빠졌다
                    loading++;
                    player.stop();
                    sounding = false;
                }
                redraw();
            });
            ui.add(c, only, 0);
        }
        c.setKeepScreenOn(sounding && !paused);

        LinearLayout l = ui.card(page);
        l.addView(ui.title("목록"));
        int from = now / ROWS * ROWS, to = Math.min(n, from + ROWS);
        for (int i = from; i < to; i++) {
            final int k = i;
            Album.Track x = album.tracks.get(shown.get(i));
            String s = x.name + (x.text.isEmpty() ? "" : "  " + (x.text.length() > 24 ? x.text.substring(0, 24) + "…" : x.text));
            ui.add(l, ui.button(s, i == now, v -> hearTrack(k)), i == from ? 10 : 6);
        }
        if (n <= ROWS) return;
        LinearLayout p = ui.row();
        TextView a = ui.button("앞 목록", false, v -> hearTrack(from - ROWS)), z = ui.button("뒤 목록", false, v -> hearTrack(from + ROWS));
        Ui.enable(a, from > 0);
        Ui.enable(z, to < n);
        ui.cell(p, a, 1);
        TextView w = ui.note((from / ROWS + 1) + " / " + ((n + ROWS - 1) / ROWS));
        w.setGravity(Gravity.CENTER);
        ui.cell(p, w, 1);
        ui.cell(p, z, 1);
        ui.add(l, p, 10);
    }

    private void playMade(String file) {
        final Wav[] w = new Wav[1];
        player.stop();
        work("소리를 꺼내는 중…", false, () -> w[0] = Wav.parse(VoiceStore.readFile(app.narration.made.get(file))), () -> player.play(w[0].mono, w[0].sampleRate));
    }

    private void saveMod(Uri out) {
        final Narration n = app.narration;
        if (n == null) return;
        final int[] put = new int[1];
        work("모드 파일로 묶는 중…", false, () -> {
            try (OutputStream w = Files.create(this, out)) {
                put[0] = n.pack(w, Narrator.howTo(n, n.made.size()));
            }
        }, () -> {
            saved = out;
            show(2);
            status("한국어 대사 " + put[0] + "개를 담아 저장했습니다. ZIP을 풀어 나온 폴더를 SD카드의 mods 폴더에 넣으세요", Ui.OK);
        });
    }

    // ---- 음성 꺼내기 ----

    /** 게임 묶음 파일에서 음성 꺼내기. */
    private void cpkCard() {
        LinearLayout c = ui.card(page);
        c.addView(ui.title("드래곤즈 크라운 음성 꺼내기"));
        ui.add(c, ui.note("DRACRO.CPK를 고르면 그 안의 음성 파일을 보여 줍니다. 원하는 것만 ZIP으로 담을 수 있어요. DRACRO.CPK.000과 .001로 나뉘어 있으면 모두 함께 골라 주세요."), 6);
        ui.add(c, ui.button("DRACRO.CPK 고르기", false, v -> pick(PICK_CPK, "*/*", true)), 10);
        if (!cpkResult.isEmpty()) ui.add(c, ui.text(cpkResult, 15, Ui.OK), 8);
    }

    private String cpkResult = "";
    private List<Uri> cpkParts = new ArrayList<>();

    static Cpk.Source source(java.nio.channels.FileChannel c) {
        return new Cpk.Source() {
            @Override
            public long size() throws IOException { return c.size(); }

            @Override
            public void read(long at, byte[] b) throws IOException {
                java.nio.ByteBuffer t = java.nio.ByteBuffer.wrap(b);
                while (t.hasRemaining()) {
                    int n = c.read(t, at + t.position());
                    if (n <= 0) throw new IOException("파일이 중간에 끊겼습니다");
                }
            }
        };
    }

    private List<GameVoice.Item> cpkItems = new ArrayList<>();

    private interface CpkJob {
        void run(Cpk c) throws Exception;
    }

    private void withCpk(List<Uri> parts, CpkJob j) throws Exception {
        List<android.os.ParcelFileDescriptor> open = new ArrayList<>();
        try {
            List<Cpk.Source> s = new ArrayList<>();
            for (Uri u : parts) {
                android.os.ParcelFileDescriptor p = getContentResolver().openFileDescriptor(u, "r");
                if (p == null) throw new IOException("파일을 열 수 없습니다");
                open.add(p);
                s.add(source(new java.io.FileInputStream(p.getFileDescriptor()).getChannel()));
            }
            j.run(new Cpk(Cpk.join(s)));
        } finally {
            for (android.os.ParcelFileDescriptor p : open) p.close();
        }
    }

    private Batch.Progress telling() {
        return new Batch.Progress() {
            @Override
            public void at(int n, int t, String what) { progress(n, t, what); }

            @Override
            public boolean cancelled() { return cancelled; }
        };
    }

    private void scanVoices() {
        final List<List<GameVoice.Item>> got = new ArrayList<>();
        cpkResult = "";
        work("음성 파일을 찾는 중…", true, () -> withCpk(cpkParts, c -> {
            got.add(GameVoice.scan(c, 100L << 20, telling()));
            if (cancelled) throw new Engine.Cancelled();
        }), () -> {
            cpkItems = got.get(0);
            String[] n = new String[cpkItems.size()];
            boolean[] on = new boolean[n.length];
            for (int i = 0; i < n.length; i++) {
                n[i] = cpkItems.get(i).label();
                on[i] = cpkItems.get(i).chosen;
            }
            new AlertDialog.Builder(this).setTitle("담을 소리 " + n.length + "개 중 고르기")
                    .setMultiChoiceItems(n, on, (d, i, v) -> cpkItems.get(i).chosen = v)
                    .setNegativeButton("취소", null)
                    .setPositiveButton("ZIP으로 저장", (d, w) -> saveAs(SAVE_CPK, "드래곤즈크라운_음성.zip", "application/zip")).show();
        });
    }

    private void exportVoices(Uri out) {
        final int[] n = new int[1];
        work("담는 중…", true, () -> withCpk(cpkParts, c -> {
            try (OutputStream w = Files.create(this, out)) {
                n[0] = GameVoice.export(c, cpkItems, w, telling());
            }
        }), () -> {
            cpkResult = "소리 파일 " + n[0] + "개를 담았습니다";
            if (tab == 2) show(2);
            status(cpkResult, Ui.OK);
        });
    }

    private void openZip(Uri u) {
        final Draft[] d = new Draft[1];
        final String name = Files.name(this, u);
        final File z = new File(getCacheDir(), "work.zip");
        work("ZIP을 살펴보는 중…", false, () -> {
            app.draft = null;
            Files.copy(this, u, z);
            d[0] = Draft.open(z, new File(getFilesDir(), "drafts"));
        }, () -> {
            app.narration = null;
            app.zip = z;
            app.zipName = name;
            app.draft = d[0];
            batchResult = "";
            draftOpen = false;
            show(2);
        });
    }

    private void auto() {
        if (needTranslator()) return;
        final Draft d = app.draft;
        final File z = app.zip;
        final boolean[] all = new boolean[1];
        player.stop();
        work("준비하는 중…", true, () -> {
            if (!z.isFile()) throw new IOException("임시 파일이 지워졌습니다. ZIP을 다시 골라 주세요");
            all[0] = Auto.run(app, z, d, source(), new Batch.Progress() {
                @Override
                public void at(int n, int t, String what) { progress(n, t, what); }

                @Override
                public boolean cancelled() { return cancelled; }
            });
        }, () -> {
            draftOpen = all[0];
            draftPage = 0;
            if (tab == 2) show(2);
            if (all[0]) status("번역이 끝났습니다. 들어 보며 어색한 대사를 고쳐 주세요", Ui.OK);
            else status("멈췄습니다. ‘이어서 자동 번역’을 누르면 이어집니다", Ui.WARN);
        });
    }

    /** 이 모델만 남기고 다른 모델은 닫아 메모리를 비운다. */
    private void readyFor(int kind) {
        app.asr.close();
        app.mt.close();
        if (kind != HQ) app.hq.close();
        if (kind != NATURAL) app.cb.close();
        app.hq.step = learning;
    }

    /** 일괄 더빙에서 대사 하나를 만드는 일. base는 따로 고르지 않은 줄의 목소리. */
    private Batch.Synth synth(VoiceStore.Voice base, int kind, int tries, long seed) {
        final Map<String, VoiceStore.Voice> names = new HashMap<>();
        for (VoiceStore.Voice v : app.voices.list()) names.put(v.name.toLowerCase(Locale.ROOT), v);
        return new Batch.Synth() {
            private VoiceStore.Voice of(String n) {
                return n.isEmpty() ? base : names.get(n.toLowerCase(Locale.ROOT));
            }

            @Override
            public float[] speak(String text, String voice, Wav orig) throws Exception {
                VoiceStore.Voice v = of(voice);
                Closest.Take t = Closest.find(maker(v, text, null, kind, orig), strengths(v, tries), seed, Similarity.VERY);
                if (t == null || cancelled) throw new Engine.Cancelled();
                return t.pcm;
            }

            @Override
            public String voiceId(String voice) {
                VoiceStore.Voice v = of(voice);
                int k = kindFor(v, kind);
                return v == null ? null : k == NATURAL ? v.id + " cbt" + tone() + (tone() == Cb.MINE ? " " + app.cb.mine().lastModified() : "") : k == HQ ? v.id + " hq3" : v.id;
            }

            @Override
            public double similarity(float[] speech, String voice) throws Exception {
                return app.similarity.score(of(voice), speech, Engine.RATE);
            }
        };
    }

    private void batch(Uri out) {
        final File copy = app.zip;
        final Draft d = app.draft;
        final VoiceStore.Voice base = chosen();
        if (copy == null || d == null || base == null) return;
        final Batch.Options o = new Batch.Options();
        o.exactLength = exact;
        o.keepOthers = keep;
        o.tries = manyBatch ? 3 : 1;
        final int kind = kindFor(base, kind());
        if (base.lang.equals("ja") && kind == FAST) { choose(NATURAL); return; }
        if (!busy) workKind = kind;
        final Batch.Report[] rep = new Batch.Report[1];
        final Script[] sc = new Script[1];
        batchResult = "";
        work("준비하는 중…", true, () -> {
            if (!copy.isFile()) throw new IOException("임시 파일이 지워졌습니다. ZIP을 다시 골라 주세요");
            readyFor(kind);
            sc[0] = Script.parse(d.toTsv());
            if (sc[0].lines.isEmpty()) throw new IOException("대본에 한국어 대사가 적힌 줄이 없습니다");
            File result = new File(getCacheDir(), "batch-out.zip");
            File done = new File(getFilesDir(), "batch");
            try {
                Batch.Synth syn = synth(base, kind, o.tries, 0);
                try (OutputStream w = new java.io.FileOutputStream(result)) {
                    rep[0] = Batch.run(copy, sc[0], syn, o, done, w, new Batch.Progress() {
                        @Override
                        public void at(int d, int t, String file) { progress(d, t, file); }

                        @Override
                        public boolean cancelled() { return cancelled; }
                    });
                }
                if (rep[0].cancelled) return;
                try (InputStream in = new java.io.FileInputStream(result); OutputStream w = Files.create(this, out)) {
                    byte[] b = new byte[1 << 17];
                    int n;
                    while ((n = in.read(b)) > 0) w.write(b, 0, n);
                }
                File[] old = done.listFiles();
                if (old != null) for (File f : old) f.delete();
            } finally {
                result.delete();
            }
        }, () -> {
            Batch.Report r = rep[0];
            if (r.cancelled) {
                status("취소했습니다. 만든 " + (r.made + r.reused) + "개는 남겨 두었으니 다시 시작하면 이어집니다", Ui.WARN);
                return;
            }
            StringBuilder t = new StringBuilder("더빙 " + (r.made + r.reused) + "개, 원본 그대로 " + r.copied + "개");
            if (r.scored > 0) t.append(String.format(Locale.ROOT, "\n닮은 정도 평균 %.2f", r.sum / r.scored));
            if (r.low > 0) t.append("\n다른 목소리에 가까운 파일 ").append(r.low).append("개");
            if (r.cut > 0) t.append("\n끝이 잘린 파일 ").append(r.cut).append("개: 대사를 줄여 보세요");
            if (r.inGame > 0) t.append("\n게임 파일 NISDIGI.DAT에 한국어 음성 ").append(r.inGame).append("개를 넣었습니다. 결과 ZIP에서 꺼내 게임 폴더에 덮어쓰세요(원본은 따로 보관)");
            if (r.inGame < 0) t.append("\nNISDIGI.DAT에는 넣지 못했습니다: ").append(r.gameNote);
            if (r.failed > 0) t.append("\n실패 ").append(r.failed).append("개: 원본을 넣었습니다");
            if (!r.unused.isEmpty()) t.append("\nZIP에서 못 찾은 대본 줄 ").append(r.unused.size()).append("개");
            t.append("\n자세한 내용은 ZIP 안의 ‘더빙_결과.txt’에 있습니다.");
            for (String p : sc[0].problems) t.append("\n").append(p);
            batchResult = t.toString();
            saved = out;
            show(2);
            status("더빙 ZIP을 저장했습니다", Ui.OK);
        });
    }

    // ---- 설정 ----

    private void settingsPage() {
        LinearLayout c = ui.card(page);
        boolean ok = app.engine.installed();
        c.addView(ui.title(ok ? "음성 AI 모델 설치됨" : "음성 AI 모델 설치"));
        ui.add(c, ui.note("모델은 브라우저로 받아서 앱에 넣어 주세요. 한 번만 하면 됩니다."), 6);
        ui.add(c, ui.text("1. 허깅페이스에 로그인하고 모델 사용 조건에 동의합니다.", 15, Ui.TEXT), 12);
        ui.add(c, ui.button("모델 페이지 열기", false, v -> open(MODEL_PAGE)), 8);
        ui.add(c, ui.text("2. 파일 3개를 받습니다(모두 약 130MB).", 15, Ui.TEXT), 14);
        for (String f : Engine.MODEL_FILES) {
            boolean have = new File(app.engine.modelDir(), f).isFile();
            ui.add(c, ui.button((have ? "✓ " : "") + f, false, v -> open(MODEL_URL + f + "?download=true")), 8);
        }
        ui.add(c, ui.text("3. 받은 파일을 앱에 넣습니다. 여러 개를 한 번에 고를 수 있습니다.", 15, Ui.TEXT), 14);
        ui.add(c, ui.button("받은 파일 고르기", !ok, v -> pick(PICK_MODEL, "*/*", true)), 8);

        bigModel(app.cb.installed(), "자연스러운 목소리 모델", "한국 사람에 가까운 발음. 일괄 더빙에서 원본의 감정도 따라갑니다. 파일 2개(0.9GB)를 와이파이에서 받아 주세요. 로그인은 필요 없습니다.",
                Cb.FILES, Cb.SIZES, Cb.URL, ok);
        bigModel(app.hq.installed(), "닮은 목소리 모델", "목소리가 더 닮는 모델. 파일 2개(1.3GB)를 와이파이에서 받아 주세요. 로그인은 필요 없습니다.",
                Hq.FILES, Hq.SIZES, Hq.URL, ok);

        LinearLayout m = ui.card(page);
        boolean mt = app.mt.installed();
        m.addView(ui.title(mt ? "번역 모델 설치됨" : "번역 모델 설치 (영어, 일본어 → 한국어)"));
        ui.add(m, ui.note("파일 하나(1.4GB)라 와이파이에서 받아 주세요. 로그인은 필요 없습니다. 메모리 6GB 이상인 휴대폰을 권합니다."), 6);
        ui.add(m, ui.button((mt ? "✓ " : "") + "번역 모델 받기", false, v -> open(Mt.URL)), 10);
        ui.add(m, ui.button("받은 파일 고르기", ok && !mt, v -> pick(PICK_MODEL, "*/*", true)), 8);
        if (mt) ui.add(m, ui.note("내려받기 폴더에 남은 파일은 지워도 됩니다."), 6);

        LinearLayout i = ui.card(page);
        i.addView(ui.title("앱 정보"));
        String ev;
        try {
            ev = Engine.version();
        } catch (LinkageError e) {
            ev = "불러오지 못함";
        }
        ui.add(i, ui.note("Voice Clone AI " + BuildConfig.VERSION_NAME + " · NeuTTS 엔진 " + ev
                + "\n녹음과 문장은 휴대폰 밖으로 나가지 않습니다. 만든 음성은 AI 음성이라고 밝혀 주세요."), 6);
        ui.add(i, ui.button("오픈소스 라이선스", false, v -> licences()), 12);
    }

    private void bigModel(boolean have, String name, String what, String[] files, long[] sizes, String url, boolean ok) {
        LinearLayout q = ui.card(page);
        q.addView(ui.title(name + (have ? " 설치됨" : " 설치 (선택)")));
        ui.add(q, ui.note(what), 6);
        for (int i = 0; i < files.length; i++) {
            final String f = files[i];
            ui.add(q, ui.button((new File(app.engine.modelDir(), f).length() == sizes[i] ? "✓ " : "") + f, false, v -> open(url + f + "?download=true")), 8);
        }
        ui.add(q, ui.button("받은 파일 고르기", ok && !have, v -> pick(PICK_MODEL, "*/*", true)), 8);
    }

    private void licences() {
        try {
            AssetManager am = getAssets();
            List<String> l = new ArrayList<>();
            l.add("LICENSE");
            l.add("THIRD_PARTY_NOTICES.md");
            String[] more = am.list("neutts-licenses/licenses");
            if (more != null) for (String s : more) l.add("licenses/" + s);
            String[] names = l.toArray(new String[0]);
            String[] shown = names.clone();
            shown[0] = "NeuTTS Open License 1.1";
            for (int i = 0; i < names.length; i++) names[i] = "neutts-licenses/" + names[i];
            String[] own = am.list("app-licenses");
            if (own != null) {
                int n = names.length;
                names = java.util.Arrays.copyOf(names, n + own.length);
                shown = java.util.Arrays.copyOf(shown, n + own.length);
                for (int i = 0; i < own.length; i++) {
                    names[n + i] = "app-licenses/" + own[i];
                    shown[n + i] = own[i];
                }
            }
            final String[] path = names, title = shown;
            new AlertDialog.Builder(this).setTitle("오픈소스 라이선스").setItems(title, (d, i) -> {
                String t;
                try (InputStream in = am.open(path[i])) {
                    java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream();
                    byte[] b = new byte[8192];
                    int n;
                    while ((n = in.read(b)) > 0) o.write(b, 0, n);
                    t = new String(o.toByteArray(), StandardCharsets.UTF_8);
                } catch (IOException e) {
                    t = why(e);
                }
                ScrollView sv = new ScrollView(this);
                TextView tv = new TextView(this);
                tv.setText(t);
                tv.setTextSize(12);
                tv.setGravity(Gravity.START);
                tv.setPadding(ui.px(20), ui.px(12), ui.px(20), ui.px(12));
                sv.addView(tv);
                new AlertDialog.Builder(this).setTitle(title[i]).setView(sv).setPositiveButton("닫기", null).show();
            }).show();
        } catch (IOException e) {
            status(why(e), Ui.WARN);
        }
    }

    private void installModel(List<Uri> us) {
        final List<String> done = new ArrayList<>(), skipped = new ArrayList<>();
        work("모델을 설치하는 중… 큰 파일은 몇 분 걸려요", false, () -> {
            app.engine.close();
            app.mt.close();
            app.hq.close();
            app.cb.close();
            for (Uri u : us) {
                String n = Files.name(this, u), plain = n.replaceAll("\\s*\\(\\d+\\)", ""), hit = null;
                long size = 0;   // 큰 모델은 크기까지 맞아야 받는다
                // 같은 파일을 다시 받으면 브라우저가 이름에 (1)을 붙인다
                for (String f : Engine.MODEL_FILES) if (plain.equalsIgnoreCase(f)) hit = f;
                if (plain.equalsIgnoreCase(Mt.FILE)) { hit = Mt.FILE; size = Mt.SIZE; }
                for (int i = 0; i < Hq.FILES.length; i++) if (plain.equalsIgnoreCase(Hq.FILES[i])) { hit = Hq.FILES[i]; size = Hq.SIZES[i]; }
                for (int i = 0; i < Cb.FILES.length; i++) if (plain.equalsIgnoreCase(Cb.FILES[i])) { hit = Cb.FILES[i]; size = Cb.SIZES[i]; }
                if (hit == null) {
                    skipped.add(n);
                    continue;
                }
                try (InputStream in = getContentResolver().openInputStream(u)) {
                    byte[] h = new byte[4];
                    if (in == null || in.read(h) != 4 || h[0] != 'G' || h[1] != 'G' || h[2] != 'U' || h[3] != 'F')
                        throw new IOException(n + "은(는) 모델 파일이 아닙니다. 로그인하고 조건에 동의한 뒤 다시 받아 주세요");
                }
                File to = new File(app.engine.modelDir(), hit);
                if (size > 0 && app.engine.modelDir().getUsableSpace() < size + (200L << 20))
                    throw new IOException("저장 공간이 부족합니다. " + (size + (300L << 20)) / (100L << 20) / 10.0 + "GB 이상 비워 주세요");
                Files.copy(this, u, to);
                if (size > 0 && to.length() != size) {
                    to.delete();
                    throw new IOException(hit + "이(가) 끝까지 받아지지 않았습니다. 다시 받아 주세요");
                }
                done.add(hit);
            }
        }, () -> {
            show(3);
            if (!skipped.isEmpty()) status("모델 파일이 아니라서 건너뜀: " + android.text.TextUtils.join(", ", skipped), Ui.WARN);
            else if (done.contains(Hq.FILES[0]) || done.contains(Hq.FILES[1]))
                status(app.hq.installed() ? "닮은 모델 설치가 끝났습니다. ‘말하기’에서 고를 수 있어요" : "나머지 닮은 모델 파일도 넣어 주세요", Ui.OK);
            else if (done.contains(Cb.FILES[0]) || done.contains(Cb.FILES[1])) {
                if (app.cb.installed()) prefs.edit().putInt("kind", NATURAL).apply();
                status(app.cb.installed() ? "자연스러운 모델 설치가 끝났습니다. ‘말하기’와 ‘일괄 더빙’에서 바로 씁니다" : "나머지 자연스러운 모델 파일도 넣어 주세요", Ui.OK);
            }
            else if (done.contains(Mt.FILE)) status("번역 모델 설치가 끝났습니다", Ui.OK);
            else if (app.engine.installed()) status("모델 설치가 끝났습니다. 이제 목소리를 만들 수 있어요", Ui.OK);
            else status(done.size() + "개를 넣었습니다. 나머지도 넣어 주세요", Ui.MUTED);
        });
    }

    // ---- 파일 선택 결과 ----

    @Override
    @SuppressWarnings("deprecation")
    protected void onActivityResult(int code, int result, Intent d) {
        super.onActivityResult(code, result, d);
        if (result != RESULT_OK || d == null) return;
        Uri u = d.getData();
        if (code == PICK_MODEL) {
            List<Uri> l = new ArrayList<>();
            ClipData cd = d.getClipData();
            if (cd != null) for (int i = 0; i < cd.getItemCount(); i++) l.add(cd.getItemAt(i).getUri());
            else if (u != null) l.add(u);
            installModel(l);
            return;
        }
        if (code == PICK_SOUND) {
            final List<Uri> l = new ArrayList<>();
            ClipData cd = d.getClipData();
            if (cd != null) for (int i = 0; i < cd.getItemCount(); i++) l.add(cd.getItemAt(i).getUri());
            else if (u != null) l.add(u);
            if (l.isEmpty()) return;
            final AudioIn.Clip[] k = new AudioIn.Clip[1];
            work("소리를 읽는 중…", false, () -> {
                if (l.size() > 10) throw new IOException("한 번에 10개까지 고를 수 있습니다");
                l.sort((a, b) -> Files.name(this, a).compareToIgnoreCase(Files.name(this, b)));
                List<AudioIn.Clip> c = new ArrayList<>();
                for (Uri x : l) c.add(AudioIn.load(this, x));
                k[0] = AudioIn.Clip.join(c);
            }, () -> {
                use(k[0]);
            });
            return;
        }
        if (code == PICK_GAME) {
            List<Uri> l = new ArrayList<>();
            ClipData cd = d.getClipData();
            if (cd != null) for (int i = 0; i < cd.getItemCount(); i++) l.add(cd.getItemAt(i).getUri());
            else if (u != null) l.add(u);
            pickedGame(l);
            return;
        }
        if (code == PICK_VOICES || code == PICK_LINE) {
            List<Uri> l = new ArrayList<>();
            ClipData cd = d.getClipData();
            if (cd != null) for (int i = 0; i < cd.getItemCount(); i++) l.add(cd.getItemAt(i).getUri());
            else if (u != null) l.add(u);
            if (code == PICK_VOICES || lineFor != null) bring(l, code == PICK_LINE ? lineFor : null);
            return;
        }
        if (code == PICK_CPK) {
            cpkParts = new ArrayList<>();
            ClipData cd = d.getClipData();
            if (cd != null) for (int i = 0; i < cd.getItemCount(); i++) cpkParts.add(cd.getItemAt(i).getUri());
            else if (u != null) cpkParts.add(u);
            cpkParts.sort((a, b) -> Files.name(this, a).compareToIgnoreCase(Files.name(this, b)));
            if (!cpkParts.isEmpty()) scanVoices();
            return;
        }
        if (u == null) return;
        if (code == SAVE_CPK) exportVoices(u);
        if (code == SAVE_MOD) saveMod(u);
        if (code == PICK_LISTEN) listen(u);
        if (code == PICK_ORIGINAL) {
            final float[] x = spoken;
            if (x == null) return;
            final byte[][] b = new byte[1][];
            final boolean[] cut = new boolean[1];
            final Wav[] w = new Wav[1];
            work("원본에 맞추는 중…", false, () -> {
                w[0] = Wav.parse(kr.voicecloneai.core.Nis.restore(Files.name(this, u), Files.read(this, u, 64L << 20)));
                b[0] = Batch.conform(x, w[0], new Batch.Options(), cut);
            }, () -> {
                pending = b[0];
                status(w[0].describe() + "에 맞췄습니다" + (cut[0] ? ". 원본보다 길어 끝이 잘렸으니 문장을 줄여 보세요" : ""),
                        cut[0] ? Ui.WARN : Ui.OK);
                saveAs(SAVE, Files.name(this, u), "audio/x-wav");
            });
        } else if (code == PICK_ZIP) {
            openZip(u);
        } else if (code == PICK_SCRIPT) {
            final Draft dr = app.draft;
            if (dr == null) return;
            final int[] n = new int[1];
            work("대본을 읽는 중…", false, () -> {
                n[0] = dr.fill(Files.read(this, u, 16L << 20));
                if (n[0] == 0) throw new IOException("ZIP에 있는 파일 이름이 대본에 없습니다");
                dr.save();
            }, () -> {
                batchResult = "";
                show(2);
                status("대본 " + n[0] + "줄을 불러왔습니다", Ui.OK);
            });
        } else if (code == SAVE) {
            final byte[] b = pending;
            pending = null;
            if (b == null) return;
            work("저장하는 중…", false, () -> {
                try (OutputStream o = Files.create(this, u)) {
                    o.write(b);
                }
            }, () -> status("저장했습니다", Ui.OK));
        } else if (code == SAVE_BATCH) batch(u);
    }
}
