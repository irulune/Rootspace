// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.transition.TransitionManager;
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

/** The launcher: onboarding (distribution, user, configuration), then Home and Search. */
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

    /** Draws a screen; a different one slides in from the right while the old one fades left. */
    private void show(Screen s) {
        boolean moved = s != screen && root.getChildCount() > 0;
        screen = s;
        getWindow().getDecorView().setBackgroundColor(ThemePrefs.bg(this));
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(20), dp(16), dp(20), dp(16));
        page.setBackgroundColor(ThemePrefs.bg(this));
        if (s == Screen.USER || s == Screen.CONFIG && !editing) steps(page, s == Screen.USER ? 1 : 2);
        ScrollView scroll = new ScrollView(this);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(body);
        page.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        LinearLayout foot = new LinearLayout(this);
        foot.setOrientation(LinearLayout.VERTICAL);
        Kit.add(page, foot, 8);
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
            page.setAlpha(0);
            page.setTranslationX(dp(48));
            root.addView(page);
            old.animate().alpha(0).translationX(-dp(48)).setDuration(220)
                    .withEndAction(() -> root.removeView(old)).start();
            page.animate().alpha(1).translationX(0).setDuration(220).start();
        }
    }

    private void steps(LinearLayout page, int at) {
        ProgressBar bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(300);
        bar.setProgress((at - 1) * 100);
        bar.setContentDescription("Setup step " + at + " of 2");
        Kit.add(page, bar, 0);
        android.animation.ObjectAnimator.ofInt(bar, "progress", at * 100, at * 100 + 50).setDuration(500).start();
    }

    // ---- onboarding ----

    private void pick(LinearLayout body, LinearLayout foot) {
        int text = ThemePrefs.textPrimary(this), soft = ThemePrefs.textSecondary(this);
        Kit.text(body, "Welcome", 32, text, 16);
        Kit.text(body, "Pick a distribution", 16, soft, 4);
        for (Distro d : Distro.values()) {
            LinearLayout card = new LinearLayout(this);
            card.setGravity(Gravity.CENTER_VERTICAL);
            card.setPadding(dp(16), dp(16), dp(16), dp(16));
            card.setMinimumHeight(dp(104));
            Kit.add(body, card, 16);
            LinearLayout name = new LinearLayout(this);
            name.setOrientation(LinearLayout.VERTICAL);
            name.setGravity(Gravity.CENTER_HORIZONTAL);
            name.addView(Kit.mark(this, d.label, 48, d.available ? ThemePrefs.accent(this) : soft));
            Kit.text(name, d.available ? d.label : d.label + "\nNot available yet", 15, d.available ? text : soft, 4)
                    .setGravity(Gravity.CENTER);
            if (!d.available) {
                card.setBackground(Kit.shape(this, ThemePrefs.card(this), 20, 0));
                card.setAlpha(0.45f);
                card.addView(name, new LinearLayout.LayoutParams(-1, -2));
                continue;
            }
            card.addView(name, new LinearLayout.LayoutParams(0, -2, expanded ? 2 : 1));
            Kit.press(card, ThemePrefs.card(this), 20, v -> {
                TransitionManager.beginDelayedTransition(body);
                d.remember(this);
                expanded = true;
                show(Screen.PICK);
            });
            if (!expanded) continue;
            LinearLayout desktops = new LinearLayout(this);
            desktops.setOrientation(LinearLayout.VERTICAL);
            card.addView(desktops, new LinearLayout.LayoutParams(0, -2, 3));
            int delay = 0;
            for (LinuxDesktop.Environment e : new LinuxDesktop.Environment[] {LinuxDesktop.Environment.XFCE,
                    LinuxDesktop.Environment.KDE, LinuxDesktop.Environment.SWAY}) {
                boolean chosen = LinuxDesktop.environment(this) == e;
                TextView b = Kit.button(desktops, e.label + (e == LinuxDesktop.Environment.XFCE ? "" : " (untested)")
                        + "  \u2192", chosen, 4, v -> {
                    LinuxDesktop.setEnvironment(this, e);
                    show(Screen.PICK);
                });
                b.setSelected(chosen);
                if (LinuxInstaller.isRunning()) continue;  // redrawn often: no replay
                b.setAlpha(0);
                b.setTranslationX(dp(24));
                b.animate().alpha(1).translationX(0).setStartDelay(delay += 50).start();
            }
        }
        LinuxInstaller.Status st = LinuxInstaller.status;
        if (LinuxInstaller.isRunning()) {
            LinearLayout line = new LinearLayout(this);
            line.setGravity(Gravity.CENTER_VERTICAL);
            Kit.text(line, "\u2913  ", 24, ThemePrefs.accent(this), 0);
            ProgressBar bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
            bar.setMax(1000);
            bar.setIndeterminate(st.total <= 0);
            if (st.total > 0) bar.setProgress((int) Math.min(1000, st.done * 1000 / st.total));
            line.addView(bar, new LinearLayout.LayoutParams(0, -2, 1));
            Kit.add(foot, line, 0);
            Kit.text(foot, st.phase.name().charAt(0) + st.phase.name().substring(1).toLowerCase(java.util.Locale.ROOT)
                    + (st.detail.isEmpty() ? "" : ": " + st.detail), 13, soft, 4);
        } else {
            if (st.phase == LinuxInstaller.Phase.FAILED)
                Kit.text(foot, "Install failed: " + st.error + ". Check your connection and try again.", 14,
                        getColor(R.color.error), 0);
            TextView install = Kit.button(foot, "Install distro", true, 8, v -> {
                LinuxInstaller.startDownloadAndInstall(this);
                show(Screen.PICK);
                poll();
            });
            install.setEnabled(expanded);
            install.setAlpha(expanded ? 1 : 0.5f);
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

    private EditText field(LinearLayout parent, String hint, int type, String value) {
        EditText e = new EditText(this);
        e.setHint(hint);
        e.setInputType(type);
        e.setText(value);
        e.setSingleLine(true);
        e.setMinHeight(dp(52));
        e.setPadding(dp(16), 0, dp(16), 0);
        e.setTextColor(ThemePrefs.textPrimary(this));
        e.setHintTextColor(ThemePrefs.textSecondary(this));
        e.setBackground(Kit.shape(this, ThemePrefs.card(this), 14, ThemePrefs.line(this)));
        Kit.add(parent, e, 12);
        return e;
    }

    private void user(LinearLayout body, LinearLayout foot) {
        Kit.text(body, "Add user", 28, ThemePrefs.textPrimary(this), 24);
        EditText name = field(body, "Username", InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS,
                linux().getString("user", ""));
        EditText pass = field(body, "Password", InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD, "");
        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        Kit.button(bar, "Continue as root", false, 0, v -> {
            saveUser("", "");
            show(Screen.CONFIG);
        });
        bar.addView(new View(this), new LinearLayout.LayoutParams(0, 1, 1));
        Kit.button(bar, "\u2192", true, 0, v -> {
            String u = name.getText().toString().trim(), p = pass.getText().toString();
            if (!u.matches("[a-z_][a-z0-9_-]{0,31}") || u.equals("root"))
                name.setError("Start with a small letter; use a-z, 0-9, - or _. Not \"root\".");
            else if (p.isEmpty()) pass.setError("Enter a password");
            else if (saveUser(u, p)) show(Screen.CONFIG);
            else pass.setError("Could not save. Free some storage and try again.");
        }).setContentDescription("Next");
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

    private void choice(LinearLayout card, String label, String value, String[] options, java.util.function.IntConsumer picked) {
        TextView row = Kit.text(card, label + "\n" + value, 16, ThemePrefs.textPrimary(this), 8);
        row.setMinHeight(dp(56));
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(12), dp(6), dp(12), dp(6));
        Kit.press(row, ThemePrefs.card(this), 12, v -> Dialogs.builder(this).setTitle(label)
                .setItems(options, (d, i) -> {
                    picked.accept(i);
                    show(Screen.CONFIG);
                }).show());
    }

    private void config(LinearLayout body, LinearLayout foot) {
        int text = ThemePrefs.textPrimary(this);
        Kit.text(body, "Configuration", 28, text, 24);
        EditText machine = field(body, "Machine name", InputType.TYPE_CLASS_TEXT, machineName());
        machine.addTextChangedListener(watch(s -> linux().edit().putString("machine", s).apply()));
        LinuxDesktop.Resolution[] all = LinuxDesktop.Resolution.values();
        String[] labels = new String[all.length];
        for (int i = 0; i < all.length; i++) labels[i] = all[i].label;
        choice(body, "Resolution", LinuxDesktop.resolution(this).label, labels,
                i -> LinuxDesktop.setResolution(this, all[i]));
        int[] caps = {0, 30, 45};
        int cap = linux().getInt("fps_cap", 0);
        choice(body, "FPS cap", cap == 0 ? "None" : cap + " FPS", new String[] {"None", "30 FPS", "45 FPS"},
                i -> linux().edit().putInt("fps_cap", caps[i]).apply());
        choice(body, "Mouse mode", LinuxDesktop.trackpad(this) ? "Trackpad" : "Touchscreen",
                new String[] {"Trackpad", "Touchscreen"},
                i -> linux().edit().putBoolean("trackpad", i == 0).apply());
        Switch zink = new Switch(this);
        zink.setText("Zink / Vulkan\nUses software drawing if no Vulkan driver is installed");
        zink.setTextColor(text);
        zink.setMinHeight(dp(64));
        zink.setPadding(dp(12), 0, dp(12), 0);
        zink.setChecked(LinuxDesktop.useVulkanZink(this));
        zink.setOnCheckedChangeListener((v, on) -> LinuxDesktop.setVulkanZink(this, on));
        Kit.add(body, zink, 8);
        if (!editing) {
            LinuxDesktop.setVulkanZink(this, zink.isChecked());
            linux().edit().putBoolean("trackpad", LinuxDesktop.trackpad(this)).apply();
        }
        Kit.button(foot, editing ? "Save" : "Finish setup  \u2192", true, 0, v -> {
            editing = false;
            Setup.markDone(this);
            show(Screen.HOME);
        });
        if (!editing) Kit.text(foot, "The first start downloads " + LinuxDesktop.environment(this).label
                + ". Stay online.", 13, ThemePrefs.textSecondary(this), 8);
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
        int text = ThemePrefs.textPrimary(this), soft = ThemePrefs.textSecondary(this);
        String user = linux().getString("user", "");
        Kit.text(body, search ? "Search" : "Hi, " + (user.isEmpty() ? "root" : user), 30, text, 16);
        if (Setup.phantom(this) == Setup.Phantom.ON)
            Kit.button(body, "Android may stop your desktop. Fix this", false, 12,
                    v -> startActivity(new Intent(this, SetupActivity.class)));
        LinearLayout list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        Kit.add(body, list, 4);
        machine(list, "");
        if (search) {
            EditText q = field(foot, "Search machines", InputType.TYPE_CLASS_TEXT, "");
            q.addTextChangedListener(watch(s -> machine(list, s)));
        }
        LinearLayout nav = new LinearLayout(this);
        nav.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout pill = new LinearLayout(this);
        pill.setPadding(dp(4), dp(4), dp(4), dp(4));
        pill.setBackground(Kit.shape(this, ThemePrefs.card(this), 30, 0));
        Kit.button(pill, "\u2302 Home", !search, 0, v -> show(Screen.HOME)).setSelected(!search);
        Kit.button(pill, "\u2315 Search", search, 0, v -> show(Screen.SEARCH)).setSelected(search);
        nav.addView(pill);
        nav.addView(new View(this), new LinearLayout.LayoutParams(0, 1, 1));
        Kit.button(nav, "\u2699", false, 0, v -> startActivity(new Intent(this, SettingsActivity.class)))
                .setContentDescription("Settings");
        Kit.add(foot, nav, 12);
    }

    private void machine(LinearLayout list, String query) {
        list.removeAllViews();
        String haystack = (machineName() + " arch linux " + LinuxDesktop.environment(this).label).toLowerCase(java.util.Locale.ROOT);
        if (!haystack.contains(query.toLowerCase(java.util.Locale.ROOT))) {
            Kit.text(list, "No machine matches. Try its name, \"arch\" or the desktop.", 15,
                    ThemePrefs.textSecondary(this), 16);
            return;
        }
        LinearLayout card = new LinearLayout(this);
        card.setPadding(dp(16), dp(16), dp(16), dp(16));
        card.setBackground(Kit.shape(this, ThemePrefs.card(this), 24, 0));
        Kit.add(list, card, 12);
        LinearLayout left = new LinearLayout(this);
        left.setOrientation(LinearLayout.VERTICAL);
        card.addView(left, new LinearLayout.LayoutParams(0, -2, 1));
        Kit.text(left, machineName(), 20, ThemePrefs.textPrimary(this), 0);
        Kit.text(left, "Arch Linux ARM, " + LinuxDesktop.environment(this).label, 13, ThemePrefs.textSecondary(this), 2);
        Kit.button(left, "\u25B6 Start", true, 12, v -> {
            Distro.ARCH.remember(this);
            startActivity(new Intent(this, MainActivity.class));
        });
        Kit.button(left, "Config", false, 8, v -> {
            editing = true;
            show(Screen.CONFIG);
        });
        FrameLayout preview = new FrameLayout(this);
        preview.setBackground(Kit.shape(this, ThemePrefs.bg(this), 16, ThemePrefs.line(this)));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, -1, 1);
        p.leftMargin = dp(12);
        card.addView(preview, p);
        Bitmap frame = lastFrame();
        if (frame != null) {
            ImageView image = new ImageView(this);
            image.setImageBitmap(frame);
            image.setContentDescription("The desktop as last seen");
            image.setPadding(dp(4), dp(4), dp(4), dp(4));
            preview.addView(image, new FrameLayout.LayoutParams(-1, -1));
        } else {
            preview.addView(Kit.mark(this, "Arch", 56, ThemePrefs.accent(this)),
                    new FrameLayout.LayoutParams(dp(56), dp(56), Gravity.CENTER));
        }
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
