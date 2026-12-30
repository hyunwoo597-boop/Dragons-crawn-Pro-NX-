package kr.voicecloneai;

import android.content.Context;
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaCodec;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.media.MediaRecorder;
import android.net.Uri;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;

import kr.voicecloneai.core.Wav;

/** 마이크 녹음과 소리 파일 읽기. */
final class AudioIn {
    static final int MAX_SECONDS = 600;

    static final class Clip {
        final float[] x;
        final int rate;
        /** 합치거나 바꾸기 전 원본의 가장 낮은 샘플레이트. */
        final int sourceRate;

        Clip(float[] x, int rate) {
            this(x, rate, rate);
        }

        Clip(float[] x, int rate, int sourceRate) {
            this.x = x;
            this.rate = rate;
            this.sourceRate = sourceRate;
        }

        double seconds() { return x.length / (double) rate; }

        Clip cut(double from, double to) {
            int a = Math.max(0, Math.min(x.length, (int) (from * rate))), b = Math.max(a, Math.min(x.length, (int) (to * rate)));
            return new Clip(Arrays.copyOfRange(x, a, b), rate, sourceRate);
        }

        /** 같은 사람의 짧은 대사 여러 개를 0.25초 간격으로 잇는다. */
        static Clip join(java.util.List<Clip> l) {
            if (l.size() == 1) return l.get(0);
            int rate = 0, low = Integer.MAX_VALUE, n = 0;
            for (Clip c : l) {
                rate = Math.max(rate, c.rate);
                low = Math.min(low, c.rate);
            }
            java.util.List<float[]> p = new java.util.ArrayList<>();
            for (Clip c : l) {
                float[] y = kr.voicecloneai.core.Dsp.resample(kr.voicecloneai.core.Dsp.trimSilence(c.x, c.rate, 0.05), c.rate, rate);
                p.add(y);
                n += y.length + rate / 4;
            }
            float[] x = new float[n - rate / 4];
            int at = 0;
            for (float[] y : p) {
                System.arraycopy(y, 0, x, at, y.length);
                at += y.length + rate / 4;
            }
            return new Clip(x, rate, low);
        }
    }

    interface Level {
        void at(double seconds, double level);
    }

    private volatile boolean recording;

    boolean isRecording() { return recording; }

    void stop() { recording = false; }

    /** stop()을 부르거나 maxSeconds가 될 때까지 녹음한다. 마이크 권한을 받은 뒤에 부른다. */
    @SuppressWarnings("MissingPermission")
    Clip record(int maxSeconds, Level level) throws IOException {
        int rate = 48000;
        int min = AudioRecord.getMinBufferSize(rate, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT);
        if (min <= 0) {
            rate = 44100;
            min = AudioRecord.getMinBufferSize(rate, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT);
        }
        if (min <= 0) throw new IOException("이 기기에서 녹음할 수 없습니다");
        AudioRecord r = new AudioRecord(MediaRecorder.AudioSource.MIC, rate, AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT, Math.max(min, rate / 5 * 2));
        if (r.getState() != AudioRecord.STATE_INITIALIZED) {
            r.release();
            throw new IOException("마이크를 열 수 없습니다. 다른 앱이 쓰고 있는지 확인하세요");
        }
        float[] x = new float[rate * maxSeconds];
        int n = 0;
        short[] b = new short[rate / 20];
        recording = true;
        try {
            r.startRecording();
            while (recording && n < x.length) {
                int k = r.read(b, 0, Math.min(b.length, x.length - n));
                if (k < 0) throw new IOException("녹음이 끊겼습니다");
                double p = 0;
                for (int i = 0; i < k; i++) {
                    x[n++] = b[i] / 32768f;
                    p = Math.max(p, Math.abs(b[i] / 32768.0));
                }
                level.at(n / (double) rate, p);
            }
        } finally {
            recording = false;
            try {
                r.stop();
            } catch (IllegalStateException ignored) {
                // 시작하지 못한 경우
            }
            r.release();
        }
        return new Clip(Arrays.copyOf(x, n), rate);
    }

