package kr.voicecloneai;

import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/** 파일 선택 창(SAF)으로 고른 파일을 읽고 쓴다. */
final class Files {
    private Files() {}

    static String name(Context c, Uri u) {
        try (Cursor q = c.getContentResolver().query(u, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (q != null && q.moveToFirst() && !q.isNull(0)) return q.getString(0);
        } catch (RuntimeException ignored) {
            // 이름을 알려 주지 않는 앱도 있다
        }
        String s = u.getLastPathSegment();
        return s == null ? "파일" : s.substring(s.lastIndexOf('/') + 1);
    }

    static byte[] read(Context c, Uri u, long limit) throws IOException {
        try (InputStream in = c.getContentResolver().openInputStream(u)) {
            if (in == null) throw new IOException("파일을 열 수 없습니다");
            ByteArrayOutputStream o = new ByteArrayOutputStream();
            byte[] b = new byte[65536];
            int n;
            while ((n = in.read(b)) > 0) {
                if (o.size() + (long) n > limit) throw new IOException("파일이 너무 큽니다");
                o.write(b, 0, n);
            }
            return o.toByteArray();
        }
    }

    static void copy(Context c, Uri u, File to) throws IOException {
        File part = new File(to.getPath() + ".part");
        try (InputStream in = c.getContentResolver().openInputStream(u); OutputStream o = new FileOutputStream(part)) {
            if (in == null) throw new IOException("파일을 열 수 없습니다");
            byte[] b = new byte[1 << 17];
            int n;
            while ((n = in.read(b)) > 0) o.write(b, 0, n);
        } catch (IOException e) {
            part.delete();
            throw e;
        }
        to.delete();
        if (!part.renameTo(to)) throw new IOException("저장하지 못했습니다. 저장 공간을 확인하세요");
    }

    static OutputStream create(Context c, Uri u) throws IOException {
        OutputStream o = c.getContentResolver().openOutputStream(u, "wt");
        if (o == null) throw new IOException("저장할 파일을 열 수 없습니다");
        return o;
    }
}
