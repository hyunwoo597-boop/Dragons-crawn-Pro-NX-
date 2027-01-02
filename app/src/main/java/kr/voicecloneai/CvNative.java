package kr.voicecloneai;

import java.io.IOException;

/** 감정 연기 엔진(CosyVoice 3)의 함수들. 만든 소리는 24kHz mono. */
public final class CvNative {
    private CvNative() {}

    /** steps는 소리를 다듬는 횟수. 0이면 모델의 기본값(10). */
    public static native long open(byte[] model, int threads, int steps) throws IOException;
    public static native void close(long h);
    public static native void cancel(boolean on);
    /** 녹음(16kHz와 24kHz로 바꾼 같은 소리)에서 목소리를 뽑아 path에 저장한다. said는 그 녹음에서 말한 글. 이때만 분석 모델을 연다. */
    public static native void voice(byte[] tokens, byte[] speaker, float[] pcm16, float[] pcm24, byte[] said, byte[] path) throws IOException;
    /** instruct는 어떤 감정으로 읽을지 적은 지시. 취소하면 null. */
    public static native float[] speak(long h, byte[] voice, byte[] text, byte[] instruct, int seed) throws IOException;
}
