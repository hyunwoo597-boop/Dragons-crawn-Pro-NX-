package kr.voicecloneai;

import java.io.IOException;

/** 자연스러운 한국어 엔진(Chatterbox)의 함수들. 소리는 24kHz mono. */
public final class CbNative {
    private CbNative() {}

    public static native long open(byte[] lm, byte[] codec, int threads) throws IOException;
    public static native void close(long h);
    public static native void cancel(boolean on);
    /** 지금 만드는 문장에서 이미 만든 칸 수. 1초에 25칸. */
    public static native int done();
    /** 녹음에서 목소리를 뽑아 path에 저장한다. */
    public static native void voice(long h, float[] pcm, int rate, byte[] path) throws IOException;
    /** guide는 문장을 따르는 세기, emotion은 감정 세기(보통 0.5). 취소하면 null. */
    public static native float[] speak(long h, byte[] voice, byte[] text, float guide, float emotion, long seed, int frames, int steps) throws IOException;
}
