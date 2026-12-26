// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.content.Context;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Compact collapsible overlay toolbar for Arch Linux ARM desktops:
 * provides quick Esc, Tab, Ctrl, Alt, Super, arrows, soft keyboard toggle, and Settings.
 */
final class LinuxControls extends FrameLayout {
    private static final int HID_ENTER = 0x28;
    private static final int HID_ESC = 0x29;
    private static final int HID_TAB = 0x2B;
    private static final int HID_RIGHT = 0x4F;
    private static final int HID_LEFT = 0x50;
    private static final int HID_DOWN = 0x51;
    private static final int HID_UP = 0x52;
    private static final int HID_LCTRL = 0xE0;
    private static final int HID_LALT = 0xE2;
    private static final int HID_LSUPER = 0xE3;

    private final PanelLinkProvider linkProvider;
    private final LinearLayout bar;
    private boolean expanded;
    private boolean ctrlHeld, altHeld, superHeld;
    private TextView ctrlBtn, altBtn, superBtn;

    interface PanelLinkProvider {
        PanelLink get();
    }

    LinuxControls(Context c, PanelView panel, PanelLinkProvider linkProvider) {
        super(c);
        this.linkProvider = linkProvider;

        addView(panel, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));

        bar = new LinearLayout(c);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        GradientDrawable barBg = new GradientDrawable();
        barBg.setColor(0xD81E293B);
        barBg.setCornerRadius(dp(12));
        bar.setBackground(barBg);
        bar.setPadding(dp(8), dp(4), dp(8), dp(4));
        bar.setVisibility(View.GONE);

        addKey(c, "Esc", v -> tap(HID_ESC));
        addKey(c, "Tab", v -> tap(HID_TAB));
        ctrlBtn = addKey(c, "Ctrl", v -> toggleCtrl());
        altBtn = addKey(c, "Alt", v -> toggleAlt());
        superBtn = addKey(c, "⌘", v -> toggleSuper());
        addKey(c, "←", v -> tap(HID_LEFT));
        addKey(c, "↓", v -> tap(HID_DOWN));
        addKey(c, "↑", v -> tap(HID_UP));
        addKey(c, "→", v -> tap(HID_RIGHT));
        addKey(c, "↵", v -> tap(HID_ENTER));
        addKey(c, "⌨", v -> showKeyboard(panel));
        addKey(c, "⚙", v -> c.startActivity(new Intent(c, SettingsActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)));

        HorizontalScrollView scroll = new HorizontalScrollView(c);
        scroll.setHorizontalScrollBarEnabled(false);
        scroll.addView(bar);

        LayoutParams barLp = new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        barLp.gravity = Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL;
        barLp.bottomMargin = dp(48);
        barLp.leftMargin = dp(12);
        barLp.rightMargin = dp(12);
        addView(scroll, barLp);

        TextView fab = new TextView(c);
        fab.setText("⌨");
        fab.setTextColor(Color.WHITE);
        fab.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        fab.setGravity(Gravity.CENTER);
        GradientDrawable fabBg = new GradientDrawable();
        fabBg.setColor(0xC00F172A);
        fabBg.setStroke(dp(1), 0x6038BDF8);
        fabBg.setShape(GradientDrawable.OVAL);
        fab.setBackground(fabBg);
        fab.setOnClickListener(v -> {
            expanded = !expanded;
            bar.setVisibility(expanded ? View.VISIBLE : View.GONE);
        });
        LayoutParams fabLp = new LayoutParams(dp(40), dp(40));
        fabLp.gravity = Gravity.BOTTOM | Gravity.END;
        fabLp.rightMargin = dp(12);
        fabLp.bottomMargin = dp(12);
        addView(fab, fabLp);
    }

    private TextView addKey(Context c, String label, OnClickListener listener) {
        TextView btn = new TextView(c);
        btn.setText(label);
        btn.setTextColor(Color.WHITE);
        btn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        btn.setTypeface(Typeface.DEFAULT_BOLD);
        btn.setGravity(Gravity.CENTER);
        btn.setPadding(dp(10), dp(6), dp(10), dp(6));
        btn.setBackground(keyBg(false));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = dp(3);
        lp.rightMargin = dp(3);
        btn.setOnClickListener(listener);
        bar.addView(btn, lp);
        return btn;
    }

    private GradientDrawable keyBg(boolean active) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(active ? 0xFF0284C7 : 0xFF334155);
        d.setCornerRadius(dp(6));
        return d;
    }

    private void tap(int usage) {
        PanelLink link = linkProvider.get();
        if (link == null) return;
        LinuxRuntime.sendKeyTap(link, usage);
        if (ctrlHeld) toggleCtrl();
        if (altHeld) toggleAlt();
        if (superHeld) toggleSuper();
    }

    private void toggleCtrl() {
        ctrlHeld = !ctrlHeld;
        PanelLink link = linkProvider.get();
        if (link != null) link.hidKey(PanelLink.PAGE_KEYBOARD, HID_LCTRL, ctrlHeld);
        ctrlBtn.setBackground(keyBg(ctrlHeld));
    }

    private void toggleAlt() {
        altHeld = !altHeld;
        PanelLink link = linkProvider.get();
        if (link != null) link.hidKey(PanelLink.PAGE_KEYBOARD, HID_LALT, altHeld);
        altBtn.setBackground(keyBg(altHeld));
    }

    private void toggleSuper() {
        superHeld = !superHeld;
        PanelLink link = linkProvider.get();
        if (link != null) link.hidKey(PanelLink.PAGE_KEYBOARD, HID_LSUPER, superHeld);
        superBtn.setBackground(keyBg(superHeld));
    }

    private void showKeyboard(View anchor) {
        anchor.setFocusableInTouchMode(true);
        anchor.requestFocus();
        InputMethodManager imm = anchor.getContext().getSystemService(InputMethodManager.class);
        if (imm != null) imm.showSoftInput(anchor, InputMethodManager.SHOW_FORCED);
    }

    private int dp(float v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }
}
