// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Views of the home and setup screens. Every button answers hover, focus, press and touch. */
final class Kit {
    private Kit() { }

    static int dp(Context c, float v) {
        return Math.round(v * c.getResources().getDisplayMetrics().density);
    }

    static GradientDrawable shape(Context c, int color, int radius, int stroke) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(c, radius));
        if (stroke != 0) d.setStroke(dp(c, 2), stroke);
        return d;
    }

    private static int mix(int a, int b, float t) {
        int r = 0xFF000000;
        for (int s = 0; s <= 16; s += 8) {
            r |= (int) (((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t) << s;
        }
        return r;
    }

    /** Makes a view a button: colour change on hover and focus, ripple and a small press-in. */
    static void press(View v, int color, int radius, View.OnClickListener click) {
        Context c = v.getContext();
        int over = mix(color, ThemePrefs.accent(c), color == ThemePrefs.accent(c) ? 0 : 0.18f);
        if (color == ThemePrefs.accent(c)) over = mix(color, ThemePrefs.onAccent(c), 0.18f);
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[] {android.R.attr.state_hovered}, shape(c, over, radius, 0));
        states.addState(new int[] {android.R.attr.state_focused}, shape(c, over, radius, ThemePrefs.textPrimary(c)));
        states.addState(new int[] {}, shape(c, color, radius, 0));
        v.setBackground(new RippleDrawable(ColorStateList.valueOf(0x40808890), states, null));
        v.setClickable(true);
        v.setFocusable(true);
        v.setOnClickListener(click);
        v.setOnTouchListener((view, e) -> {
            int action = e.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) view.animate().scaleX(0.96f).scaleY(0.96f).setDuration(90).start();
            else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL)
                view.animate().scaleX(1).scaleY(1).setDuration(160).start();
            return false;
        });
    }

    static TextView text(LinearLayout parent, CharSequence s, float sp, int color, int top) {
        TextView t = new TextView(parent.getContext());
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        if (sp >= 20) t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        add(parent, t, top);
        return t;
    }

    static TextView button(LinearLayout parent, CharSequence s, boolean primary, int top, View.OnClickListener click) {
        Context c = parent.getContext();
        TextView t = text(parent, s, 16, primary ? ThemePrefs.onAccent(c) : ThemePrefs.textPrimary(c), top);
        t.setGravity(Gravity.CENTER);
        t.setMinHeight(dp(c, 48));
        t.setPadding(dp(c, 20), dp(c, 8), dp(c, 20), dp(c, 8));
        press(t, primary ? ThemePrefs.accent(c) : ThemePrefs.line(c), 24, click);
        return t;
    }

    static void add(LinearLayout parent, View v, int top) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(
                parent.getOrientation() == LinearLayout.VERTICAL ? -1 : -2, -2);
        p.topMargin = dp(parent.getContext(), top);
        parent.addView(v, p);
    }

    /** The distribution's mark: res/drawable/distro_*.xml|png if the build has one, else its initial. */
    static View mark(Context c, String name, int size, int color) {
        TextView t = new TextView(c);
        int res = c.getResources().getIdentifier("distro_" + name.toLowerCase(java.util.Locale.ROOT),
                "drawable", c.getPackageName());
        if (res != 0) {
            t.setBackgroundResource(res);
        } else {
            t.setText(name.substring(0, 1));
            t.setTextSize(TypedValue.COMPLEX_UNIT_PX, dp(c, size) * 0.5f);
            t.setTextColor(color);
            t.setGravity(Gravity.CENTER);
            t.setBackground(shape(c, 0, size / 2, color));
        }
        t.setLayoutParams(new LinearLayout.LayoutParams(dp(c, size), dp(c, size)));
        return t;
    }
}
