// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.Configuration;

/**
 * User-selected appearance. The framework activities are not AppCompat, so an explicit
 * light/dark choice is applied by overriding the activity configuration in
 * {@link #wrap(Context)}; resource qualifiers and {@code getColor()} then agree.
 */
final class ThemePrefs {
    static final int SYSTEM = 0;
    static final int LIGHT = 1;
    static final int DARK = 2;

    private static final String PREFS = "panel";
    private static final String KEY = "ui_mode";
    private static final String KEY_MONET = "ui_monet";

    private ThemePrefs() {
    }

    static int mode(Context context) {
        return WatchSettings.mode(context, KEY, SYSTEM);
    }

    static void setMode(Context context, int mode) {
        prefs(context).edit().putInt(KEY, mode).apply();
    }

    /** Material You: the Android 12+ wallpaper palette, on unless switched off. */
    static boolean monet(Context context) {
        return android.os.Build.VERSION.SDK_INT >= 31
                && WatchSettings.flag(context, KEY_MONET, false);
    }

    static void setMonet(Context context, boolean enabled) {
        prefs(context).edit().putBoolean(KEY_MONET, enabled).apply();
    }

    private static int pick(Context c, int defRes, int monetDark, int monetLight) {
        if (!monet(c)) return c.getColor(defRes);
        return c.getColor(isDark(c) ? monetDark : monetLight);
    }

    static int bg(Context c) {
        if (!monet(c)) return isDark(c) ? Distro.last(c).bg : Distro.last(c).lightBg;
        return pick(c, R.color.bg,
                android.R.color.system_neutral1_1000, android.R.color.system_neutral1_50);
    }

    static int card(Context c) {
        if (!monet(c)) return isDark(c) ? Distro.last(c).card : Distro.last(c).lightCard;
        return pick(c, R.color.card,
                android.R.color.system_neutral1_900, android.R.color.system_neutral1_0);
    }

    static int line(Context c) {
        if (!monet(c)) return isDark(c) ? Distro.last(c).line : Distro.last(c).lightLine;
        return pick(c, R.color.line,
                android.R.color.system_neutral2_700, android.R.color.system_neutral2_200);
    }

    static int textPrimary(Context c) {
        return pick(c, R.color.text_primary,
                android.R.color.system_neutral1_50, android.R.color.system_neutral1_900);
    }

    static int textSecondary(Context c) {
        return pick(c, R.color.text_secondary,
                android.R.color.system_neutral2_200, android.R.color.system_neutral2_600);
    }

    static int accent(Context c) {
        if (!monet(c)) return isDark(c) ? Distro.last(c).accent : Distro.last(c).lightAccent;
        return pick(c, R.color.accent,
                android.R.color.system_accent1_200, android.R.color.system_accent1_600);
    }

    /** Secondary aurora accent paired with {@link #accent(Context)} for hero gradients and progress rails. */
    static int accent2(Context c) {
        if (!monet(c)) return isDark(c) ? Distro.last(c).accent2 : Distro.last(c).lightAccent2;
        return pick(c, R.color.ok,
                android.R.color.system_accent2_200, android.R.color.system_accent2_600);
    }

    /** Elevated surface for icon wells, secondary pills, and active chips. */
    static int raisedCard(Context c) {
        int base = card(c);
        if (isDark(c)) {
            int r = Math.min(255, android.graphics.Color.red(base) + 12);
            int g = Math.min(255, android.graphics.Color.green(base) + 14);
            int b = Math.min(255, android.graphics.Color.blue(base) + 18);
            return android.graphics.Color.rgb(r, g, b);
        }
        int r = Math.max(0, android.graphics.Color.red(base) - 18);
        int g = Math.max(0, android.graphics.Color.green(base) - 14);
        int b = Math.max(0, android.graphics.Color.blue(base) - 10);
        return android.graphics.Color.rgb(r, g, b);
    }

    static int onAccent(Context c) {
        double lum = android.graphics.Color.luminance(accent(c));
        double whiteContrast = 1.05 / (lum + 0.05);
        double blackContrast = (lum + 0.05) / 0.05;
        return whiteContrast >= blackContrast
                ? android.graphics.Color.WHITE
                : android.graphics.Color.BLACK;
    }

    static int ok(Context c) {
        return pick(c, R.color.ok,
                android.R.color.system_accent1_200, android.R.color.system_accent1_600);
    }

    static int info(Context c) {
        return pick(c, R.color.info,
                android.R.color.system_accent1_200, android.R.color.system_accent1_600);
    }

    static int inputFill(Context c) {
        return pick(c, R.color.dialog_input_fill,
                android.R.color.system_neutral1_800, android.R.color.system_neutral1_100);
    }

    static boolean isDark(Context context) {
        int night = context.getResources().getConfiguration().uiMode
                & Configuration.UI_MODE_NIGHT_MASK;
        if (mode(context) == LIGHT) return false;
        if (mode(context) == DARK) return true;
        return night == Configuration.UI_MODE_NIGHT_YES;
    }

    static Context wrap(Context base) {
        int mode = mode(base);
        if (mode == SYSTEM) return base;

        // Start from an empty override so density, screen size, keyboard and other
        // configuration changes keep propagating from the system/base context.
        Configuration override = new Configuration();
        int baseUiMode = base.getResources().getConfiguration().uiMode;
        override.uiMode = (baseUiMode & Configuration.UI_MODE_TYPE_MASK)
                | (mode == LIGHT ? Configuration.UI_MODE_NIGHT_NO : Configuration.UI_MODE_NIGHT_YES);
        return base.createConfigurationContext(override);
    }

    private static SharedPreferences prefs(Context context) {
        return context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }
}
