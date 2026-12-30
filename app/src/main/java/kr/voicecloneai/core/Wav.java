package kr.voicecloneai.core;

import java.io.ByteArrayOutputStream;
import java.io.IOException;

/** WAV 읽기와 쓰기. 게임에 다시 넣을 수 있도록 원본 규격(샘플레이트, 비트, 채널)을 기억한다. */
public final class Wav {
    public final int sampleRate;
    public final int bits;
    public final int channels;
    public final boolean isFloat;
    /** 채널을 합친 mono 샘플, [-1, 1]. */
    public final float[] mono;

    public Wav(int sampleRate, int bits, int channels, boolean isFloat, float[] mono) {
        this.sampleRate = sampleRate;
        this.bits = bits;
        this.channels = channels;
        this.isFloat = isFloat;
        this.mono = mono;
    }

    public double seconds() {
        return mono.length / (double) sampleRate;
    }

    public String describe() {
        return sampleRate + "Hz " + bits + "bit " + (channels == 1 ? "모노" : channels == 2 ? "스테레오" : channels + "채널");
    }

    private static int le(byte[] b, int p, int n) {
        int v = 0;
        for (int i = 0; i < n; i++) v |= (b[p + i] & 0xff) << (8 * i);
        return v;
    }

    private static boolean tag(byte[] b, int p, String t) {
        if (p + 4 > b.length) return false;
        for (int i = 0; i < 4; i++) if (b[p + i] != t.charAt(i)) return false;
        return true;
    }

    public static Wav parse(byte[] b) throws IOException {
        if (b.length < 12 || !tag(b, 0, "RIFF") || !tag(b, 8, "WAVE")) throw new IOException("WAV 파일이 아닙니다");
        int p = 12, format = 0, ch = 0, rate = 0, bits = 0;
        int dataPos = -1, dataLen = 0;
        while (p + 8 <= b.length) {
            long len = le(b, p + 4, 4) & 0xffffffffL;
            int body = p + 8;
            int avail = (int) Math.min(len, (long) b.length - body);
            if (tag(b, p, "fmt ") && avail >= 16) {
                format = le(b, body, 2);
                ch = le(b, body + 2, 2);
                rate = le(b, body + 4, 4);
                bits = le(b, body + 14, 2);
                if (format == 0xFFFE && avail >= 26) format = le(b, body + 24, 2);
            } else if (tag(b, p, "data")) {
                dataPos = body;
                dataLen = avail;
                if (format != 0) break;
            }
            long next = body + len + (len & 1);
            if (next > b.length) break;
            p = (int) next;
        }
        if (format == 0) throw new IOException("WAV 형식 정보가 없습니다");
        if (dataPos < 0) throw new IOException("WAV에 소리 데이터가 없습니다");
        boolean fl = format == 3;
        if (format != 1 && !fl) throw new IOException("압축된 WAV(형식 " + format + ")는 지원하지 않습니다");
        if (ch < 1 || ch > 8 || rate < 1000 || rate > 384000) throw new IOException("WAV 헤더 값이 잘못되었습니다");
        if (fl ? bits != 32 : (bits != 8 && bits != 16 && bits != 24 && bits != 32))
            throw new IOException(bits + "bit WAV는 지원하지 않습니다");
        int bytes = bits / 8, frame = bytes * ch, n = dataLen / frame;
        float[] m = new float[n];
        for (int i = 0; i < n; i++) {
            double sum = 0;
            for (int c = 0; c < ch; c++) sum += sample(b, dataPos + i * frame + c * bytes, bits, fl);
            m[i] = (float) (sum / ch);
        }
        return new Wav(rate, bits, ch, fl, m);
    }

    private static double sample(byte[] b, int p, int bits, boolean fl) {
        if (fl) {
            float v = Float.intBitsToFloat(le(b, p, 4));
            return Float.isNaN(v) || Float.isInfinite(v) ? 0 : v;
        }
        switch (bits) {
            case 8: return ((b[p] & 0xff) - 128) / 128.0;
            case 16: return (short) le(b, p, 2) / 32768.0;
            case 24: return ((le(b, p, 3) << 8) >> 8) / 8388608.0;
            default: return le(b, p, 4) / 2147483648.0;
        }
    }

    /** mono 샘플을 주어진 규격으로 쓴다. 채널이 여럿이면 같은 소리를 넣는다. */
    public static byte[] write(float[] x, int rate, int bits, int channels, boolean isFloat) {
        int bytes = bits / 8, frame = bytes * channels;
        int len = x.length * frame, pad = len & 1;
        byte[] out = new byte[44 + len + pad];
        put(out, 0, "RIFF");
        putLe(out, 4, 36 + len + pad, 4);
        put(out, 8, "WAVE");
        put(out, 12, "fmt ");
        putLe(out, 16, 16, 4);
        putLe(out, 20, isFloat ? 3 : 1, 2);
        putLe(out, 22, channels, 2);
        putLe(out, 24, rate, 4);
        putLe(out, 28, rate * frame, 4);
        putLe(out, 32, frame, 2);
        putLe(out, 34, bits, 2);
        put(out, 36, "data");
        putLe(out, 40, len, 4);
        // 8bit는 계단 소음이 들리므로 아주 약한 디더를 섞는다. 완전한 무음은 그대로 둔다.
        java.util.Random rnd = new java.util.Random(1);
        int p = 44;
        for (float v0 : x) {
            double v = Math.max(-1, Math.min(1, v0));
            int q;
            if (isFloat) q = Float.floatToIntBits((float) v);
            else if (bits == 8) {
                double d = v == 0 ? 0 : (rnd.nextDouble() - rnd.nextDouble()) * 0.5;
                q = clamp(Math.round(v * 127 + d) + 128, 0, 255);
            } else if (bits == 16) q = clamp(Math.round(v * 32767), -32768, 32767);
            else if (bits == 24) q = clamp(Math.round(v * 8388607), -8388608, 8388607);
            else q = clamp(Math.round(v * 2147483647.0), Integer.MIN_VALUE, Integer.MAX_VALUE);
            for (int c = 0; c < channels; c++) {
                putLe(out, p, q, bytes);
                p += bytes;
            }
        }
        if (pad == 1 && bits == 8) out[out.length - 1] = (byte) 128;
        return out;
    }

    public byte[] writeSameFormat(float[] x) {
        return write(x, sampleRate, bits, channels, isFloat);
    }

    private static int clamp(long v, int lo, int hi) {
        return (int) Math.max(lo, Math.min(hi, v));
    }

    private static void put(byte[] o, int p, String t) {
        for (int i = 0; i < t.length(); i++) o[p + i] = (byte) t.charAt(i);
    }

    private static void putLe(byte[] o, int p, int v, int n) {
        for (int i = 0; i < n; i++) o[p + i] = (byte) (v >>> (8 * i));
    }

    static byte[] readAll(java.io.InputStream in, long limit) throws IOException {
        ByteArrayOutputStream bo = new ByteArrayOutputStream();
        byte[] buf = new byte[65536];
        int n;
        while ((n = in.read(buf)) > 0) {
            if (bo.size() + (long) n > limit) throw new IOException("파일이 너무 큽니다");
            bo.write(buf, 0, n);
        }
        return bo.toByteArray();
    }
}