    /** WAV는 직접 읽고, MP3·M4A·OGG 등은 안드로이드 디코더로 푼다. */
    static Clip load(Context c, Uri uri) throws IOException {
        byte[] head = new byte[12];
        try (InputStream in = c.getContentResolver().openInputStream(uri)) {
            if (in == null) throw new IOException("파일을 열 수 없습니다");
            int p = 0, n;
            while (p < 12 && (n = in.read(head, p, 12 - p)) > 0) p += n;
        }
        if (head[0] == 'R' && head[1] == 'I' && head[2] == 'F' && head[3] == 'F' && head[8] == 'W' && head[9] == 'A') {
            Wav w;
            try {
                w = Wav.parse(kr.voicecloneai.core.Nis.restore(Files.name(c, uri), Files.read(c, uri, 200L << 20)));
            } catch (IOException e) {
                return decode(c, uri);   // ADPCM 등은 기기 디코더에 맡긴다
            }
            return new Clip(w.mono, w.sampleRate);
        }
        return decode(c, uri);
    }

    private static Clip decode(Context c, Uri uri) throws IOException {
        MediaExtractor ex = new MediaExtractor();
        MediaCodec codec = null;
        try {
            ex.setDataSource(c, uri, null);
            MediaFormat f = null;
            for (int i = 0; i < ex.getTrackCount(); i++) {
                String m = ex.getTrackFormat(i).getString(MediaFormat.KEY_MIME);
                if (m != null && m.startsWith("audio/")) {
                    f = ex.getTrackFormat(i);
                    ex.selectTrack(i);
                    break;
                }
            }
            if (f == null) throw new IOException("소리가 들어 있지 않은 파일입니다");
            codec = MediaCodec.createDecoderByType(f.getString(MediaFormat.KEY_MIME));
            codec.configure(f, null, null, 0);
            codec.start();
            int rate = f.getInteger(MediaFormat.KEY_SAMPLE_RATE), ch = f.getInteger(MediaFormat.KEY_CHANNEL_COUNT);
            int enc = AudioFormat.ENCODING_PCM_16BIT;
            float[] x = new float[rate * 30];
            int n = 0;
            boolean inEnd = false, outEnd = false;
            MediaCodec.BufferInfo bi = new MediaCodec.BufferInfo();
            while (!outEnd) {
                if (!inEnd) {
                    int i = codec.dequeueInputBuffer(10000);
                    if (i >= 0) {
                        ByteBuffer b = codec.getInputBuffer(i);
                        int k = b == null ? -1 : ex.readSampleData(b, 0);
                        if (k < 0) {
                            codec.queueInputBuffer(i, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                            inEnd = true;
                        } else {
                            codec.queueInputBuffer(i, 0, k, ex.getSampleTime(), 0);
                            ex.advance();
                        }
                    }
                }
                int o = codec.dequeueOutputBuffer(bi, 10000);
                if (o == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    MediaFormat of = codec.getOutputFormat();
                    rate = of.getInteger(MediaFormat.KEY_SAMPLE_RATE);
                    ch = of.getInteger(MediaFormat.KEY_CHANNEL_COUNT);
                    if (of.containsKey(MediaFormat.KEY_PCM_ENCODING)) enc = of.getInteger(MediaFormat.KEY_PCM_ENCODING);
                } else if (o >= 0) {
                    ByteBuffer b = codec.getOutputBuffer(o);
                    if (b != null && bi.size > 0) {
                        b.position(bi.offset);
                        b.limit(bi.offset + bi.size);
                        b.order(ByteOrder.nativeOrder());
                        boolean fl = enc == AudioFormat.ENCODING_PCM_FLOAT;
                        int frames = bi.size / ((fl ? 4 : 2) * ch);
                        if (n + frames > (long) rate * MAX_SECONDS) throw new IOException("10분보다 긴 파일은 쓸 수 없습니다");
                        if (n + frames > x.length) x = Arrays.copyOf(x, Math.max(n + frames, x.length * 2));
                        for (int i = 0; i < frames; i++) {
                            float s = 0;
                            for (int k = 0; k < ch; k++) s += fl ? b.getFloat() : b.getShort() / 32768f;
                            x[n++] = s / ch;
                        }
                    }
                    codec.releaseOutputBuffer(o, false);
                    if ((bi.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) outEnd = true;
                }
            }
            if (n == 0) throw new IOException("소리를 읽지 못했습니다");
            return new Clip(Arrays.copyOf(x, n), rate);
        } catch (IllegalStateException | IllegalArgumentException e) {
            throw new IOException("이 소리 파일은 읽을 수 없습니다");
        } finally {
            if (codec != null) codec.release();
            ex.release();
        }
    }
}
