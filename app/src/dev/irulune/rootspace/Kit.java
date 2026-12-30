// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Views of the Rootspace 2.0 home and setup screens: glass cards, gradients, chips, and spring press. */
final class Kit {
    private Kit() { }

    static int dp(Context c, float v) {
        return Math.round(v * c.getResources().getDisplayMetrics().density);
    }

    static int alpha(int color, int a) {
        return (color & 0x00FFFFFF) | ((a & 0xFF) << 24);
    }

    static GradientDrawable shape(Context c, int color, int radius, int stroke) {
        return shape(c, color, radius, stroke, 1f);
    }

    static GradientDrawable shape(Context c, int color, int radius, int stroke, float strokeDp) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(c, radius));
        if (stroke != 0) d.setStroke(Math.max(1, dp(c, strokeDp)), stroke);
        return d;
    }

    static GradientDrawable gradientShape(Context c, int start, int end, int radius) {
        GradientDrawable d = new GradientDrawable(
                GradientDrawable.Orientation.TL_BR, new int[] {start, end});
        d.setCornerRadius(dp(c, radius));
        return d;
    }

    /** Ambient Obsidian / Frost backdrop with subtle radial cyan and aurora corner glows. */
    static Drawable ambientBackdrop(Context c) {
        int bg = ThemePrefs.bg(c);
        int a1 = ThemePrefs.accent(c);
        int a2 = ThemePrefs.accent2(c);
        boolean dark = ThemePrefs.isDark(c);

        GradientDrawable base = new GradientDrawable();
        base.setColor(bg);

        GradientDrawable topGlow = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {alpha(a1, dark ? 44 : 28), alpha(a1, 0)});
        topGlow.setGradientType(GradientDrawable.RADIAL_GRADIENT);
        topGlow.setGradientCenter(0.5f, 0.0f);
        topGlow.setGradientRadius(dp(c, 360));

        GradientDrawable cornerGlow = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {alpha(a2, dark ? 24 : 18), alpha(a2, 0)});
        cornerGlow.setGradientType(GradientDrawable.RADIAL_GRADIENT);
        cornerGlow.setGradientCenter(0.88f, 0.94f);
        cornerGlow.setGradientRadius(dp(c, 280));

        return new LayerDrawable(new Drawable[] {base, topGlow, cornerGlow});
    }

    private static int mix(int a, int b, float t) {
        int r = 0xFF000000;
        for (int s = 0; s <= 16; s += 8) {
            r |= (int) (((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t) << s;
        }
        return r;
    }

    /** Makes a view a tactile button: hover/focus tint, ripple, and subtle spring press-in. */
    static void press(View v, int color, int radius, View.OnClickListener click) {
        press(v, color, radius, 0, click);
    }

    static void press(View v, int color, int radius, int stroke, View.OnClickListener click) {
        Context c = v.getContext();
        int over = color == ThemePrefs.accent(c)
                ? mix(color, ThemePrefs.onAccent(c), 0.16f)
                : mix(color, ThemePrefs.accent(c), 0.15f);
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[] {android.R.attr.state_hovered}, shape(c, over, radius, stroke));
        states.addState(new int[] {android.R.attr.state_focused}, shape(c, over, radius, ThemePrefs.accent(c), 1.5f));
        states.addState(new int[] {}, shape(c, color, radius, stroke));
        GradientDrawable mask = shape(c, Color.WHITE, radius, 0);
        v.setBackground(new RippleDrawable(ColorStateList.valueOf(0x3380A8C8), states, mask));
        bindClickAndScale(v, click);
    }

    /** Makes a view a glowing gradient pill button (primary CTAs). */
    static void pressGradient(View v, int start, int end, int radius, View.OnClickListener click) {
        Context c = v.getContext();
        GradientDrawable bg = gradientShape(c, start, end, radius);
        GradientDrawable mask = shape(c, Color.WHITE, radius, 0);
        v.setBackground(new RippleDrawable(ColorStateList.valueOf(0x44FFFFFF), bg, mask));
        bindClickAndScale(v, click);
    }

    private static void bindClickAndScale(View v, View.OnClickListener click) {
        v.setClickable(true);
        v.setFocusable(true);
        v.setOnClickListener(click);
        v.setOnTouchListener((view, e) -> {
            int action = e.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) {
                view.animate().scaleX(0.965f).scaleY(0.965f).setDuration(90).start();
            } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                view.animate().scaleX(1f).scaleY(1f).setDuration(170).start();
            }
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

    static TextView label(Context c, CharSequence s, float sp, int color, boolean medium) {
        TextView t = new TextView(c);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        if (medium) t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        return t;
    }

    static ImageView icon(Context c, int resId, int sizeDp, int tint) {
        ImageView iv = new ImageView(c);
        iv.setImageResource(resId);
        iv.setColorFilter(tint);
        iv.setScaleType(ImageView.ScaleType.FIT_CENTER);
        iv.setLayoutParams(new LinearLayout.LayoutParams(dp(c, sizeDp), dp(c, sizeDp)));
        iv.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        return iv;
    }

    /** Small pill badge used on desktop previews, DE cards, and telemetry labels. */
    static TextView chip(Context c, CharSequence text, int bg, int fg, int stroke) {
        TextView t = new TextView(c);
        t.setText(text);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        t.setTextColor(fg);
        t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        t.setPadding(dp(c, 9), dp(c, 3), dp(c, 9), dp(c, 3));
        t.setBackground(shape(c, bg, 10, stroke, 1f));
        return t;
    }

    static TextView button(LinearLayout parent, CharSequence s, boolean primary, int top, View.OnClickListener click) {
        Context c = parent.getContext();
        TextView t = text(parent, s, 15, primary ? ThemePrefs.onAccent(c) : ThemePrefs.textPrimary(c), top);
        t.setGravity(Gravity.CENTER);
        t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        t.setMinHeight(dp(c, 48));
        t.setPadding(dp(c, 20), dp(c, 8), dp(c, 20), dp(c, 8));
        if (primary) {
            pressGradient(t, ThemePrefs.accent(c), ThemePrefs.accent2(c), 24, click);
        } else {
            press(t, ThemePrefs.raisedCard(c), 24, ThemePrefs.line(c), click);
        }
        return t;
    }

    static void add(LinearLayout parent, View v, int top) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(
                parent.getOrientation() == LinearLayout.VERTICAL ? -1 : -2, -2);
        p.topMargin = dp(parent.getContext(), top);
        parent.addView(v, p);
    }

    /** The distribution's mark: geometric vector icon when bundled, else styled initial badge. */
    static View mark(Context c, String name, int size, int color) {
        if ("arch".equalsIgnoreCase(name)) {
            ImageView iv = new ImageView(c);
            iv.setImageResource(R.drawable.ic_distro_arch);
            iv.setColorFilter(color);
            iv.setScaleType(ImageView.ScaleType.FIT_CENTER);
            int pad = dp(c, size * 0.16f);
            iv.setPadding(pad, pad, pad, pad);
            iv.setBackground(shape(c, alpha(color, 34), size / 3, alpha(color, 90), 1f));
            iv.setLayoutParams(new LinearLayout.LayoutParams(dp(c, size), dp(c, size)));
            return iv;
        }
        TextView t = new TextView(c);
        int res = c.getResources().getIdentifier("distro_" + name.toLowerCase(java.util.Locale.ROOT),
                "drawable", c.getPackageName());
        if (res != 0) {
            t.setBackgroundResource(res);
        } else {
            t.setText(name.substring(0, 1));
            t.setTextSize(TypedValue.COMPLEX_UNIT_PX, dp(c, size) * 0.45f);
            t.setTextColor(color);
            t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
            t.setGravity(Gravity.CENTER);
            t.setBackground(shape(c, alpha(color, 26), size / 3, alpha(color, 80), 1f));
        }
        t.setLayoutParams(new LinearLayout.LayoutParams(dp(c, size), dp(c, size)));
        return t;
    }
}
