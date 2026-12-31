package kr.voicecloneai.core;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** CRI 음성 묶음(AFS2)의 목차. */
final class Awb {
    interface In {
        byte[] part(long at, int n) throws IOException;
    }

    final int n;
    private final int[] at, end;   // 소리는 정렬한 자리에서 시작하고, 앞 소리의 끝은 정렬하기 전 값이다
    private final In in;

    Awb(In in) throws IOException {
        this.in = in;
        ByteBuffer h = ByteBuffer.wrap(in.part(0, 16)).order(ByteOrder.LITTLE_ENDIAN);
        if (h.getInt(0) != 0x32534641 || h.get(5) != 4 || h.getShort(6) != 2) throw new IOException("모르는 음성 묶음입니다");
        n = h.getInt(8);
        int align = h.getShort(12) & 0xFFFF;
        if (n < 1 || n > 100000 || align < 1 || h.getShort(14) != 0) throw new IOException("모르는 음성 묶음입니다");
        ByteBuffer t = ByteBuffer.wrap(in.part(16 + 2L * n, 4 * (n + 1))).order(ByteOrder.LITTLE_ENDIAN);
        at = new int[n];
        end = new int[n];
        for (int i = 0; i < n; i++) {
            at[i] = (t.getInt(4 * i) + align - 1) / align * align;
            end[i] = t.getInt(4 * i + 4);
        }
    }

    int size(int i) {
        return end[i] - at[i];
    }

    byte[] get(int i) throws IOException {
        return part(i, size(i));
    }

    /** 소리 하나의 앞부분. */
    byte[] part(int i, int most) throws IOException {
        if (size(i) < 0) throw new IOException("음성 묶음이 깨졌습니다");
        return in.part(at[i], Math.min(most, size(i)));
    }
}
