package kr.voicecloneai;

/** 번역 라이브러리(llama.cpp)의 함수들. 글은 모두 UTF-8 바이트로 주고받는다. */
public final class MtNative {
    private MtNative() {}

    public static native long open(byte[] path, int threads, boolean fast);
    public static native void close(long h);
    public static native void cancel(boolean on);
    /** 취소하거나 실패하면 null. */
    public static native byte[] run(long h, byte[] head, byte[] text, byte[] tail);
}
