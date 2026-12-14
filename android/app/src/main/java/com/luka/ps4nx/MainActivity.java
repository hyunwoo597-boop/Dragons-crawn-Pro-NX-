package com.luka.ps4nx;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.AssetManager;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

/** PS4 fPKG -> installable Switch NSP, written straight to the Switch SD card in the phone. */
public class MainActivity extends Activity {
    private static final int REQ_SD = 1, REQ_BASE = 2, REQ_UPD = 3, REQ_KEYS = 4, REQ_FOLDER = 5, REQ_READ = 6;
    private static final String CREDIT = "제작자 : 디시인사이드 스위치CFW 갤러리 -루카-";
    private static final String[] DCP_IDS = {"CUSA10209", "CUSA07001", "CUSA10454", "CUSA10487"};

    private SharedPreferences prefs;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private Uri sdTree, baseUri, updUri;
    private String gameFolder;          // an extracted game folder (a real path: needs all-files access)
    private boolean folderPickPending;  // asked for the permission; pick the folder once it is granted
    private String keysText;
    private boolean analyzed, busy;
    private File logFile;

    private TextView sdStatus, keysStatus, baseStatus, updStatus, folderStatus, result, progressText;
    private Button btnSd, btnKeys, btnBase, btnUpd, btnUpdClear, btnFolder, btnAnalyze, btnConvert, btnCancel, btnLog;
    private CheckBox chkPrompts;
    private ProgressBar progress;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences("ps4nx", MODE_PRIVATE);
        buildUi();
        File assets = new File(getFilesDir(), "assets");
        try { unpackAssets(assets); } catch (Exception e) { toastDialog("앱 파일을 준비하지 못했어요: " + e); }
        File logDir = getExternalFilesDir(null) != null ? new File(getExternalFilesDir(null), "logs") : new File(getFilesDir(), "logs");
        logDir.mkdirs();
        logFile = new File(logDir, "installer.log");
        Native.init(assets.getAbsolutePath(), logFile.getAbsolutePath());
        String t = prefs.getString("sd", null);
        if (t != null) { sdTree = Uri.parse(t); if (!hasPermission(sdTree)) sdTree = null; }
        File kf = new File(getFilesDir(), "prod.keys");
        if (kf.exists()) keysText = readFile(kf);
        if (sdTree != null && keysText == null) findKeysOnSd();
        refresh();
    }

    // ---------------- UI ----------------
    private TextView text(LinearLayout p, String s, float size, int color, boolean bold) {
        TextView v = new TextView(this);
        v.setText(s); v.setTextSize(size); v.setTextColor(color);
        if (bold) v.setTypeface(Typeface.DEFAULT_BOLD);
        v.setPadding(0, dp(4), 0, dp(4));
        p.addView(v);
        return v;
    }
    private Button button(LinearLayout p, String s, View.OnClickListener l) {
        Button v = new Button(this);
        v.setText(s); v.setAllCaps(false); v.setOnClickListener(l);
        p.addView(v, new LinearLayout.LayoutParams(-1, -2));
        return v;
    }
    private int dp(int v) { return (int) (v * getResources().getDisplayMetrics().density + 0.5f); }

    private void buildUi() {
        ScrollView sv = new ScrollView(this);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(16), dp(12), dp(16), dp(24));
        sv.addView(root);
        sv.setBackgroundColor(Color.rgb(24, 26, 32));
        int fg = Color.rgb(235, 235, 240), dim = Color.rgb(160, 165, 180), acc = Color.rgb(90, 180, 255);

        TextView credit = text(root, CREDIT, 11, dim, false);
        credit.setGravity(Gravity.END);
        text(root, "PS4NX 이식기", 24, fg, true);
        text(root, "PS4 게임(fPKG)을 스위치에 설치할 수 있는 NSP로 바꿔 스위치 SD카드에 바로 저장해요.", 13, dim, false);

        text(root, "① 스위치 SD카드", 16, acc, true);
        sdStatus = text(root, "", 13, fg, false);
        btnSd = button(root, "SD카드 선택 (SD카드 맨 위 폴더)", v -> pickSd());
        keysStatus = text(root, "", 13, fg, false);
        btnKeys = button(root, "prod.keys 직접 선택", v -> pickFile(REQ_KEYS));

        text(root, "② PS4 게임 (PKG 또는 압축 푼 폴더)", 16, acc, true);
        baseStatus = text(root, "", 13, fg, false);
        btnBase = button(root, "본체 PKG 선택", v -> pickFile(REQ_BASE));
        updStatus = text(root, "", 13, fg, false);
        btnUpd = button(root, "업데이트 PKG 선택 (있으면)", v -> pickFile(REQ_UPD));
        btnUpdClear = button(root, "업데이트 PKG 빼기", v -> { updUri = null; analyzed = false; refresh(); });
        text(root, "또는", 12, dim, false);
        folderStatus = text(root, "", 13, fg, false);
        btnFolder = button(root, "압축 푼 게임 폴더 선택 (eboot.bin, sce_sys가 있는 폴더)", v -> pickFolder());
        btnAnalyze = button(root, "분석하기", v -> analyze());

        result = text(root, "", 13, fg, false);
        result.setTextIsSelectable(true);
        chkPrompts = new CheckBox(this);
        chkPrompts.setText("게임 안 버튼 표시를 스위치 버튼(A/B/X/Y)으로");
        chkPrompts.setTextColor(fg);
        chkPrompts.setChecked(true);
        root.addView(chkPrompts);

        text(root, "③ NSP 만들기", 16, acc, true);
        btnConvert = button(root, "NSP 만들기 (SD카드 ps4nx/nsp 폴더에 저장)", v -> convert());
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(1000);
        root.addView(progress, new LinearLayout.LayoutParams(-1, -2));
        progressText = text(root, "", 13, fg, false);
        btnCancel = button(root, "취소", v -> { Native.cancel(); progressText.setText("취소하는 중..."); });

        text(root, "기타", 16, acc, true);
        btnLog = button(root, "로그 보내기 (문제 알릴 때)", v -> shareLog());
        text(root, "• prod.keys는 Lockpick_RCM으로 뽑은 이 스위치의 키예요. SD카드의 switch/prod.keys를 자동으로 찾아요.\n"
                + "• 4GB가 넘는 NSP는 FAT32 SD카드면 분할 NSP(폴더)로, exFAT면 한 파일로 저장할 수 있어요. "
                + "분할 NSP는 스위치에서 PS4 이식 설치기를 한 번 켜면 설치할 수 있게 설정돼요.\n"
                + "• 만드는 동안 앱을 켜 둔 채로 두세요 (화면은 꺼지지 않게 해 둬요).\n"
                + "• 다 되면 SD카드를 스위치에 꽂고 DBI 등으로 ps4nx/nsp 폴더의 NSP를 설치하세요.", 12, dim, false);
        setContentView(sv);
    }

    private void refresh() {
        sdStatus.setText(sdTree != null ? "선택됨: " + treeLabel(sdTree) : "아직 선택 안 함");
        keysStatus.setText(keysText != null ? "prod.keys: 준비됨" : "prod.keys: 없음 (SD카드의 switch/prod.keys 또는 직접 선택)");
        baseStatus.setText(baseUri != null ? "본체: " + displayName(baseUri) : "본체: 선택 안 함");
        folderStatus.setText(gameFolder != null ? "폴더: " + gameFolder : "폴더: 선택 안 함");
        updStatus.setText(updUri != null ? "업데이트: " + displayName(updUri) : "업데이트: 없음");
        btnUpdClear.setVisibility(updUri != null ? View.VISIBLE : View.GONE);
        chkPrompts.setVisibility(analyzed && Native.hasPrompts() ? View.VISIBLE : View.GONE);
        boolean idle = !busy;
        for (Button b : new Button[]{btnSd, btnKeys, btnBase, btnUpd, btnUpdClear, btnFolder}) b.setEnabled(idle);
        btnAnalyze.setEnabled(idle && (baseUri != null || gameFolder != null));
        btnConvert.setEnabled(idle && analyzed && sdTree != null && keysText != null);
        btnCancel.setVisibility(busy ? View.VISIBLE : View.GONE);
        progress.setVisibility(busy ? View.VISIBLE : View.GONE);
        if (busy) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    private void toastDialog(String msg) {
        new AlertDialog.Builder(this).setMessage(msg).setPositiveButton("확인", null).show();
    }

    // ---------------- pickers ----------------
    /** Reading an extracted folder file by file needs real paths, so all-files access (or the old read permission). */
    private boolean hasFileAccess() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return checkSelfPermission(android.Manifest.permission.READ_EXTERNAL_STORAGE) == android.content.pm.PackageManager.PERMISSION_GRANTED;
    }

    private void pickFolder() {
        if (!hasFileAccess()) {
            folderPickPending = true;
            if (Build.VERSION.SDK_INT >= 30) {
                new AlertDialog.Builder(this)
                        .setMessage("압축 푼 폴더의 파일을 하나씩 읽으려면 '모든 파일 접근' 권한이 필요해요.\n\n다음 화면에서 PS4NX 이식기를 허용한 뒤 돌아와 주세요.")
                        .setPositiveButton("설정 열기", (d, w) -> {
                            try {
                                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                        Uri.parse("package:" + getPackageName())));
                            } catch (Exception e) {
                                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                            }
                        })
                        .setNegativeButton("취소", (d, w) -> folderPickPending = false)
                        .show();
            } else {
                requestPermissions(new String[]{android.Manifest.permission.READ_EXTERNAL_STORAGE}, REQ_READ);
            }
            return;
        }
        folderPickPending = false;
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        startActivityForResult(i, REQ_FOLDER);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (folderPickPending && hasFileAccess()) pickFolder();
    }

    @Override
    public void onRequestPermissionsResult(int req, String[] perms, int[] results) {
        super.onRequestPermissionsResult(req, perms, results);
        if (req == REQ_READ && folderPickPending) {
            if (hasFileAccess()) pickFolder();
            else { folderPickPending = false; toastDialog("파일 읽기 권한이 없어서 폴더를 열 수 없어요."); }
        }
    }

    /** A folder picked in the system file picker, as a path (internal storage or an SD card). */
    private static String treeToPath(Uri tree) {
        if (!"com.android.externalstorage.documents".equals(tree.getAuthority())) {
            String id = DocumentsContract.getTreeDocumentId(tree);
            return id != null && id.startsWith("raw:") ? id.substring(4) : null;
        }
        String id = DocumentsContract.getTreeDocumentId(tree);
        int colon = id.indexOf(':');
        if (colon < 0) return null;
        String volume = id.substring(0, colon), rest = id.substring(colon + 1);
        String root = "primary".equalsIgnoreCase(volume) ? Environment.getExternalStorageDirectory().getAbsolutePath()
                : "/storage/" + volume;
        return rest.isEmpty() ? root : root + "/" + rest;
    }

    private static boolean isGameFolder(File dir) {
        return new File(dir, "eboot.bin").isFile() && new File(dir, "sce_sys/param.sfo").isFile();
    }

    /** The picked folder, or the one game folder inside it (a folder that holds CUSA00000-app/, say). */
    private static File findGameFolder(File dir) {
        if (isGameFolder(dir)) return dir;
        File[] kids = dir.listFiles();
        if (kids != null) for (File k : kids) if (k.isDirectory() && isGameFolder(k)) return k;
        return null;
    }

    private void pickSd() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(i, REQ_SD);
    }
    private void pickFile(int req) {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        startActivityForResult(i, req);
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (res != RESULT_OK || data == null || data.getData() == null) return;
        Uri u = data.getData();
        switch (req) {
            case REQ_SD:
                try {
                    getContentResolver().takePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
                } catch (Exception ignored) { }
                sdTree = u;
                prefs.edit().putString("sd", u.toString()).apply();
                Native.log("app: SD카드 선택 " + treeLabel(u));
                findKeysOnSd();
                break;
            case REQ_KEYS:
                setKeys(readUri(u), "직접 선택");
                break;
            case REQ_FOLDER: {
                String path = treeToPath(u);
                File dir = path != null ? findGameFolder(new File(path)) : null;
                if (dir == null) {
                    toastDialog(path == null
                            ? "이 위치는 경로로 읽을 수 없어요. 내장 저장소나 SD카드의 폴더를 골라 주세요."
                            : "이 폴더에 eboot.bin과 sce_sys/param.sfo가 없어요.\n압축 푼 게임 폴더(그 안에 eboot.bin이 있는 폴더)를 골라 주세요.\n\n" + path);
                    break;
                }
                gameFolder = dir.getAbsolutePath();
                baseUri = null; updUri = null; analyzed = false; result.setText("");
                Native.log("app: 압축 푼 폴더 " + gameFolder);
                break;
            }
            case REQ_BASE:
                gameFolder = null;
                baseUri = u; analyzed = false; result.setText("");
                Native.log("app: 본체 PKG " + displayName(u));
                break;
            case REQ_UPD:
                gameFolder = null;
                updUri = u; analyzed = false; result.setText("");
                Native.log("app: 업데이트 PKG " + displayName(u));
                break;
        }
        refresh();
    }

    private void setKeys(String t, String from) {
        if (t == null || !t.contains("header_key") || !t.contains("key_area_key_application_00")) {
            if (from != null && !from.equals("SD")) toastDialog("prod.keys에 header_key 또는 key_area_key_application_00이 없어요.");
            return;
        }
        keysText = t;
        try (FileOutputStream o = new FileOutputStream(new File(getFilesDir(), "prod.keys"))) { o.write(t.getBytes(StandardCharsets.UTF_8)); } catch (Exception ignored) { }
        Native.log("app: prod.keys 준비됨 (" + from + ")");
    }

    private void findKeysOnSd() {
        if (sdTree == null) return;
        Uri root = rootDoc(sdTree);
        Uri sw = child(root, "switch");
        Uri k = sw != null ? child(sw, "prod.keys") : null;
        if (k == null) k = child(root, "prod.keys");
        if (k != null) setKeys(readUri(k), "SD");
    }

    // ---------------- work ----------------
    private void analyze() {
        busy = true; analyzed = false; refresh();
        result.setText(gameFolder != null ? "분석하는 중... (폴더를 읽고 있어요)" : "분석하는 중... (PKG를 읽고 있어요)");
        final Uri b = baseUri, u = updUri;
        final String folder = gameFolder;
        new Thread(() -> {
            String r;
            ParcelFileDescriptor pb = null, pu = null;
            try {
                if (folder != null) {
                    r = Native.analyze(-1, -1, folder);
                } else {
                    pb = getContentResolver().openFileDescriptor(b, "r");
                    if (u != null) pu = getContentResolver().openFileDescriptor(u, "r");
                    r = Native.analyze(pb.getFd(), pu != null ? pu.getFd() : -1, null);
                }
            } catch (Exception e) {
                r = "ERR:PKG를 열 수 없어요: " + e.getMessage();
            } finally {
                closeQuiet(pb); closeQuiet(pu);   // the converter keeps its own copies
            }
            final String res = r;
            ui.post(() -> {
                busy = false;
                if (res.startsWith("ERR:")) { analyzed = false; result.setText("분석 실패: " + res.substring(4)); }
                else {
                    analyzed = true;
                    String s = res;
                    if (Native.nspSize() >= 0xFFFFFFFFL) s += "\n※ NSP가 4GB보다 커요. FAT32 SD카드면 '분할 저장'으로 만들어요.";
                    result.setText(s);
                    chkPrompts.setChecked(true);
                }
                refresh();
            });
        }).start();
    }

    /** Over 4 GB: a FAT32 card can only take a split NSP (folder of parts); exFAT can take one file. */
    private void convert() {
        if (Native.nspSize() < 0xFFFFFFFFL) { convert(false); return; }
        final boolean lastSplit = prefs.getBoolean("split", true);
        new AlertDialog.Builder(this)
                .setTitle("NSP가 4GB보다 커요")
                .setMessage("SD카드 형식에 맞게 골라 주세요.\n\n"
                        + "• 분할 저장: FAT32 카드용 (모르면 이걸 고르세요). '이름.nsp' 폴더 안에 00, 01… 조각으로 저장해요. "
                        + "스위치에서 PS4 이식 설치기를 한 번 켜면 폴더가 하나의 NSP로 보이게 자동 설정돼요.\n\n"
                        + "• 한 파일: exFAT 카드용." + (lastSplit ? "" : "\n\n(지난번엔 한 파일을 골랐어요)"))
                .setPositiveButton("분할 저장 (FAT32)", (d, w) -> { prefs.edit().putBoolean("split", true).apply(); convert(true); })
                .setNegativeButton("한 파일 (exFAT)", (d, w) -> { prefs.edit().putBoolean("split", false).apply(); convert(false); })
                .setNeutralButton("취소", null)
                .show();
    }

    private void convert(final boolean split) {
        final String name = Native.nspName(), tid = Native.titleId();
        final boolean prompts = chkPrompts.getVisibility() == View.VISIBLE && chkPrompts.isChecked();
        final Uri root = rootDoc(sdTree);
        final java.util.List<Uri> partUris = new java.util.ArrayList<>();
        Uri out;
        try {
            Uri dir = mkdirs(root, "ps4nx", "nsp");
            Uri old = child(dir, name);
            if (old != null) DocumentsContract.deleteDocument(getContentResolver(), old);
            if (split) {
                out = DocumentsContract.createDocument(getContentResolver(), dir, DocumentsContract.Document.MIME_TYPE_DIR, name);
                if (out == null) throw new Exception("폴더를 만들 수 없어요");
                // The size estimate is an upper bound: parts left empty are deleted afterwards.
                final long count = Math.min(32, (Native.nspSize() + Native.SPLIT_PART - 1) / Native.SPLIT_PART);
                for (int i = 0; i < count; ++i) {
                    Uri part = DocumentsContract.createDocument(getContentResolver(), out, "application/octet-stream",
                            String.format(Locale.ROOT, "%02d", i));
                    if (part == null) throw new Exception("조각 파일을 만들 수 없어요");
                    partUris.add(part);
                }
            } else {
                out = DocumentsContract.createDocument(getContentResolver(), dir, "application/octet-stream", name);
                if (out == null) throw new Exception("파일을 만들 수 없어요");
                partUris.add(out);
            }
        } catch (Exception e) {
            toastDialog("SD카드에 파일을 만들 수 없어요. SD카드를 다시 선택해 주세요.\n(" + e.getMessage() + ")");
            Native.log("app: 출력 파일 만들기 실패 " + e);
            return;
        }
        final Uri outUri = out;
        busy = true; refresh();
        progress.setProgress(0);
        progressText.setText("준비하는 중...");
        final long t0 = System.currentTimeMillis();
        Native.log("app: NSP 만들기 시작 ps4nx/nsp/" + name + (split ? " (분할 " + partUris.size() + "조각)" : "")
                + (prompts ? " (스위치 버튼)" : " (PS4 버튼)"));
        final Runnable poll = new Runnable() {
            @Override public void run() {
                if (!busy) return;
                long[] p = Native.progress();
                if (p[2] > 0) {
                    double f = (double) p[1] / p[2];
                    progress.setProgress((int) (f * 1000));
                    double sec = (System.currentTimeMillis() - t0) / 1000.0;
                    String what = p[0] == 0 ? "게임 데이터 쓰는 중" : "확인(해시) 계산 중";
                    progressText.setText(String.format(Locale.KOREA, "%s  %.1f%%\n%.2f / %.2f GB  ·  %d분 %02d초 지남",
                            what, f * 100, p[1] / 1073741824.0, p[2] / 1073741824.0, (int) sec / 60, (int) sec % 60));
                }
                ui.postDelayed(this, 500);
            }
        };
        ui.post(poll);
        new Thread(() -> {
            String r;
            final java.util.List<ParcelFileDescriptor> fds = new java.util.ArrayList<>();
            final java.util.List<Uri> empty = new java.util.ArrayList<>();
            try {
                StringBuilder spec = new StringBuilder(split ? "split:" : "fd:");
                for (int i = 0; i < partUris.size(); ++i) {
                    ParcelFileDescriptor pfd = getContentResolver().openFileDescriptor(partUris.get(i), "rw");
                    fds.add(pfd);
                    spec.append(i == 0 ? "" : ",").append(pfd.getFd());
                }
                exefsNote = "";
                loadSdSplash();
                r = Native.convert(spec.toString(), keysText, prompts);
                if (split) for (int i = 1; i < fds.size(); ++i) if (fds.get(i).getStatSize() == 0) empty.add(partUris.get(i));
            } catch (Exception e) {
                r = "SD카드에 쓸 수 없어요: " + e.getMessage();
            } finally {
                for (ParcelFileDescriptor pfd : fds) closeQuiet(pfd);
            }
            boolean ok = r.startsWith("OK:");
            String note = ok ? r.substring(3) : r;
            if (!ok) { try { DocumentsContract.deleteDocument(getContentResolver(), outUri); } catch (Exception ignored) { } }
            else {
                for (Uri u : empty) { try { DocumentsContract.deleteDocument(getContentResolver(), u); } catch (Exception ignored) { } }
                writeDcpIni(root, tid);
                exefsNote = renameOldExefs(root, name);
            }
            final int parts = partUris.size() - empty.size();
            final long mins = (System.currentTimeMillis() - t0) / 60000;
            ui.post(() -> {
                busy = false;
                ui.removeCallbacks(poll);
                refresh();
                if (ok) {
                    progressText.setText("완료 (" + mins + "분)");
                    String where = split
                            ? "SD카드: ps4nx/nsp/" + name + " (폴더, " + parts + "조각)\n\n"
                              + "스위치에서 'PS4 이식 설치기'를 한 번 실행하세요. 이 폴더를 하나의 NSP로 보이게 설정해 줘요(아카이브 비트). "
                              + "NX-Shell 등으로 폴더에 아카이브 비트를 직접 켜도 돼요.\n\n그다음 DBI 등으로 설치하세요."
                            : "SD카드: ps4nx/nsp/" + name + "\n\nSD카드를 스위치에 꽂고 DBI 등으로 설치하세요.";
                    toastDialog("NSP를 만들었어요!\n\n" + (note.isEmpty() ? "" : note + "\n\n") + where + exefsNote);
                } else {
                    progressText.setText("실패: " + note);
                    toastDialog("NSP를 만들지 못했어요.\n\n" + note
                            + (split ? "" : "\n\n4GB가 넘는데 FAT32 카드라면 '분할 저장'으로 다시 해 보세요.")
                            + "\n\n'로그 보내기'로 알려 주시면 고칠게요.");
                }
            });
        }).start();
    }

    /** Dragon's Crown Pro: Korean in-game text by default (same as the Switch installer). */
    private void writeDcpIni(Uri root, String tid) {
        boolean dcp = false;
        for (String s : DCP_IDS) if (s.equals(tid)) dcp = true;
        if (!dcp) return;
        try {
            Uri user = mkdirs(root, "switch", "ps4nx", tid, "user");
            if (child(user, "dcp.ini") != null) return;
            Uri f = DocumentsContract.createDocument(getContentResolver(), user, "application/octet-stream", "dcp.ini");
            try (OutputStream o = getContentResolver().openOutputStream(f, "w")) { o.write("text_language=korean\n".getBytes(StandardCharsets.UTF_8)); }
            Native.log("app: switch/ps4nx/" + tid + "/user/dcp.ini 만듦 (한국어 텍스트)");
        } catch (Exception e) {
            Native.log("app: dcp.ini 만들기 실패 " + e);
        }
    }

    private void shareLog() {
        String t = "";
        try (RandomAccessFile f = new RandomAccessFile(logFile, "r")) {
            long n = f.length(), from = Math.max(0, n - 200_000);
            byte[] b = new byte[(int) (n - from)];
            f.seek(from); f.readFully(b);
            t = new String(b, StandardCharsets.UTF_8);
        } catch (Exception e) { t = "로그를 읽을 수 없어요: " + e; }
        Intent i = new Intent(Intent.ACTION_SEND);
        i.setType("text/plain");
        i.putExtra(Intent.EXTRA_SUBJECT, "PS4NX 이식기 로그");
        i.putExtra(Intent.EXTRA_TEXT, t);
        startActivity(Intent.createChooser(i, "로그 보내기"));
    }

    // ---------------- documents ----------------
    private boolean hasPermission(Uri tree) {
        for (android.content.UriPermission p : getContentResolver().getPersistedUriPermissions())
            if (p.getUri().equals(tree) && p.isWritePermission()) return true;
        return false;
    }
    private volatile String exefsNote = "";

    /** An exefs override left from an earlier test (atmosphere/contents/<TID>/exefs/main) would run instead of the
     *  runtime in the new NSP: rename it to main.old. The Switch title ID is the one in the NSP's name. */
    private String renameOldExefs(Uri root, String nspName) {
        try {
            int a = nspName.lastIndexOf('['), b = nspName.lastIndexOf(']');
            if (a < 0 || b <= a) return "";
            Uri dir = child(root, "atmosphere");
            if (dir != null) dir = child(dir, "contents");
            if (dir != null) dir = child(dir, nspName.substring(a + 1, b));
            if (dir != null) dir = child(dir, "exefs");
            if (dir == null) return "";
            int moved = 0;
            for (String n : new String[]{"main", "main.npdm"}) {
                Uri f = child(dir, n);
                if (f == null) continue;
                Uri old = child(dir, n + ".old");
                if (old != null) DocumentsContract.deleteDocument(getContentResolver(), old);
                if (DocumentsContract.renameDocument(getContentResolver(), f, n + ".old") != null) ++moved;
            }
            if (moved == 0) return "";
            Native.log("app: 예전 런타임 atmosphere/contents/" + nspName.substring(a + 1, b) + "/exefs/main -> main.old");
            return "\n\nSD카드에 남아 있던 예전 main(atmosphere/contents/" + nspName.substring(a + 1, b)
                    + "/exefs)을 main.old로 바꿨어요. 이제 새 NSP의 런타임이 실행돼요.";
        } catch (Exception e) {
            return "";
        }
    }

    private Uri rootDoc(Uri tree) {
        return DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree));
    }
    private Uri child(Uri parentDoc, String name) {
        Uri kids = DocumentsContract.buildChildDocumentsUriUsingTree(sdTree, DocumentsContract.getDocumentId(parentDoc));
        try (Cursor c = getContentResolver().query(kids, new String[]{DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME}, null, null, null)) {
            if (c != null) while (c.moveToNext())
                if (name.equalsIgnoreCase(c.getString(1))) return DocumentsContract.buildDocumentUriUsingTree(sdTree, c.getString(0));
        } catch (Exception ignored) { }
        return null;
    }
    /** switch/ps4nx/splash.png|jpg (first screen) and cover.png|jpg (home-menu cover) on the SD card replace the app's own. */
    private void loadSdSplash() {
        Native.setSplash(null, false);
        Native.setCover(null);
        try {
            if (sdTree == null) return;
            Uri dir = child(rootDoc(sdTree), "switch");
            if (dir != null) dir = child(dir, "ps4nx");
            if (dir == null) return;
            for (String name : new String[]{"splash.png", "splash.jpg"}) {
                byte[] b = readSmall(dir, name);
                if (b != null) { Native.setSplash(b, name.endsWith(".png")); Native.log("app: 첫 화면 그림 SD카드 switch/ps4nx/" + name + " 사용"); break; }
            }
            for (String name : new String[]{"cover.png", "cover.jpg"}) {
                byte[] b = readSmall(dir, name);
                if (b != null) { Native.setCover(b); Native.log("app: 홈 화면 표지 SD카드 switch/ps4nx/" + name + " 사용"); break; }
            }
        } catch (Exception e) {
            Native.log("app: SD카드 그림 읽기 실패 " + e);
        }
    }

    private byte[] readSmall(Uri dir, String name) {
        Uri f = child(dir, name);
        if (f == null) return null;
        try (InputStream in = getContentResolver().openInputStream(f)) {
            java.io.ByteArrayOutputStream b = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[1 << 16]; int n;
            while ((n = in.read(buf)) > 0) b.write(buf, 0, n);
            return b.size() > 0 && b.size() < (32 << 20) ? b.toByteArray() : null;
        } catch (Exception e) {
            return null;
        }
    }

    private Uri mkdirs(Uri parent, String... names) throws Exception {
        Uri cur = parent;
        for (String n : names) {
            Uri c = child(cur, n);
            if (c == null) c = DocumentsContract.createDocument(getContentResolver(), cur, DocumentsContract.Document.MIME_TYPE_DIR, n);
            if (c == null) throw new Exception(n + " 폴더를 만들 수 없어요");
            cur = c;
        }
        return cur;
    }
    private String treeLabel(Uri tree) {
        String id = DocumentsContract.getTreeDocumentId(tree);
        return id.replace("primary:", "내장 저장소/").replace(":", " / ");
    }
    private String displayName(Uri u) {
        try (Cursor c = getContentResolver().query(u, new String[]{OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE}, null, null, null)) {
            if (c != null && c.moveToFirst())
                return c.getString(0) + String.format(Locale.KOREA, " (%.2f GB)", c.getLong(1) / 1073741824.0);
        } catch (Exception ignored) { }
        return u.getLastPathSegment();
    }
    private String readUri(Uri u) {
        try (InputStream in = getContentResolver().openInputStream(u)) { return readAll(in); } catch (Exception e) { return null; }
    }
    private static String readFile(File f) {
        try (InputStream in = new FileInputStream(f)) { return readAll(in); } catch (Exception e) { return null; }
    }
    private static String readAll(InputStream in) throws Exception {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] b = new byte[16384]; int n;
        while ((n = in.read(b)) > 0) { o.write(b, 0, n); if (o.size() > 1 << 20) break; }
        return new String(o.toByteArray(), StandardCharsets.UTF_8);
    }
    private static void closeQuiet(ParcelFileDescriptor p) { try { if (p != null) p.close(); } catch (Exception ignored) { } }

    /** Runtime (NSO, npdm, nx.ini) and button patches from the APK, unpacked once per app update. */
    private void unpackAssets(File dst) throws Exception {
        long stamp = getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
        if (prefs.getLong("assets", 0) == stamp && new File(dst, "runtime/main").exists()) return;
        AssetManager am = getAssets();
        for (String dir : new String[]{"runtime", "prompts", "splash", "covers"}) {
            String[] list = am.list(dir);
            if (list == null) continue;
            File d = new File(dst, dir); d.mkdirs();
            for (String f : list) {
                try (InputStream in = am.open(dir + "/" + f); OutputStream o = new FileOutputStream(new File(d, f))) {
                    byte[] b = new byte[1 << 16]; int n;
                    while ((n = in.read(b)) > 0) o.write(b, 0, n);
                }
            }
        }
        prefs.edit().putLong("assets", stamp).apply();
    }

    @Override
    public void onBackPressed() {
        if (busy) { toastDialog("작업 중이에요. 그만두려면 '취소'를 눌러 주세요."); return; }
        super.onBackPressed();
    }

}
