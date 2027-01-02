package kr.voicecloneai;

import java.io.IOException;

/** 고품질 음성 엔진(qwentts.cpp)의 함수들. 소리는 24kHz mono. */
public final class HqNative {
    private HqNative() {}

    public static native long open(byte[] talker, byte[] codec) throws IOException;
    public static native void close(long h);
    public static native void cancel(boolean on);
    /** 지금 만드는 문장에서 이미 만든 샘플 수. */
    public static native int done();
    /** {음색 길이, 부호 줄 수, 부호 칸 수, 음색(실수의 비트)..., 부호...}. speakerOnly면 음색만 뽑는다(빠름). */
    public static native int[] extract(long h, float[] pcm, boolean speakerOnly) throws IOException;
    /** 취소하면 null. */
    public static native float[] speak(long h, int[] voice, byte[] said, byte[] text, long seed, int frames) throws IOException;
    /** 모델에 든 목소리(speaker, 예: sohee)로, 지시(instruct)대로 말한다. 목소리를 새로 지어내는 모델이면 speaker를 비운다. 취소하면 null. */
    public static native float[] act(long h, byte[] speaker, byte[] instruct, byte[] text, long seed, int frames) throws IOException;
}
