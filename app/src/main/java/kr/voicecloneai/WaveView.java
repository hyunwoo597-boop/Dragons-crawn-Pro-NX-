package kr.voicecloneai;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;

/** 소리 모양 미리보기. 고른 구간은 진하게 그린다. */
final class WaveView extends View {
    private final Paint on = new Paint(Paint.ANTI_ALIAS_FLAG), off = new Paint(Paint.ANTI_ALIAS_FLAG);
    private float[] peaks = new float[0];
    private double from = 0, to = 1;

    WaveView(Context c, int color, int dim) {
        super(c);
        on.setColor(color);
        off.setColor(dim);
    }

    void show(float[] x) {
        int n = 96;
        peaks = new float[x.length == 0 ? 0 : n];
        float max = 1e-4f;
        for (int i = 0; i < peaks.length; i++) {
            int a = (int) ((long) x.length * i / n), b = Math.max(a + 1, (int) ((long) x.length * (i + 1) / n));
            for (int j = a; j < b && j < x.length; j++) peaks[i] = Math.max(peaks[i], Math.abs(x[j]));
            max = Math.max(max, peaks[i]);
        }
        for (int i = 0; i < peaks.length; i++) peaks[i] /= max;
        from = 0;
        to = 1;
        invalidate();
    }

    void range(double a, double b) {
        from = a;
        to = b;
        invalidate();
    }

    @Override
    protected void onDraw(Canvas c) {
        float w = getWidth(), h = getHeight(), step = w / 96f, mid = h / 2;
        if (peaks.length == 0) {
            c.drawRect(0, mid - 1, w, mid + 1, off);
            return;
        }
        for (int i = 0; i < peaks.length; i++) {
            double t = (i + 0.5) / peaks.length;
            float r = Math.max(2, peaks[i] * h * 0.46f);
            c.drawRoundRect(i * step + step * 0.2f, mid - r, (i + 1) * step - step * 0.2f, mid + r, step, step,
                    t >= from && t <= to ? on : off);
        }
    }
}
