// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.content.Context;

/** The distributions the app lists, and the colours (accent + background) each gives the app. */
enum Distro {
    ARCH("Arch", true,
            0xFF4CB4F0, 0xFF0A141C, 0xFF12222E, 0xFF243B4C,
            0xFF0B6A9F, 0xFFF1F7FB, 0xFFFFFFFF, 0xFFD3E3EE),
    UBUNTU("Ubuntu", false,
            0xFFFF8A5B, 0xFF1C0F14, 0xFF2D1A22, 0xFF4A2D38,
            0xFFB23C10, 0xFFFCF4F1, 0xFFFFFFFF, 0xFFEFDAD2),
    MORE("More distributions", false,
            0xFF93A4B5, 0xFF0B1117, 0xFF141D26, 0xFF263442,
            0xFF4C5C6B, 0xFFF4F6F8, 0xFFFFFFFF, 0xFFDDE3E8);

    final String label;
    final boolean available;
    final int accent, bg, card, line, lightAccent, lightBg, lightCard, lightLine;

    Distro(String label, boolean available,
           int accent, int bg, int card, int line,
           int lightAccent, int lightBg, int lightCard, int lightLine) {
        this.label = label;
        this.available = available;
        this.accent = accent;
        this.bg = bg;
        this.card = card;
        this.line = line;
        this.lightAccent = lightAccent;
        this.lightBg = lightBg;
        this.lightCard = lightCard;
        this.lightLine = lightLine;
    }

    /** The distribution of the machine last run (or picked). */
    static Distro last(Context c) {
        try {
            return valueOf(c.getSharedPreferences("linux", Context.MODE_PRIVATE).getString("distro", ARCH.name()));
        } catch (IllegalArgumentException e) {
            return ARCH;
        }
    }

    void remember(Context c) {
        c.getSharedPreferences("linux", Context.MODE_PRIVATE).edit().putString("distro", name()).apply();
    }
}
