// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.transition.TransitionManager;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** The Rootspace 2.0 launcher: Obsidian/Frost onboarding (distribution, user, config), Home, and Search. */
public final class HomeActivity extends Activity {
    private enum Screen { PICK, USER, CONFIG, HOME, SEARCH }

    private final Handler main = new Handler(Looper.getMainLooper());
    private Screen screen;
    private boolean editing, expanded;
    private FrameLayout root;
    private int appliedTheme;

    @Override
    protected void attachBaseContext(android.content.Context base) {
        appliedTheme = ThemePrefs.mode(base);
        super.attachBaseContext(AppLanguage.wrap(ThemePrefs.wrap(base)));
    }

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        root = new FrameLayout(this);
        root.setFitsSystemWindows(true);
        setContentView(root);
        if (saved != null) {
            screen = Screen.valueOf(saved.getString("screen", Screen.PICK.name()));
            editing = saved.getBoolean("editing");
        }
    }

    @Override
    protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        if (screen != null) out.putString("screen", screen.name());
        out.putBoolean("editing", editing);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (appliedTheme != ThemePrefs.mode(this)) {
            recreate();
            return;
        }
        boolean done = LinuxInstaller.isInstalled(this) && getSharedPreferences("setup", MODE_PRIVATE)
                .getBoolean("done", false);
        if (done) {
            if (screen != Screen.SEARCH && !editing) screen = Screen.HOME;
        } else if (!LinuxInstaller.isInstalled(this)) {
            screen = Screen.PICK;
        } else if (screen != Screen.CONFIG) {
            screen = Screen.USER;
        }
        show(screen);
        if (LinuxInstaller.isRunning()) poll();
    }

    @Override
    protected void onPause() {
        main.removeCallbacksAndMessages(null);
        super.onPause();
    }

    @Override
    public void onBackPressed() {
        if (editing || screen == Screen.SEARCH) {
            editing = false;
            show(Screen.HOME);
        } else {
            moveTaskToBack(true);  // setup cannot be skipped
        }
    }

    private int dp(float v) { return Kit.dp(this, v); }

    private SharedPreferences linux() { return getSharedPreferences("linux", MODE_PRIVATE); }

    /** Draws a screen over the ambient Obsidian/Frost backdrop with a smooth slide-fade transition. */
    private void show(Screen s) {
        boolean moved = s != screen && root.getChildCount() > 0;
        screen = s;
        getWindow().getDecorView().setBackgroundColor(ThemePrefs.bg(this));

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(20), dp(14), dp(20), dp(16));
        page.setBackground(Kit.ambientBackdrop(this));

        if (s == Screen.PICK && !LinuxInstaller.isInstalled(this)) {
            steps(page, 1, "Distribution");
        } else if (s == Screen.USER || (s == Screen.CONFIG && !editing)) {
            steps(page, s == Screen.USER ? 2 : 3, s == Screen.USER ? "Account" : "Configuration");
        }

        ScrollView scroll = new ScrollView(this);
        scroll.setVerticalScrollBarEnabled(false);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(0, 0, 0, dp(12));
        scroll.addView(body);
        page.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));

        LinearLayout foot = new LinearLayout(this);
        foot.setOrientation(LinearLayout.VERTICAL);
        Kit.add(page, foot, 6);

        switch (s) {
            case PICK: pick(body, foot); break;
            case USER: user(body, foot); break;
            case CONFIG: config(body, foot); break;
            default: home(body, foot, s == Screen.SEARCH);
        }

        View old = moved ? root.getChildAt(root.getChildCount() - 1) : null;
        if (old == null) {
            root.removeAllViews();
            root.addView(page);
        } else {
            page.setAlpha(0f);
            page.setTranslationX(dp(40));
            root.addView(page);
            old.animate().alpha(0f).translationX(-dp(36)).setDuration(220)
                    .withEndAction(() -> root.removeView(old)).start();
            page.animate().alpha(1f).translationX(0f).setDuration(220).start();
        }
    }

    /** Segmented 3-step glowing onboarding indicator. */
    private void steps(LinearLayout page, int at, String caption) {
        int accent = ThemePrefs.accent(this);
        int accent2 = ThemePrefs.accent2(this);
        int soft = ThemePrefs.textSecondary(this);
        int track = ThemePrefs.raisedCard(this);

        LinearLayout meta = new LinearLayout(this);
        meta.setGravity(Gravity.CENTER_VERTICAL);
        TextView left = Kit.label(this, "STEP " + at + " OF 3", 12, accent, true);
        left.setLetterSpacing(0.08f);
        meta.addView(left, new LinearLayout.LayoutParams(0, -2, 1));
        meta.addView(Kit.label(this, caption, 12, soft, false));
        Kit.add(page, meta, 2);

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setContentDescription("Setup step " + at + " of 3");
        for (int i = 1; i <= 3; i++) {
            View seg = new View(this);
            if (i < at) {
                seg.setBackground(Kit.shape(this, accent2, 99, 0));
            } else if (i == at) {
                seg.setBackground(Kit.gradientShape(this, accent, accent2, 99));
            } else {
                seg.setBackground(Kit.shape(this, track, 99, 0));
            }
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(5), 1);
            if (i > 1) lp.leftMargin = dp(6);
            bar.addView(seg, lp);
        }
        Kit.add(page, bar, 8);
    }

    // ---- onboarding ----

    private void pick(LinearLayout body, LinearLayout foot) {
        int text = ThemePrefs.textPrimary(this);
        int soft = ThemePrefs.textSecondary(this);
        int accent = ThemePrefs.accent(this);
        int cardBg = ThemePrefs.card(this);
        int line = ThemePrefs.line(this);

        Kit.text(body, "Welcome", 30, text, 18).setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        Kit.text(body, "Choose your Linux distribution & desktop", 14, soft, 4);

        for (Distro d : Distro.values()) {
            LinearLayout card = new LinearLayout(this);
            card.setOrientation(LinearLayout.VERTICAL);
            card.setPadding(dp(16), dp(16), dp(16), dp(16));
            boolean isSelected = d.available && expanded;
            card.setBackground(Kit.shape(this, cardBg, 24, isSelected ? accent : line, isSelected ? 1.5f : 1f));
            Kit.add(body, card, 14);

            LinearLayout head = new LinearLayout(this);
            head.setGravity(Gravity.CENTER_VERTICAL);
            head.addView(Kit.mark(this, d.label, 48, d.available ? accent : soft));

            LinearLayout info = new LinearLayout(this);
            info.setOrientation(LinearLayout.VERTICAL);
            LinearLayout.LayoutParams ilp = new LinearLayout.LayoutParams(0, -2, 1);
            ilp.leftMargin = dp(14);
            head.addView(info, ilp);
            info.addView(Kit.label(this, d.available ? "Arch Linux ARM" : d.label, 16, text, true));
            info.addView(Kit.label(this, d.available ? "Rolling release · fastest mirror auto-rank" : "Coming soon", 12.5f, soft, false));

            if (!d.available) {
                card.setAlpha(0.5f);
                card.addView(head);
                continue;
            }

            if (expanded) {
                ImageView check = Kit.icon(this, R.drawable.ic_ui_check_circle, 22, accent);
                head.addView(check);
            } else {
                head.addView(Kit.icon(this, R.drawable.ic_ui_chevron, 18, soft));
            }
            card.addView(head);

            head.setClickable(true);
            head.setFocusable(true);
            head.setOnClickListener(v -> {
                TransitionManager.beginDelayedTransition(body);
                d.remember(this);
                expanded = true;
                show(Screen.PICK);
            });

            if (!expanded) continue;

            LinearLayout desktops = new LinearLayout(this);
            desktops.setOrientation(LinearLayout.VERTICAL);
            Kit.add(card, desktops, 14);

            int delay = 0;
            LinuxDesktop.Environment[] options = new LinuxDesktop.Environment[] {
                    LinuxDesktop.Environment.XFCE,
                    LinuxDesktop.Environment.KDE,
                    LinuxDesktop.Environment.SWAY
            };
            for (LinuxDesktop.Environment e : options) {
                boolean chosen = LinuxDesktop.environment(this) == e;
                LinearLayout row = new LinearLayout(this);
                row.setGravity(Gravity.CENTER_VERTICAL);
                row.setPadding(dp(14), dp(12), dp(14), dp(12));
                int bgRow = chosen ? Kit.alpha(accent, ThemePrefs.isDark(this) ? 40 : 28) : ThemePrefs.raisedCard(this);
                Kit.press(row, bgRow, 16, chosen ? accent : line, v -> {
                    LinuxDesktop.setEnvironment(this, e);
                    show(Screen.PICK);
                });

                LinearLayout left = new LinearLayout(this);
                left.setOrientation(LinearLayout.VERTICAL);
                LinearLayout titleLine = new LinearLayout(this);
                titleLine.setGravity(Gravity.CENTER_VERTICAL);
                titleLine.addView(Kit.label(this, e.label, 14, text, true));
                TextView badge = Kit.chip(this,
                        e == LinuxDesktop.Environment.XFCE ? "Recommended" : "Beta",
                        chosen ? accent : ThemePrefs.bg(this),
                        chosen ? ThemePrefs.onAccent(this) : soft, 0);
                LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(-2, -2);
                blp.leftMargin = dp(8);
                titleLine.addView(badge, blp);
                left.addView(titleLine);

                String desc = e == LinuxDesktop.Environment.XFCE
                        ? "Lightest CPU · Xfwm compositing off"
                        : (e == LinuxDesktop.Environment.KDE ? "Full desktop suite" : "Keyboard-driven tiling compositor");
                TextView sub = Kit.label(this, desc, 12, soft, false);
                sub.setPadding(0, dp(2), 0, 0);
                left.addView(sub);
                row.addView(left, new LinearLayout.LayoutParams(0, -2, 1));

                View dot = new View(this);
                dot.setBackground(Kit.shape(this, chosen ? accent : 0, 99, chosen ? accent : soft, 2f));
                row.addView(dot, new LinearLayout.LayoutParams(dp(14), dp(14)));

                Kit.add(desktops, row, 8);
                if (!LinuxInstaller.isRunning()) {
                    row.setAlpha(0f);
                    row.setTranslationX(dp(18));
                    row.animate().alpha(1f).translationX(0f).setDuration(200).setStartDelay(delay += 45).start();
                }
            }
        }

        LinuxInstaller.Status st = LinuxInstaller.status;
        if (LinuxInstaller.isRunning()) {
            LinearLayout box = new LinearLayout(this);
            box.setOrientation(LinearLayout.VERTICAL);
            box.setPadding(dp(14), dp(12), dp(14), dp(12));
            box.setBackground(Kit.shape(this, cardBg, 18, line, 1f));
            ProgressBar bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
            bar.setMax(1000);
            bar.setIndeterminate(st.total <= 0);
            if (st.total > 0) bar.setProgress((int) Math.min(1000, st.done * 1000 / st.total));
            bar.setProgressTintList(android.content.res.ColorStateList.valueOf(accent));
            box.addView(bar, new LinearLayout.LayoutParams(-1, -2));
            String phaseName = st.phase.name().charAt(0)
                    + st.phase.name().substring(1).toLowerCase(java.util.Locale.ROOT);
            Kit.text(box, phaseName + (st.detail.isEmpty() ? "" : ": " + st.detail), 12.5f, soft, 6);
            Kit.add(foot, box, 0);
        } else {
            if (st.phase == LinuxInstaller.Phase.FAILED) {
                Kit.text(foot, "Install failed: " + st.error + ". Check your connection and try again.",
                        13, getColor(R.color.error), 0);
            }
            TextView install = Kit.button(foot, "Install Arch Linux  \u2192", true, 8, v -> {
                LinuxInstaller.startDownloadAndInstall(this);
                show(Screen.PICK);
                poll();
            });
            install.setEnabled(expanded);
            install.setAlpha(expanded ? 1f : 0.45f);
        }
    }

    /** Redraws while the installer runs, and moves on when it is done. */
    private void poll() {
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        main.removeCallbacksAndMessages(null);
        main.postDelayed(new Runnable() {
            @Override
            public void run() {
                if (LinuxInstaller.isRunning()) {
                    expanded = true;
                    show(Screen.PICK);
                    main.postDelayed(this, 500);
                } else {
                    getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                    show(LinuxInstaller.isInstalled(HomeActivity.this) ? Screen.USER : Screen.PICK);
                }
            }
        }, 500);
    }

    private EditText field(LinearLayout parent, String labelText, String hint, int type, String value) {
        int soft = ThemePrefs.textSecondary(this);
        if (labelText != null) {
            TextView l = Kit.label(this, labelText, 12, soft, true);
            l.setLetterSpacing(0.06f);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
            lp.topMargin = dp(10);
            lp.bottomMargin = dp(4);
            parent.addView(l, lp);
        }
        EditText e = new EditText(this);
        e.setHint(hint);
        e.setInputType(type);
        e.setText(value);
        e.setSingleLine(true);
        e.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        e.setMinHeight(dp(50));
        e.setPadding(dp(16), 0, dp(16), 0);
        e.setTextColor(ThemePrefs.textPrimary(this));
        e.setHintTextColor(soft);
        e.setBackground(Kit.shape(this, ThemePrefs.raisedCard(this), 14, ThemePrefs.line(this), 1f));
        Kit.add(parent, e, labelText == null ? 10 : 0);
        return e;
    }

    private void user(LinearLayout body, LinearLayout foot) {
        int text = ThemePrefs.textPrimary(this);
        int soft = ThemePrefs.textSecondary(this);
        int accent = ThemePrefs.accent(this);

        Kit.text(body, "Create account", 28, text, 18);
        Kit.text(body, "Created automatically on first boot", 14, soft, 4);

        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(16), dp(8), dp(16), dp(18));
        card.setBackground(Kit.shape(this, ThemePrefs.card(this), 24, ThemePrefs.line(this), 1f));
        Kit.add(body, card, 16);

        EditText name = field(card, "USERNAME", "e.g. archuser",
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS,
                linux().getString("user", ""));
        EditText pass = field(card, "PASSWORD", "Choose a password",
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD, "");

        TextView tip = Kit.text(body,
                "Desktop configs for a non-root user are seeded once via a .rootspace_seeded marker so later boots stay fast.",
                12.5f, soft, 14);
        tip.setPadding(dp(14), dp(12), dp(14), dp(12));
        tip.setBackground(Kit.shape(this, Kit.alpha(accent, ThemePrefs.isDark(this) ? 28 : 18), 16,
                Kit.alpha(accent, 70), 1f));

        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        TextView rootBtn = Kit.label(this, "Use root", 14, text, true);
        rootBtn.setGravity(Gravity.CENTER);
        rootBtn.setMinHeight(dp(48));
        rootBtn.setPadding(dp(18), dp(8), dp(18), dp(8));
        Kit.press(rootBtn, ThemePrefs.raisedCard(this), 24, ThemePrefs.line(this), v -> {
            saveUser("", "");
            show(Screen.CONFIG);
        });
        bar.addView(rootBtn);

        TextView next = Kit.label(this, "Continue  \u2192", 15, ThemePrefs.onAccent(this), true);
        next.setGravity(Gravity.CENTER);
        next.setMinHeight(dp(48));
        next.setPadding(dp(24), dp(8), dp(24), dp(8));
        next.setContentDescription("Next");
        Kit.pressGradient(next, accent, ThemePrefs.accent2(this), 24, v -> {
            String u = name.getText().toString().trim(), p = pass.getText().toString();
            if (!u.matches("[a-z_][a-z0-9_-]{0,31}") || u.equals("root")) {
                name.setError("Start with a small letter; use a-z, 0-9, - or _. Not \"root\".");
            } else if (p.isEmpty()) {
                pass.setError("Enter a password");
            } else if (saveUser(u, p)) {
                show(Screen.CONFIG);
            } else {
                pass.setError("Could not save. Free some storage and try again.");
            }
        });
        LinearLayout.LayoutParams nlp = new LinearLayout.LayoutParams(0, -2, 1);
        nlp.leftMargin = dp(10);
        bar.addView(next, nlp);
        Kit.add(foot, bar, 0);
    }

    /** The session script makes the account on the next start, then deletes this file. */
    private boolean saveUser(String user, String password) {
        File dir = new File(LinuxInstaller.rootDir(this), "var/lib/rootspace");
        File pending = new File(dir, "newuser");
        try {
            dir.mkdirs();
            if (user.isEmpty()) {
                Files.deleteIfExists(pending.toPath());
                Files.deleteIfExists(new File(dir, "user").toPath());
            } else {
                Files.write(pending.toPath(), (user + ":" + password + "\n").getBytes(StandardCharsets.UTF_8));
                pending.setReadable(false, false);
                pending.setReadable(true, true);
            }
        } catch (IOException e) {
            return false;
        }
        linux().edit().putString("user", user).apply();
        return true;
    }

    private void segChoice(LinearLayout group, int idx, int total, String label, String value,
                           String[] options, java.util.function.IntConsumer picked) {
        int text = ThemePrefs.textPrimary(this);
        int accent = ThemePrefs.accent(this);
        int card = ThemePrefs.card(this);
        int line = ThemePrefs.line(this);

        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setMinimumHeight(dp(56));
        row.setPadding(dp(16), dp(12), dp(16), dp(12));

        float outer = dp(18), inner = dp(6);
        float topR = idx == 0 ? outer : inner;
        float botR = idx == total - 1 ? outer : inner;
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(card);
        bg.setCornerRadii(new float[] {topR, topR, topR, topR, botR, botR, botR, botR});
        bg.setStroke(Math.max(1, dp(0.75f)), line);
        row.setBackground(bg);
        row.setClickable(true);
        row.setFocusable(true);
        row.setOnClickListener(v -> Dialogs.builder(this).setTitle(label)
                .setItems(options, (d, i) -> {
                    picked.accept(i);
                    show(Screen.CONFIG);
                }).show());

        row.addView(Kit.label(this, label, 15, text, true), new LinearLayout.LayoutParams(0, -2, 1));
        TextView val = Kit.label(this, value, 13, accent, true);
        val.setTypeface(Typeface.MONOSPACE);
        row.addView(val);

        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        if (idx > 0) lp.topMargin = dp(2.5f);
        group.addView(row, lp);
    }

    private void config(LinearLayout body, LinearLayout foot) {
        int text = ThemePrefs.textPrimary(this);
        int soft = ThemePrefs.textSecondary(this);

        Kit.text(body, "Configuration", 28, text, 18);
        Kit.text(body, "Tuned for speed out of the box", 14, soft, 4);

        LinearLayout nameBox = new LinearLayout(this);
        nameBox.setOrientation(LinearLayout.VERTICAL);
        nameBox.setPadding(dp(16), dp(6), dp(16), dp(16));
        nameBox.setBackground(Kit.shape(this, ThemePrefs.card(this), 22, ThemePrefs.line(this), 1f));
        EditText machine = field(nameBox, "MACHINE NAME", "Arch machine", InputType.TYPE_CLASS_TEXT, machineName());
        machine.addTextChangedListener(watch(s -> linux().edit().putString("machine", s).apply()));
        Kit.add(body, nameBox, 16);

        LinearLayout group = new LinearLayout(this);
        group.setOrientation(LinearLayout.VERTICAL);
        Kit.add(body, group, 14);

        LinuxDesktop.Resolution[] all = LinuxDesktop.Resolution.values();
        String[] labels = new String[all.length];
        for (int i = 0; i < all.length; i++) labels[i] = all[i].label;
        segChoice(group, 0, 3, "Resolution", LinuxDesktop.resolution(this).label, labels,
                i -> LinuxDesktop.setResolution(this, all[i]));

        int[] caps = {0, 30, 45};
        int cap = linux().getInt("fps_cap", 0);
        segChoice(group, 1, 3, "FPS cap", cap == 0 ? "None" : cap + " FPS",
                new String[] {"None", "30 FPS", "45 FPS"},
                i -> linux().edit().putInt("fps_cap", caps[i]).apply());

        segChoice(group, 2, 3, "Mouse mode", LinuxDesktop.trackpad(this) ? "Trackpad" : "Touchscreen",
                new String[] {"Trackpad", "Touchscreen"},
                i -> linux().edit().putBoolean("trackpad", i == 0).apply());

        LinearLayout zinkCard = new LinearLayout(this);
        zinkCard.setGravity(Gravity.CENTER_VERTICAL);
        zinkCard.setPadding(dp(16), dp(12), dp(16), dp(12));
        zinkCard.setBackground(Kit.shape(this, ThemePrefs.card(this), 18, ThemePrefs.line(this), 1f));
        LinearLayout zText = new LinearLayout(this);
        zText.setOrientation(LinearLayout.VERTICAL);
        zText.addView(Kit.label(this, "Zink / Vulkan", 15, text, true));
        zText.addView(Kit.label(this, "Auto-skips software lavapipe double-emulation", 12, soft, false));
        zinkCard.addView(zText, new LinearLayout.LayoutParams(0, -2, 1));
        Switch zink = new Switch(this);
        zink.setChecked(LinuxDesktop.useVulkanZink(this));
        zink.setOnCheckedChangeListener((v, on) -> LinuxDesktop.setVulkanZink(this, on));
        zinkCard.addView(zink);
        zinkCard.setOnClickListener(v -> zink.toggle());
        Kit.add(body, zinkCard, 12);

        if (!editing) {
            LinuxDesktop.setVulkanZink(this, zink.isChecked());
            linux().edit().putBoolean("trackpad", LinuxDesktop.trackpad(this)).apply();
        }
        Kit.button(foot, editing ? "Save changes" : "Finish setup  \u2192", true, 0, v -> {
            editing = false;
            Setup.markDone(this);
            show(Screen.HOME);
        });
        if (!editing) {
            Kit.text(foot, "First start downloads " + LinuxDesktop.environment(this).label + ". Stay online.",
                    12.5f, soft, 8).setGravity(Gravity.CENTER);
        }
    }

    private interface Changed { void to(String s); }

    private static TextWatcher watch(Changed c) {
        return new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int d) { }
            @Override public void onTextChanged(CharSequence s, int a, int b, int d) { c.to(s.toString().trim()); }
            @Override public void afterTextChanged(Editable e) { }
        };
    }

    private String machineName() {
        String s = linux().getString("machine", "");
        return s.isEmpty() ? "Arch machine" : s;
    }

    // ---- home and search ----

    private void home(LinearLayout body, LinearLayout foot, boolean search) {
        int text = ThemePrefs.textPrimary(this);
        int soft = ThemePrefs.textSecondary(this);
        int accent = ThemePrefs.accent(this);
        int accent2 = ThemePrefs.accent2(this);
        String user = linux().getString("user", "");
        String displayUser = user.isEmpty() ? "root" : user;

        // Greeting header with live ARM64 status pulse + user avatar badge.
        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout headLeft = new LinearLayout(this);
        headLeft.setOrientation(LinearLayout.VERTICAL);

        LinearLayout statusLine = new LinearLayout(this);
        statusLine.setGravity(Gravity.CENTER_VERTICAL);
        View dot = new View(this);
        dot.setBackground(Kit.shape(this, accent2, 99, 0));
        LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(dp(8), dp(8));
        dlp.rightMargin = dp(6);
        statusLine.addView(dot, dlp);
        TextView badge = Kit.label(this, "ARM64 \u00B7 READY", 12, soft, true);
        badge.setLetterSpacing(0.08f);
        statusLine.addView(badge);
        headLeft.addView(statusLine);

        TextView greet = Kit.label(this, search ? "Search" : "Hi, " + displayUser, 28, text, true);
        greet.setPadding(0, dp(2), 0, 0);
        headLeft.addView(greet);
        header.addView(headLeft, new LinearLayout.LayoutParams(0, -2, 1));

        TextView avatar = Kit.label(this, displayUser.substring(0, 1).toUpperCase(java.util.Locale.ROOT),
                16, ThemePrefs.onAccent(this), true);
        avatar.setGravity(Gravity.CENTER);
        avatar.setBackground(Kit.gradientShape(this, accent, accent2, 14));
        header.addView(avatar, new LinearLayout.LayoutParams(dp(42), dp(42)));
        Kit.add(body, header, 8);

        if (Setup.phantom(this) == Setup.Phantom.ON) {
            LinearLayout warnBanner = new LinearLayout(this);
            warnBanner.setGravity(Gravity.CENTER_VERTICAL);
            warnBanner.setPadding(dp(14), dp(12), dp(14), dp(12));
            int warn = getColor(R.color.warn);
            Kit.press(warnBanner, Kit.alpha(warn, ThemePrefs.isDark(this) ? 32 : 24), 18,
                    Kit.alpha(warn, 120), v -> startActivity(new Intent(this, SetupActivity.class)));
            warnBanner.addView(Kit.icon(this, R.drawable.ic_ui_warning, 20, warn));
            TextView wMsg = Kit.label(this, "Android may stop your desktop. Tap to fix.", 13, text, true);
            LinearLayout.LayoutParams wlp = new LinearLayout.LayoutParams(0, -2, 1);
            wlp.leftMargin = dp(10);
            warnBanner.addView(wMsg, wlp);
            warnBanner.addView(Kit.icon(this, R.drawable.ic_ui_chevron, 16, soft));
            Kit.add(body, warnBanner, 14);
        }

        LinearLayout list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        Kit.add(body, list, 6);
        machine(list, "");

        // 3-tile telemetry strip showcasing active runtime optimizations.
        if (!search) {
            LinearLayout strip = new LinearLayout(this);
            strip.setOrientation(LinearLayout.HORIZONTAL);
            strip.addView(metricTile(R.drawable.ic_ui_home_display, accent, "PIPELINE", "Dirty-Row"),
                    metricLp(0));
            strip.addView(metricTile(R.drawable.ic_ui_home_diagnostics, accent2, "BRIDGE", "NEON"),
                    metricLp(8));
            strip.addView(metricTile(R.drawable.ic_ui_home_hardware, accent, "AUDIO", "48 kHz"),
                    metricLp(8));
            Kit.add(body, strip, 14);

            LinearLayout runtimeCard = new LinearLayout(this);
            runtimeCard.setGravity(Gravity.CENTER_VERTICAL);
            runtimeCard.setPadding(dp(14), dp(12), dp(14), dp(12));
            Kit.press(runtimeCard, ThemePrefs.card(this), 20, ThemePrefs.line(this),
                    v -> startActivity(new Intent(this, SettingsActivity.class)));
            FrameLayout well = new FrameLayout(this);
            well.setBackground(Kit.shape(this, Kit.alpha(accent2, 30), 12, 0));
            well.addView(Kit.icon(this, R.drawable.ic_ui_check_circle, 18, accent2),
                    new FrameLayout.LayoutParams(dp(18), dp(18), Gravity.CENTER));
            runtimeCard.addView(well, new LinearLayout.LayoutParams(dp(36), dp(36)));

            LinearLayout rtText = new LinearLayout(this);
            rtText.setOrientation(LinearLayout.VERTICAL);
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(0, -2, 1);
            rlp.leftMargin = dp(12);
            rtText.addView(Kit.label(this, "Runtime ready", 13.5f, text, true));
            rtText.addView(Kit.label(this, "Futex sync \u00B7 4 MB socket buffer", 12, soft, false));
            runtimeCard.addView(rtText, rlp);
            runtimeCard.addView(Kit.icon(this, R.drawable.ic_ui_chevron, 16, soft));
            Kit.add(body, runtimeCard, 12);
        }

        if (search) {
            EditText q = field(foot, null, "Search machines or desktop...", InputType.TYPE_CLASS_TEXT, "");
            q.addTextChangedListener(watch(s -> machine(list, s)));
        }

        // Floating glass bottom navigation dock with vector icons.
        LinearLayout dockWrap = new LinearLayout(this);
        dockWrap.setGravity(Gravity.CENTER_HORIZONTAL);
        LinearLayout dock = new LinearLayout(this);
        dock.setGravity(Gravity.CENTER_VERTICAL);
        dock.setPadding(dp(6), dp(6), dp(6), dp(6));
        int dockBg = ThemePrefs.isDark(this) ? 0xDD0F1723 : 0xEEFFFFFF;
        dock.setBackground(Kit.shape(this, dockBg, 99, ThemePrefs.line(this), 1f));
        dock.setElevation(dp(8));

        dock.addView(dockItem(R.drawable.ic_ui_nav_home, "Home", !search, v -> show(Screen.HOME)));
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(-2, -2);
        slp.leftMargin = dp(4);
        dock.addView(dockItem(R.drawable.ic_ui_search, "Search", search, v -> show(Screen.SEARCH)), slp);

        View sep = new View(this);
        sep.setBackgroundColor(ThemePrefs.line(this));
        LinearLayout.LayoutParams sepLp = new LinearLayout.LayoutParams(Math.max(1, dp(1)), dp(22));
        sepLp.leftMargin = dp(8);
        sepLp.rightMargin = dp(8);
        dock.addView(sep, sepLp);

        FrameLayout gearBtn = new FrameLayout(this);
        gearBtn.setContentDescription("Settings");
        gearBtn.addView(Kit.icon(this, R.drawable.ic_ui_nav_settings, 19, text),
                new FrameLayout.LayoutParams(dp(19), dp(19), Gravity.CENTER));
        Kit.press(gearBtn, ThemePrefs.raisedCard(this), 99, ThemePrefs.line(this),
                v -> startActivity(new Intent(this, SettingsActivity.class)));
        dock.addView(gearBtn, new LinearLayout.LayoutParams(dp(40), dp(40)));

        dockWrap.addView(dock);
        Kit.add(foot, dockWrap, 10);
    }

    private LinearLayout.LayoutParams metricLp(int leftDp) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -2, 1);
        lp.leftMargin = dp(leftDp);
        return lp;
    }

    private LinearLayout metricTile(int iconRes, int tint, String key, String value) {
        LinearLayout tile = new LinearLayout(this);
        tile.setOrientation(LinearLayout.VERTICAL);
        tile.setPadding(dp(11), dp(10), dp(11), dp(10));
        tile.setBackground(Kit.shape(this, ThemePrefs.card(this), 18, ThemePrefs.line(this), 1f));

        LinearLayout top = new LinearLayout(this);
        top.setGravity(Gravity.CENTER_VERTICAL);
        top.addView(Kit.icon(this, iconRes, 14, tint));
        TextView k = Kit.label(this, key, 12, ThemePrefs.textSecondary(this), true);
        k.setSingleLine(true);
        k.setEllipsize(TextUtils.TruncateAt.END);
        LinearLayout.LayoutParams klp = new LinearLayout.LayoutParams(-2, -2);
        klp.leftMargin = dp(5);
        top.addView(k, klp);
        tile.addView(top);

        TextView v = Kit.label(this, value, 13, ThemePrefs.textPrimary(this), true);
        v.setTypeface(Typeface.MONOSPACE);
        v.setPadding(0, dp(4), 0, 0);
        tile.addView(v);
        return tile;
    }

    private LinearLayout dockItem(int iconRes, String label, boolean active, View.OnClickListener click) {
        int fg = active ? ThemePrefs.onAccent(this) : ThemePrefs.textSecondary(this);
        LinearLayout item = new LinearLayout(this);
        item.setGravity(Gravity.CENTER_VERTICAL);
        item.setMinimumHeight(dp(40));
        item.setPadding(dp(16), dp(8), dp(16), dp(8));
        item.addView(Kit.icon(this, iconRes, 17, fg));
        TextView t = Kit.label(this, label, 13, fg, true);
        LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(-2, -2);
        tlp.leftMargin = dp(7);
        item.addView(t, tlp);
        if (active) {
            Kit.pressGradient(item, ThemePrefs.accent(this), ThemePrefs.accent2(this), 99, click);
        } else {
            Kit.press(item, Color.TRANSPARENT, 99, click);
        }
        item.setSelected(active);
        return item;
    }

    private void machine(LinearLayout list, String query) {
        list.removeAllViews();
        int text = ThemePrefs.textPrimary(this);
        int soft = ThemePrefs.textSecondary(this);
        int accent = ThemePrefs.accent(this);
        LinuxDesktop.Environment env = LinuxDesktop.environment(this);
        LinuxDesktop.Resolution res = LinuxDesktop.resolution(this);

        String haystack = (machineName() + " arch linux " + env.label).toLowerCase(java.util.Locale.ROOT);
        if (!haystack.contains(query.toLowerCase(java.util.Locale.ROOT))) {
            TextView empty = Kit.text(list, "No machine matches. Try its name, \"arch\" or the desktop.", 14, soft, 14);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(dp(20), dp(28), dp(20), dp(28));
            empty.setBackground(Kit.shape(this, ThemePrefs.card(this), 24, ThemePrefs.line(this), 1f));
            return;
        }

        // Hero Machine Card.
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(14), dp(14), dp(14), dp(14));
        card.setBackground(Kit.shape(this, ThemePrefs.card(this), 28, ThemePrefs.line(this), 1f));
        card.setElevation(dp(4));
        Kit.add(list, card, 10);

        // Full-width desktop preview frame with overlaid spec chips.
        FrameLayout preview = new FrameLayout(this);
        preview.setBackground(Kit.gradientShape(this, 0xFF08131F, 0xFF0D243A, 20));
        preview.setClipToOutline(true);
        Bitmap frame = lastFrame();
        if (frame != null) {
            ImageView image = new ImageView(this);
            image.setImageBitmap(frame);
            image.setScaleType(ImageView.ScaleType.CENTER_CROP);
            image.setContentDescription("The desktop as last seen");
            preview.addView(image, new FrameLayout.LayoutParams(-1, -1));
        } else {
            View archMark = Kit.mark(this, "Arch", 58, accent);
            preview.addView(archMark, new FrameLayout.LayoutParams(dp(58), dp(58), Gravity.CENTER));
        }

        LinearLayout chips = new LinearLayout(this);
        chips.setGravity(Gravity.CENTER_VERTICAL);
        chips.addView(Kit.chip(this, res.label, 0xB8050A12, 0xFFE8F4FD, 0x33FFFFFF));
        TextView deChip = Kit.chip(this, env.label, Kit.alpha(accent, 64), 0xFFFFFFFF, Kit.alpha(accent, 140));
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(-2, -2);
        clp.leftMargin = dp(6);
        chips.addView(deChip, clp);
        FrameLayout.LayoutParams chipsLp = new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.START);
        chipsLp.leftMargin = dp(10);
        chipsLp.bottomMargin = dp(10);
        preview.addView(chips, chipsLp);

        card.addView(preview, new LinearLayout.LayoutParams(-1, dp(156)));

        // Machine title row.
        LinearLayout titleRow = new LinearLayout(this);
        titleRow.setGravity(Gravity.CENTER_VERTICAL);
        titleRow.setPadding(dp(4), dp(14), dp(4), dp(2));
        LinearLayout titles = new LinearLayout(this);
        titles.setOrientation(LinearLayout.VERTICAL);
        titles.addView(Kit.label(this, machineName(), 19, text, true));
        String mode = LinuxDesktop.useVulkanZink(this) ? "Zink auto" : "Software";
        titles.addView(Kit.label(this, "Arch Linux ARM \u00B7 " + env.label + " \u00B7 " + mode, 12.5f, soft, false));
        titleRow.addView(titles, new LinearLayout.LayoutParams(0, -2, 1));
        TextView stateChip = Kit.chip(this, "idle", Kit.alpha(accent, 34), accent, 0);
        stateChip.setTypeface(Typeface.MONOSPACE);
        titleRow.addView(stateChip);
        card.addView(titleRow);

        // Action row: bold Start Desktop pill + Configure icon pill.
        LinearLayout actions = new LinearLayout(this);
        actions.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout startBtn = new LinearLayout(this);
        startBtn.setGravity(Gravity.CENTER);
        startBtn.setMinimumHeight(dp(48));
        startBtn.addView(Kit.icon(this, R.drawable.ic_ui_nav_play, 15, ThemePrefs.onAccent(this)));
        TextView startText = Kit.label(this, "Start Desktop", 15, ThemePrefs.onAccent(this), true);
        LinearLayout.LayoutParams stlp = new LinearLayout.LayoutParams(-2, -2);
        stlp.leftMargin = dp(8);
        startBtn.addView(startText, stlp);
        Kit.pressGradient(startBtn, accent, ThemePrefs.accent2(this), 20, v -> {
            Distro.ARCH.remember(this);
            startActivity(new Intent(this, MainActivity.class));
        });
        actions.addView(startBtn, new LinearLayout.LayoutParams(0, -2, 1));

        FrameLayout cfgBtn = new FrameLayout(this);
        cfgBtn.setContentDescription("Configure machine");
        cfgBtn.addView(Kit.icon(this, R.drawable.ic_ui_nav_tune, 19, text),
                new FrameLayout.LayoutParams(dp(19), dp(19), Gravity.CENTER));
        Kit.press(cfgBtn, ThemePrefs.raisedCard(this), 18, ThemePrefs.line(this), v -> {
            editing = true;
            show(Screen.CONFIG);
        });
        LinearLayout.LayoutParams cfgLp = new LinearLayout.LayoutParams(dp(48), dp(48));
        cfgLp.leftMargin = dp(8);
        actions.addView(cfgBtn, cfgLp);
        Kit.add(card, actions, 12);
    }

    /** A quarter-size copy of the last framebuffer (rootspace_linux_proto.h), or null. */
    private Bitmap lastFrame() {
        File fb = new File(Device.LINUX_ARCH.home(this), "run/fb0.raw");
        try (FileInputStream in = new FileInputStream(fb)) {
            ByteBuffer m = in.getChannel().map(java.nio.channels.FileChannel.MapMode.READ_ONLY, 0, fb.length())
                    .order(ByteOrder.LITTLE_ENDIAN);
            int w = m.getInt(8), h = m.getInt(12);
            if (m.getInt(0) != 0x42464C49 || w < 4 || h < 4 || w > 4096 || h > 4096
                    || fb.length() < 64 + 4L * w * h) return null;
            int[] out = new int[(w / 4) * (h / 4)];
            for (int y = 0; y < h / 4; y++) {
                for (int x = 0; x < w / 4; x++) {
                    int v = m.getInt(64 + 4 * (y * 4 * w + x * 4));  // ABGR when read little-endian
                    out[y * (w / 4) + x] = 0xFF000000 | (v & 0xFF) << 16 | (v & 0xFF00) | (v >> 16 & 0xFF);
                }
            }
            return Bitmap.createBitmap(out, w / 4, h / 4, Bitmap.Config.ARGB_8888);
        } catch (IOException | RuntimeException e) {
            return null;
        }
    }
}
