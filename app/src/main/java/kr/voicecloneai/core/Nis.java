package kr.voicecloneai.core;

import java.util.Locale;

/**
 * 페르시아의 왕자 2 NISDIGI.DAT의 압축 음성. 압축된 채 WAV 머리말만 붙은 파일을 알아보고 푼다.
 *
 * <p>data 부분: 쓰지 않는 4바이트, 샘플 수(u16), 첫 샘플(u8), 비트열(높은 비트부터). 비트열은 덩어리의 반복이다.
 * 3비트 + 2가 차분의 폭이고, 그 폭의 부호 있는 차분이 이어지다가 가장 작은 음수(100..0)가 나오면 덩어리가 끝난다.
 * 폭이 9이면 차분 없이 이전 샘플의 최상위 비트를 뒤집은 샘플 하나다.
 */
public final class Nis {
    private Nis() {}

    /** 압축 음성이면 푼 WAV를, 아니면 받은 것을 그대로 돌려준다. */
    public static byte[] restore(String name, byte[] b) {
        if (b.length < 56 || b[0] != 'R' || b[1] != 'I' || b[8] != 'W' || b[36] != 'd' || b[37] != 'a') return b;
        if ((b[20] & 255) != 1 || (b[22] & 255) != 1 || (b[34] & 255) != 8) return b;
        int count = (b[48] & 255) | (b[49] & 255) << 8;
        if (count < b.length - 60 || count > 4 * (b.length - 51) + 1) return b;
        float[] x = decode(b, count);
        if (x == null) return b;
        String s = name.toUpperCase(Locale.ROOT);
        // DAT에 10500Hz로 적혀 있는 두 항목
        int rate = s.endsWith("NIS_27022.WAV") || s.endsWith("NIS_27023.WAV") ? 10500 : 11000;
        byte[] out = Wav.write(new float[count], rate, 8, 1, false);
        for (int i = 0; i < count; i++) out[44 + i] = (byte) Math.round(x[i]);
        return out;
    }

    /** 샘플 수와 비트열의 끝이 정확히 맞을 때만 결과를 준다. */
    private static float[] decode(byte[] b, int count) {
        final int end = b.length * 8;
        int bit = 51 * 8, i = 0, s = b[50] & 255, last = 9;
        float[] x = new float[count];
        x[i++] = s;
        while (i < count) {
            if (bit + 3 > end) return null;
            int w = bits(b, bit, 3) + 2;
            bit += 3;
            last = w;
            if (w == 9) {
                s ^= 128;
                x[i++] = s;
                continue;
            }
            int m = 1 << (w - 1);
            while (i < count) {
                if (bit + w > end) return null;
                int d = bits(b, bit, w);
                bit += w;
                if (d == m) break;
                s = (s + (d < m ? d : d - 2 * m)) & 255;
                x[i++] = s;
            }
        }
        // 마지막 덩어리도 끝 표시로 닫히고, 남는 비트는 바이트를 채우는 0뿐이다
        if (last != 9) {
            if (bit + last > end || bits(b, bit, last) != 1 << (last - 1)) return null;
            bit += last;
        }
        return end - bit < 8 && bits(b, bit, end - bit) == 0 ? x : null;
    }

    private static int bits(byte[] b, int at, int n) {
        int v = 0;
        for (int k = 0; k < n; k++, at++) v = v << 1 | (b[at >> 3] >> (7 - (at & 7)) & 1);
        return v;
    }
}
