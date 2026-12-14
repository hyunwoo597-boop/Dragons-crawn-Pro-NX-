package com.luka.ps4nx;

/** The converter shared with the Switch installer (installer/source), through ps4nx_jni.c. */
final class Native {
    static { System.loadLibrary("ps4nx"); }
    private Native() {}
    static native void init(String assetsDir, String logPath);
    static native void log(String msg);
    /** Result text, or "ERR:" + reason. updFd = -1 for no update PKG; folder (not null) = an extracted game folder. */
    static native String analyze(int baseFd, int updFd, String folder);
    static native boolean hasPrompts();
    static native String titleId();
    static native String nspName();
    static native long nspSize();
    /** out: "fd:N" for one file, "split:N,N,..." for a split NSP's parts. "OK:" + note on success, otherwise
     *  the reason. Blocks until done. */
    static native String convert(String out, String keysText, boolean switchPrompts);
    /** Bytes per part of a split NSP (FAT32 cards). */
    static final long SPLIT_PART = 0xFFFF0000L;
    /** {phase (0 = writing, 1 = verifying), done, total} */
    static native long[] progress();
    static native void cancel();
    /** The SD card's own first-screen picture, or null for the one built into the app. */
    static native void setSplash(byte[] data, boolean png);
    static native void setCover(byte[] data);
}
