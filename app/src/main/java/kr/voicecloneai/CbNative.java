package kr.voicecloneai;

import java.io.IOException;

/** 자연스러운 한국어 엔진(Chatterbox)의 함수들. 소리는 24kHz mono. */
public final class CbNative {
    private CbNative() {}

    /** steps는 소리를 다듬는 횟수, prompt는 원본 소리를 몇 초 들려줄지. 0이면 모델의 기본값. */
    public static native long open(byte[] lm, byte[] codec, int threads, int steps, float prompt) throws IOException;
    public static native void close(long h);
    public static native void cancel(boolean on);
    /** 지금 만드는 문장에서 이미 만든 칸 수. 1초에 25칸. */
    public static native int done();
    /** 녹음에서 목소리를 뽑아 path에 저장한다. */
    public static native void voice(long h, float[] pcm, int rate, byte[] path) throws IOException;
    /** guide는 문장을 따르는 세기, emotion은 감정 세기(보통 0.5). 취소하면 null. */
    public static native float[] speak(long h, byte[] voice, byte[] text, float guide, float emotion, long seed, int frames) throws IOException;
    /** voice의 음색은 그대로 두고 말투만 pcm(6초보다 길게)에서 뽑아, 새 목소리로 path에 저장한다. */
    public static native void style(long h, byte[] voice, float[] pcm, int rate, byte[] path) throws IOException;
    /** 말한 그대로 두고 목소리만 바꾼다. 한 번에 10초까지. */
    public static native float[] convert(long h, byte[] voice, float[] pcm, int rate) throws IOException;
}
