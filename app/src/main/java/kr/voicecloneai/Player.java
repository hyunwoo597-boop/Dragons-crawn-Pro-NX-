package kr.voicecloneai;

import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;

import kr.voicecloneai.core.Dsp;

/** 짧은 소리 하나를 재생한다. 새로 틀면 앞의 것은 멈춘다. */
final class Player {
    private AudioTrack track;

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
        track.play();
    }

    void stop() {
        if (track != null) track.release();
        track = null;
    }
}
