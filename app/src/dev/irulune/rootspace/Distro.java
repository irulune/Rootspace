// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.content.Context;

/** The distributions the app lists, and the Obsidian/Frost colour palette each gives the app. */
enum Distro {
    ARCH("Arch", true,
            0xFF38BDF8, 0xFF34D399, 0xFF070B11, 0xFF0F1723, 0xFF1F2E42,
            0xFF0284C7, 0xFF059669, 0xFFF2F6FA, 0xFFFFFFFF, 0xFFD6E1EC),
    UBUNTU("Ubuntu", false,
            0xFFFF7A45, 0xFFFBBF24, 0xFF120A0D, 0xFF1E1217, 0xFF3A242D,
            0xFFC2410C, 0xFFD97706, 0xFFFAF4F2, 0xFFFFFFFF, 0xFFEFDCD5),
    MORE("More distributions", false,
            0xFF34D399, 0xFF38BDF8, 0xFF060E0D, 0xFF0C1917, 0xFF1B332F,
            0xFF059669, 0xFF0284C7, 0xFFF0F8F6, 0xFFFFFFFF, 0xFFD4E5DF);

    final String label;
    final boolean available;
    final int accent, accent2, bg, card, line;
    final int lightAccent, lightAccent2, lightBg, lightCard, lightLine;

    Distro(String label, boolean available,
           int accent, int accent2, int bg, int card, int line,
           int lightAccent, int lightAccent2, int lightBg, int lightCard, int lightLine) {
        this.label = label;
        this.available = available;
        this.accent = accent;
        this.accent2 = accent2;
        this.bg = bg;
        this.card = card;
        this.line = line;
        this.lightAccent = lightAccent;
        this.lightAccent2 = lightAccent2;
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
