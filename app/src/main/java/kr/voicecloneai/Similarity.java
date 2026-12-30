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
    static final double CLOSE = 0.55, FAIR = 0.40;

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
        try {
            if (!v.id.equals(refId)) {
                Wav w = Wav.parse(VoiceStore.readFile(v.reference()));
                ref = embed(w.mono, w.sampleRate);
                refRate = v.sourceRate > 0 ? v.sourceRate : w.sampleRate;
                refId = v.id;
            }
            // 원본이 저음질이면 만든 음성도 같은 대역으로 맞춰 공평하게 비교한다
            if (refRate < Fbank.RATE) {
                speech = Dsp.resample(speech, rate, refRate);
                rate = refRate;
            }
            float[] e = embed(speech, rate);
            if (ref == null || e == null) return Double.NaN;
            double d = 0;
            for (int i = 0; i < e.length; i++) d += e[i] * ref[i];
            return d;
        } catch (OrtException x) {
            throw new IOException("유사도를 재지 못했습니다: " + x.getMessage());
        }
    }

    private float[] embed(float[] x, int rate) throws IOException, OrtException {
        x = Dsp.trimSilence(Dsp.resample(x, rate, Fbank.RATE), Fbank.RATE, 0.05);
        if (x.length < Fbank.RATE) return null;
        if (x.length > Fbank.RATE * 12) x = Arrays.copyOf(x, Fbank.RATE * 12);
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
            double s = 0;
            for (float v : e) s += v * v;
            s = Math.sqrt(s);
            if (!(s > 1e-8)) return null;
            for (int i = 0; i < e.length; i++) e[i] /= s;
            return e;
        }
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
                s >= CLOSE ? "많이 닮음" : s >= FAIR ? "어느 정도 닮음" : "다른 목소리에 가까움");
    }
}
