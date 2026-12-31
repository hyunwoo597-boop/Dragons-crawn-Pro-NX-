package kr.voicecloneai;

import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;

import kr.voicecloneai.core.Dsp;

/** 짧은 소리 하나를 재생한다. 새로 틀면 앞의 것은 멈춘다. */
final class Player {
    private AudioTrack track;
    private int length;
    private Runnable then;
    private final android.os.Handler clock = new android.os.Handler(android.os.Looper.getMainLooper());
    private final Runnable watch = new Runnable() {
        @Override
        public void run() {
            if (track == null || then == null) return;
            if (track.getPlaybackHeadPosition() < length) {
                clock.postDelayed(this, 100);
                return;
            }
            Runnable r = then;
            then = null;
            r.run();
        }
    };

    /** 끝까지 들으면 done을 부른다. 도중에 멈추면 부르지 않는다. */
    void play(float[] x, int rate, Runnable done) {
        play(x, rate);
        if (track == null) return;
        then = done;
        clock.postDelayed(watch, 100);
    }

    /** 잠깐 멈추거나 이어서 튼다. */
    void pause(boolean on) {
        if (track == null) return;
        if (on) track.pause();
        else track.play();
    }

    void play(float[] x, int rate) {
        stop();
        if (x.length == 0) return;
        if (rate < 8000 || rate > 48000) {
            int to = rate < 8000 ? 16000 : 48000;
            x = Dsp.resample(x, rate, to);
            rate = to;
        }
        short[] s = new short[x.length];
        for (int i = 0; i < x.length; i++) s[i] = (short) (Math.max(-1, Math.min(1, x[i])) * 32767);
        track = new AudioTrack.Builder()
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build())
                .setAudioFormat(new AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT).setSampleRate(rate)
                        .setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
                .setTransferMode(AudioTrack.MODE_STATIC).setBufferSizeInBytes(s.length * 2).build();
        track.write(s, 0, s.length);
        length = s.length;
        track.play();
    }

    void stop() {
        clock.removeCallbacks(watch);
        then = null;
        if (track != null) track.release();
        track = null;
    }
}
