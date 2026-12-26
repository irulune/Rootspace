// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.content.Context;
import android.content.Intent;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Overlay for Arch Linux ARM desktops: one button opens a key row and the Android keyboard.
 * Ctrl, Alt and Super stay on until the next key.
 */
final class LinuxControls extends FrameLayout {
    private static final int[] MODIFIERS = {0xE0, 0xE2, 0xE3};

    private final PanelLinkProvider linkProvider;
    private final LinearLayout dock;
    private final TextView[] modifierKeys = new TextView[3];
    private final boolean[] held = new boolean[3];
    private final LinuxKeyboard keyboard;
    private final TextView toggle;

    interface PanelLinkProvider {
        PanelLink get();
    }

    LinuxControls(Context c, PanelView panel, PanelLinkProvider linkProvider) {
        super(c);
        this.linkProvider = linkProvider;
        addView(panel, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        keyboard = new LinuxKeyboard(c, this::tap);
        addView(keyboard, new LayoutParams(1, 1));

        LinearLayout keys = new LinearLayout(c);
        addKey(keys, "Esc", "Escape", 0x29);
        addKey(keys, "Tab", "Tab", 0x2B);
        String[] names = {"Ctrl", "Alt", "Super"};
        for (int i = 0; i < 3; i++) {
            final int index = i;
            modifierKeys[i] = key(keys, names[i], names[i]);
            modifierKeys[i].setOnClickListener(v -> setModifier(index, !held[index]));
        }
        addKey(keys, "\u2190", "Left", 0x50);
        addKey(keys, "\u2193", "Down", 0x51);
        addKey(keys, "\u2191", "Up", 0x52);
        addKey(keys, "\u2192", "Right", 0x4F);
        addKey(keys, "Home", "Home", 0x4A);
        addKey(keys, "End", "End", 0x4D);
        addKey(keys, "PgUp", "Page up", 0x4B);
        addKey(keys, "PgDn", "Page down", 0x4E);
        addKey(keys, "Del", "Delete", 0x4C);
        key(keys, "Settings", "Settings").setOnClickListener(v -> c.startActivity(
                new Intent(c, SettingsActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)));

        HorizontalScrollView scroll = new HorizontalScrollView(c);
        scroll.setHorizontalScrollBarEnabled(false);
        scroll.addView(keys);

        dock = new LinearLayout(c);
        dock.setGravity(Gravity.CENTER_VERTICAL);
        dock.setBackgroundColor(c.getColor(R.color.card));
        dock.setPadding(dp(4), dp(4), dp(4), dp(4));
        dock.setVisibility(GONE);
        dock.addView(scroll, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        TextView close = key(dock, "\u2715", "Close keyboard");
        close.setOnClickListener(v -> setOpen(false));
        addView(dock, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT, Gravity.BOTTOM));

        toggle = new TextView(c);
        toggle.setText("\u2328");
        toggle.setContentDescription("Open keyboard");
        toggle.setTextColor(c.getColor(R.color.text_primary));
        toggle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 22);
        toggle.setGravity(Gravity.CENTER);
        GradientDrawable round = background(R.color.card, 28);
        round.setStroke(dp(1), c.getColor(R.color.accent));
        toggle.setBackground(round);
        toggle.setFocusable(true);
        toggle.setOnClickListener(v -> setOpen(true));
        LayoutParams lp = new LayoutParams(dp(56), dp(56), Gravity.BOTTOM | Gravity.END);
        lp.setMargins(0, 0, dp(16), dp(16));
        addView(toggle, lp);

        if (Build.VERSION.SDK_INT >= 30) {
            // The key row sits on top of the Android keyboard.
            setOnApplyWindowInsetsListener((v, insets) -> {
                LayoutParams at = (LayoutParams) dock.getLayoutParams();
                at.bottomMargin = insets.getInsets(WindowInsets.Type.ime()).bottom;
                dock.setLayoutParams(at);
                return insets;
            });
        }
    }

    private void setOpen(boolean open) {
        dock.setVisibility(open ? VISIBLE : GONE);
        toggle.setVisibility(open ? GONE : VISIBLE);
        if (open) {
            keyboard.show();
        } else {
            for (int i = 0; i < 3; i++) setModifier(i, false);
            keyboard.hide();
        }
    }

    private void addKey(LinearLayout row, String label, String name, int usage) {
        key(row, label, name).setOnClickListener(v -> tap(PanelLink.PAGE_KEYBOARD, usage, false));
    }

    private TextView key(LinearLayout row, String label, String name) {
        TextView key = new TextView(getContext());
        key.setText(label);
        key.setContentDescription(name);
        key.setTextColor(getContext().getColor(R.color.text_primary));
        key.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        key.setGravity(Gravity.CENTER);
        key.setMinWidth(dp(48));
        key.setMinHeight(dp(48));
        key.setPadding(dp(8), 0, dp(8), 0);
        key.setBackground(background(R.color.line, 8));
        key.setFocusable(true);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        lp.setMargins(dp(2), 0, dp(2), 0);
        row.addView(key, lp);
        return key;
    }

    private GradientDrawable background(int color, int radius) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(getContext().getColor(color));
        d.setCornerRadius(dp(radius));
        return d;
    }

    private void setModifier(int i, boolean on) {
        if (held[i] == on) return;
        held[i] = on;
        PanelLink link = linkProvider.get();
        if (link != null) link.hidKey(PanelLink.PAGE_KEYBOARD, MODIFIERS[i], on);
        modifierKeys[i].setBackground(background(on ? R.color.accent : R.color.line, 8));
        modifierKeys[i].setTextColor(getContext().getColor(on ? R.color.bg : R.color.text_primary));
        modifierKeys[i].setSelected(on);
    }

    private void tap(int page, int usage, boolean shift) {
        PanelLink link = linkProvider.get();
        if (link == null) return;
        if (shift) link.hidKey(PanelLink.PAGE_KEYBOARD, 0xE1, true);
        link.keyPair(page, usage, true, usage, false);
        if (shift) link.hidKey(PanelLink.PAGE_KEYBOARD, 0xE1, false);
        for (int i = 0; i < 3; i++) setModifier(i, false);
    }

    private int dp(float v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }
}
