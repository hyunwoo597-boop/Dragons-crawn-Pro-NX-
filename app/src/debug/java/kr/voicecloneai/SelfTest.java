package kr.voicecloneai;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.util.Log;

import java.util.Random;

/** 가상 기기에서 엔진 라이브러리, 목소리 저장, 유사도 모델이 실제로 도는지 확인한다. 음질 시험이 아니다. */
public final class SelfTest extends BroadcastReceiver {
    private static final String TAG = "VCA_SELFTEST";

    private static float[] hum(double hz, int rate, int seed) {
        Random r = new Random(seed);
        float[] x = new float[rate * 3];
        double p = 0;
        for (int i = 0; i < x.length; i++) {
            p += hz * (1 + 0.1 * Math.sin(i * 9.0 / rate)) / rate;
            double v = 0;
            for (int k = 1; k < 12; k++) v += Math.sin(2 * Math.PI * k * p) / k;
            x[i] = (float) (0.15 * v * (0.6 + 0.4 * Math.sin(i * 20.0 / rate)) + 0.002 * r.nextGaussian());
        }
        return x;
    }

    @Override
    public void onReceive(Context c, Intent in) {
        App app = (App) c.getApplicationContext();
        app.work(() -> {
            Log.i(TAG, "engine " + Engine.version());
            VoiceStore.Voice v = app.voices.draft("시험", "시험 문장", "ko");
            v.sourceRate = 11000;
            app.voices.save(v, hum(120, 11000, 1), 11000);
            double same = app.similarity.score(v, hum(120, 24000, 2), 24000), other = app.similarity.score(v, hum(260, 24000, 3), 24000);
            app.voices.delete(v);
            Log.i(TAG, "similarity same " + same + " other " + other);
            if (Double.isNaN(same) || Double.isNaN(other) || same <= other) throw new IllegalStateException("유사도 순서가 이상함");
            try {
                app.engine.speak(v, "가", 0);
                throw new IllegalStateException("모델 없이 소리가 나옴");
            } catch (java.io.IOException e) {
                Log.i(TAG, "no model: " + e.getMessage());
            }
        }, e -> {
            if (e == null) Log.i(TAG, "PASS");
            else Log.e(TAG, "FAIL", e);
        });
    }
}
