package kr.voicecloneai;

import android.content.Context;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.FloatBuffer;
import java.util.Arrays;
import java.util.Collections;

import ai.onnxruntime.OnnxTensor;
import ai.onnxruntime.OrtEnvironment;
import ai.onnxruntime.OrtException;
import ai.onnxruntime.OrtSession;
import kr.voicecloneai.core.Dsp;
import kr.voicecloneai.core.Fbank;
import kr.voicecloneai.core.Wav;

/** 만든 음성이 원본 목소리와 얼마나 닮았는지 -1~1로 잰다. 복제 엔진과 별개인 화자 비교 모델(WeSpeaker)을 쓴다. */
final class Similarity {
    static final double VERY = 0.70, CLOSE = 0.55, FAIR = 0.40;

    private final Context app;
    private OrtSession session;
    private String refId = "";
    private float[] ref;
    private int refRate;

    Similarity(Context c) {
        app = c.getApplicationContext();
    }

    /** 말소리가 너무 짧으면 NaN. */
    double score(VoiceStore.Voice v, float[] speech, int rate) throws IOException {
        if (!v.id.equals(refId)) {
            Wav w = Wav.parse(VoiceStore.readFile(v.reference()));
            ref = v.print().isFile() ? unpack(VoiceStore.readFile(v.print())) : average(w.mono, w.sampleRate, null);
            refRate = v.sourceRate > 0 ? v.sourceRate : w.sampleRate;
            refId = v.id;
        }
        return score(ref, refRate, speech, rate);
    }

    double score(float[] want, int wantRate, float[] speech, int rate) throws IOException {
        // 원본이 저음질이면 만든 음성도 같은 대역으로 맞춰 공평하게 비교한다
        if (wantRate < Fbank.RATE) {
            speech = Dsp.resample(speech, rate, wantRate);
            rate = wantRate;
        }
        float[] e = average(speech, rate, null);
        return want == null || e == null ? Double.NaN : dot(want, e);
    }

    /** 받은 소리 전체에서 목소리 특징을 뽑는다. 고른 구간과 다른 사람으로 들리는 부분은 뺀다. 녹음 하나로 재는 것보다 정확하다. */
    float[] print(AudioIn.Clip whole, AudioIn.Clip chosen) throws IOException {
        float[] a = average(chosen.x, chosen.rate, null);
        if (a == null) return null;
        return average(whole.x, whole.rate, a);
    }

    /** 소리 하나의 특징. 너무 짧으면 null. */
    float[] print(float[] x, int rate) throws IOException {
        return average(x, rate, null);
    }

    private static double dot(float[] a, float[] b) {
        double d = 0;
        for (int i = 0; i < a.length; i++) d += a[i] * b[i];
        return d;
    }

    /** 4초쯤씩 나눠 잰 특징의 평균. same이 있으면 그 목소리와 닮은 조각만 더한다. */
    private float[] average(float[] x, int rate, float[] same) throws IOException {
        x = Dsp.trimSilence(Dsp.resample(x, rate, Fbank.RATE), Fbank.RATE, 0.05);
        if (x.length < Fbank.RATE) return null;
        int n = Math.max(1, Math.min(15, Math.round(x.length / (4f * Fbank.RATE))));
        int size = Math.min(x.length / n, 6 * Fbank.RATE);
        float[] sum = same == null ? null : same.clone();
        try {
            for (int i = 0; i < n; i++) {
                int at = (int) ((long) x.length * i / n);
                float[] e = embed(Arrays.copyOfRange(x, at, Math.min(x.length, at + size)));
                if (e == null || same != null && dot(e, same) < 0.45) continue;
                if (sum == null) sum = e;
                else for (int k = 0; k < e.length; k++) sum[k] += e[k];
            }
        } catch (OrtException e) {
            throw new IOException("유사도를 재지 못했습니다: " + e.getMessage());
        }
        return sum == null ? null : unit(sum);
    }

    private static float[] unit(float[] e) {
        double s = Math.sqrt(dot(e, e));
        if (!(s > 1e-8)) return null;
        for (int i = 0; i < e.length; i++) e[i] /= (float) s;
        return e;
    }

    static byte[] pack(float[] e) {
        java.nio.ByteBuffer b = java.nio.ByteBuffer.allocate(e.length * 4);
        b.asFloatBuffer().put(e);
        return b.array();
    }

    private static float[] unpack(byte[] b) {
        float[] e = new float[b.length / 4];
        java.nio.ByteBuffer.wrap(b).asFloatBuffer().get(e);
        return e;
    }

    /** 16kHz 한 조각의 특징. */
    private float[] embed(float[] x) throws IOException, OrtException {
        if (x.length < Fbank.RATE / 2) return null;
        OrtEnvironment env = OrtEnvironment.getEnvironment();
        if (session == null) {
            byte[] model;
            try (InputStream in = app.getAssets().open("wespeaker.onnx")) {
                ByteArrayOutputStream o = new ByteArrayOutputStream(27 << 20);
                byte[] b = new byte[1 << 16];
                int n;
                while ((n = in.read(b)) > 0) o.write(b, 0, n);
                model = o.toByteArray();
            }
            try (OrtSession.SessionOptions so = new OrtSession.SessionOptions()) {
                so.setIntraOpNumThreads(2);
                session = env.createSession(model, so);
            }
        }
        float[] f = Fbank.compute(x);
        try (OnnxTensor t = OnnxTensor.createTensor(env, FloatBuffer.wrap(f), new long[]{1, f.length / Fbank.MEL, Fbank.MEL});
             OrtSession.Result r = session.run(Collections.singletonMap("feats", t))) {
            FloatBuffer o = ((OnnxTensor) r.get(0)).getFloatBuffer();
            float[] e = new float[o.remaining()];
            o.get(e);
            return unit(e);
        }
    }

    void forget() {
        refId = "";
    }

    void close() {
        try {
            if (session != null) session.close();
        } catch (OrtException ignored) {
            // 닫는 중의 오류는 쓸 곳이 없다
        }
        session = null;
    }

    static String text(double s) {
        if (Double.isNaN(s)) return "닮은 정도: 소리가 짧아 잴 수 없음";
        return String.format(java.util.Locale.ROOT, "닮은 정도 %.2f · %s", s,
                s >= VERY ? "아주 많이 닮음" : s >= CLOSE ? "많이 닮음" : s >= FAIR ? "어느 정도 닮음" : "다른 목소리에 가까움");
    }
}
