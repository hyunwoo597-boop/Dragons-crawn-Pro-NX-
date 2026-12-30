package kr.voicecloneai;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

/** 화면 조각을 만드는 도우미. */
final class Ui {
    static final int BG = 0xFF14161A, CARD = 0xFF1F232A, FIELD = 0xFF2A2F38, TEXT = 0xFFF3F1EC, MUTED = 0xFFABA79E,
            ACCENT = 0xFFFF7F5C, ON_ACCENT = 0xFF24100A, OK = 0xFF82CBA9, WARN = 0xFFF2C65A;

    private final Activity a;
    private final float dp;

    Ui(Activity a) {
        this.a = a;
        dp = a.getResources().getDisplayMetrics().density;
    }

    int px(double v) { return (int) Math.round(v * dp); }

    GradientDrawable box(int color, double radius) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(px(radius));
        return g;
    }

    LinearLayout column() {
        LinearLayout l = new LinearLayout(a);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }

    LinearLayout row() {
        LinearLayout l = new LinearLayout(a);
        l.setGravity(Gravity.CENTER_VERTICAL);
        return l;
    }

    LinearLayout card(LinearLayout parent) {
        LinearLayout l = column();
        l.setBackground(box(CARD, 16));
        l.setPadding(px(16), px(14), px(16), px(16));
        add(parent, l, 12);
        return l;
    }

    <T extends View> T add(LinearLayout parent, T v, double top) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                v.getLayoutParams() != null ? v.getLayoutParams().height : ViewGroup.LayoutParams.WRAP_CONTENT);
        p.topMargin = px(top);
        parent.addView(v, p);
        return v;
    }

    <T extends View> T cell(LinearLayout row, T v, float weight) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(weight > 0 ? 0 : ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, weight);
        if (row.getChildCount() > 0) p.leftMargin = px(8);
        row.addView(v, p);
        return v;
    }

    TextView text(CharSequence s, double size, int color) {
        TextView t = new TextView(a);
        t.setText(s);
        t.setTextSize((float) size);
        t.setTextColor(color);
        t.setLineSpacing(0, 1.2f);
        return t;
    }

    TextView title(CharSequence s) {
        TextView t = text(s, 17, TEXT);
        t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    TextView note(CharSequence s) { return text(s, 14, MUTED); }

    TextView button(CharSequence s, boolean main, View.OnClickListener l) {
        TextView b = text(s, 15.5, main ? ON_ACCENT : TEXT);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setGravity(Gravity.CENTER);
        b.setMinHeight(px(50));
        b.setPadding(px(14), px(10), px(14), px(10));
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x33FFFFFF), box(main ? ACCENT : FIELD, 12), null));
        b.setClickable(true);
        b.setFocusable(true);
        b.setOnClickListener(l);
        b.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override
            public void onInitializeAccessibilityNodeInfo(View v, android.view.accessibility.AccessibilityNodeInfo i) {
                super.onInitializeAccessibilityNodeInfo(v, i);
                i.setClassName("android.widget.Button");
            }
        });
        return b;
    }

    static void enable(View v, boolean on) {
        v.setEnabled(on);
        v.setAlpha(on ? 1f : 0.4f);
    }

    EditText field(String hint, int lines) {
        EditText e = new EditText(a);
        e.setHint(hint);
        e.setHintTextColor(0xFF8D8A83);
        e.setTextColor(TEXT);
        e.setTextSize(16);
        e.setBackground(box(FIELD, 12));
        e.setPadding(px(14), px(12), px(14), px(12));
        if (lines > 1) {
            e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE);
            e.setMinLines(lines);
            e.setMaxLines(10);
            e.setGravity(Gravity.TOP);
        } else e.setInputType(InputType.TYPE_CLASS_TEXT);
        return e;
    }

    CheckBox check(CharSequence s, boolean on) {
        CheckBox c = new CheckBox(a);
        c.setText(s);
        c.setTextColor(TEXT);
        c.setTextSize(15);
        c.setChecked(on);
        c.setButtonTintList(ColorStateList.valueOf(ACCENT));
        c.setMinHeight(px(48));
        return c;
    }
}
