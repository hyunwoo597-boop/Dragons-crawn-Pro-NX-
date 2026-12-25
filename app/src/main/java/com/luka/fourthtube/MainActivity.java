package com.luka.fourthtube;

import android.app.Activity;
import android.app.PictureInPictureParams;
import android.content.Intent;
import android.content.res.Configuration;
import android.net.Uri;
import android.os.Bundle;
import android.util.Rational;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.BufferedReader;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** 화면은 assets/index.html, 이 클래스는 네트워크·전체화면·PIP·공유 연결만 맡는다. */
public class MainActivity extends Activity {
    /** 공식 플레이어는 앱을 식별할 출처(Referer)를 요구하므로 패키지명 기반 주소로 페이지를 연다. */
    private static final String HOST = "com.luka.fourthtube";
    private static final String HOME = "https://" + HOST + "/index.html";

    private final ExecutorService pool = Executors.newFixedThreadPool(10);
    private FrameLayout root;
    private WebView web;
    private View fullView;
    private WebChromeClient.CustomViewCallback fullCallback;
    private volatile boolean playing;
    private boolean pageReady;
    private String pendingLink;
    private final List<String> whenReady = new ArrayList<>();

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        root = new FrameLayout(this);
        root.setBackgroundColor(getColor(R.color.bg));
        web = new WebView(this);
        web.setBackgroundColor(getColor(R.color.bg));
        root.addView(web, match());
        setContentView(root);

        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setMediaPlaybackRequiresUserGesture(false);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(false);
        web.addJavascriptInterface(new Bridge(), "NB");
        web.setWebViewClient(new Client());
        web.setWebChromeClient(new Chrome());
        pendingLink = linkFrom(getIntent());
        web.loadUrl(HOME);
    }

    private static FrameLayout.LayoutParams match() {
        return new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
    }

    private static String linkFrom(Intent i) {
        if (i == null) return null;
        if (Intent.ACTION_VIEW.equals(i.getAction())) return i.getDataString();
        if (Intent.ACTION_SEND.equals(i.getAction())) return i.getStringExtra(Intent.EXTRA_TEXT);
        return null;
    }

    private void js(String code) {
        runOnUiThread(() -> { if (web != null) web.evaluateJavascript(code, null); });
    }

    /** 파일을 고르는 동안 앱이 다시 시작됐을 수 있으므로, 화면이 준비된 뒤에 실행한다. */
    private void jsWhenReady(String code) {
        runOnUiThread(() -> { if (pageReady) js(code); else whenReady.add(code); });
    }

    private void openPending() {
        if (!pageReady || pendingLink == null) return;
        js("App.openLink(" + JSONObject.quote(pendingLink) + ")");
        pendingLink = null;
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        setIntent(i);
        String l = linkFrom(i);
        if (l != null) { pendingLink = l; openPending(); }
    }

    @Override
    public void onBackPressed() {
        if (fullView != null) { exitFull(); return; }
        if (!pageReady) { super.onBackPressed(); return; }
        web.evaluateJavascript("App.back()", r -> { if (!"true".equals(r)) moveTaskToBack(true); });
    }

    // ---- 구독 파일 가져오기 (Google 테이크아웃 ZIP 또는 CSV) ----
    private static final int PICK_SUBS = 1;
    private static final Pattern SUB_LINE = Pattern.compile("^\\uFEFF?\"?UC[\\w-]{22}\"?,.*");

    @Override
    protected void onActivityResult(int req, int result, Intent data) {
        super.onActivityResult(req, result, data);
        if (req != PICK_SUBS || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri u = data.getData();
        jsWhenReady("App.importing()");
        pool.execute(() -> {
            StringBuilder found = new StringBuilder();
            boolean ok = true;
            try (InputStream raw = getContentResolver().openInputStream(u)) {
                BufferedInputStream in = new BufferedInputStream(raw);
                in.mark(4);
                boolean zip = in.read() == 'P' && in.read() == 'K';
                in.reset();
                if (zip) {
                    ZipInputStream z = new ZipInputStream(in);
                    for (ZipEntry e; (e = z.getNextEntry()) != null; )
                        if (e.getName().toLowerCase(Locale.ROOT).endsWith(".csv")) collectSubs(z, found);
                } else collectSubs(in, found);
            } catch (Exception e) {
                ok = found.length() > 0;
            }
            jsWhenReady("App.importSubs(" + ok + "," + JSONObject.quote(found.toString()) + ")");
        });
    }

    /** 채널 ID로 시작하는 줄만 모은다. ZIP 안의 다른 CSV(댓글 등)는 걸러진다. */
    private static void collectSubs(InputStream in, StringBuilder out) throws IOException {
        BufferedReader r = new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8));
        for (String l; (l = r.readLine()) != null && out.length() < 2_000_000; )
            if (l.length() < 2000 && SUB_LINE.matcher(l).matches()) out.append(l).append('\n');
    }

    // ---- 전체화면 ----
    private void hideBars(boolean on) {
        getWindow().getDecorView().setSystemUiVisibility(on
                ? View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                : 0);
    }

    private void exitFull() {
        if (fullView == null) return;
        root.removeView(fullView);
        fullView = null;
        web.setVisibility(View.VISIBLE);
        hideBars(false);
        setRequestedOrientation(-1);
        if (fullCallback != null) { fullCallback.onCustomViewHidden(); fullCallback = null; }
    }

    // ---- 화면 속 화면(PIP) ----
    @Override
    protected void onUserLeaveHint() {
        super.onUserLeaveHint();
        if (!playing) return;
        try {
            enterPictureInPictureMode(new PictureInPictureParams.Builder()
                    .setAspectRatio(new Rational(16, 9)).build());
        } catch (RuntimeException ignored) { /* PIP 미지원 기기 */ }
    }

    @Override
    public void onPictureInPictureModeChanged(boolean in, Configuration c) {
        super.onPictureInPictureModeChanged(in, c);
        js("App.pip(" + in + ")");
    }

    @Override
    protected void onStop() {
        super.onStop();
        js("App.pause()");
    }

    @Override
    protected void onDestroy() {
        pool.shutdownNow();
        root.removeAllViews();
        web.destroy();
        web = null;
        super.onDestroy();
    }

    private static boolean isYouTube(Uri u) {
        String h = u.getHost();
        return "https".equals(u.getScheme()) && h != null
                && (h.equals("youtube.com") || h.endsWith(".youtube.com") || h.equals("youtu.be"));
    }

    private void openOutside(Uri u) {
        // 링크를 이 앱이 다시 받지 않도록 브라우저 선택창으로 보낸다.
        Intent c = Intent.createChooser(new Intent(Intent.ACTION_VIEW, u), null);
        c.putExtra(Intent.EXTRA_EXCLUDE_COMPONENTS, new android.content.ComponentName[]{getComponentName()});
        try { startActivity(c); } catch (RuntimeException ignored) { }
    }

    private class Client extends WebViewClient {
        @Override
        public WebResourceResponse shouldInterceptRequest(WebView v, WebResourceRequest r) {
            if (!HOST.equals(r.getUrl().getHost())) return null;
            try {
                if ("/index.html".equals(r.getUrl().getPath()))
                    return new WebResourceResponse("text/html", "utf-8", getAssets().open("index.html"));
            } catch (IOException ignored) { }
            return new WebResourceResponse("text/plain", "utf-8", 404, "Not Found", null,
                    new ByteArrayInputStream(new byte[0]));
        }

        @Override
        public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) {
            if (!r.isForMainFrame() || HOST.equals(r.getUrl().getHost())) return false;
            String scheme = r.getUrl().getScheme();
            if ("https".equals(scheme) || "http".equals(scheme)) openOutside(r.getUrl());
            return true;
        }

        @Override
        public void onPageFinished(WebView v, String url) {
            if (HOME.equals(url)) { 
                pageReady = true;
                for (String c : whenReady) js(c);
                whenReady.clear();
                openPending();
            }
        }
    }

    private class Chrome extends WebChromeClient {
        @Override
        public void onShowCustomView(View v, CustomViewCallback cb) {
            if (fullView != null) { cb.onCustomViewHidden(); return; }
            fullView = v;
            fullCallback = cb;
            root.addView(v, match());
            web.setVisibility(View.INVISIBLE);
            hideBars(true);
            setRequestedOrientation(6 /* SCREEN_ORIENTATION_SENSOR_LANDSCAPE */);
        }

        @Override
        public void onHideCustomView() { exitFull(); }
    }

    /** 유튜브 iframe에서도 보이는 객체이므로 유튜브 주소 이외의 요청은 전부 거부한다. */
    private class Bridge {
        @JavascriptInterface
        public void request(String id, String url, String body) {
            pool.execute(() -> {
                boolean ok = false;
                String out;
                try {
                    if (!isYouTube(Uri.parse(url))) throw new IOException("허용되지 않은 주소");
                    out = http(url, body);
                    ok = true;
                } catch (Exception e) {
                    out = String.valueOf(e.getMessage());
                }
                js("App.reply(" + JSONObject.quote(id) + "," + ok + "," + JSONObject.quote(out) + ")");
            });
        }

        @JavascriptInterface
        public void pickSubs() {
            runOnUiThread(() -> {
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                i.addCategory(Intent.CATEGORY_OPENABLE);
                i.setType("*/*");
                try { startActivityForResult(i, PICK_SUBS); }
                catch (RuntimeException e) { js("App.importSubs(false,'')"); }
            });
        }

        @JavascriptInterface
        public void setPlaying(boolean p) {
            playing = p;
            runOnUiThread(() -> {
                if (p) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            });
        }

        @JavascriptInterface
        public void immersive(boolean on) {
            runOnUiThread(() -> { if (fullView == null) hideBars(on); });
        }

        @JavascriptInterface
        public void openExternal(String url) {
            Uri u = Uri.parse(url);
            if (isYouTube(u)) runOnUiThread(() -> openOutside(u));
        }

        @JavascriptInterface
        public void share(String url) {
            if (!isYouTube(Uri.parse(url))) return;
            Intent i = new Intent(Intent.ACTION_SEND);
            i.setType("text/plain");
            i.putExtra(Intent.EXTRA_TEXT, url);
            runOnUiThread(() -> startActivity(Intent.createChooser(i, null)));
        }
    }

    private static String http(String url, String body) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        try {
            c.setConnectTimeout(15000);
            c.setReadTimeout(20000);
            c.setRequestProperty("Accept-Language", "ko-KR,ko;q=0.9,en;q=0.6");
            if (body != null && !body.isEmpty()) {
                c.setRequestMethod("POST");
                c.setDoOutput(true);
                c.setRequestProperty("Content-Type", "application/json");
                try (OutputStream o = c.getOutputStream()) { o.write(body.getBytes(StandardCharsets.UTF_8)); }
            }
            int code = c.getResponseCode();
            if (code != 200) throw new IOException("HTTP " + code);
            try (InputStream in = c.getInputStream()) {
                ByteArrayOutputStream o = new ByteArrayOutputStream();
                byte[] b = new byte[16384];
                for (int n; (n = in.read(b)) > 0; ) o.write(b, 0, n);
                return new String(o.toByteArray(), StandardCharsets.UTF_8);
            }
        } finally { c.disconnect(); }
    }
}
