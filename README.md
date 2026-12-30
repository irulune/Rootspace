# Rootspace

Run **Arch Linux ARM** desktops natively on Android — **no root** and **no CPU emulation**.

A fork of [tiann/iDroid](https://github.com/tiann/iDroid) focused on fast native Linux desktops, GPU-accelerated frame presentation, HiDPI scaling, touch gestures, and clean Android integration.

> **Status:** **Xfce 4** on Arch Linux ARM is tested and recommended. **KDE Plasma** and **Sway** are untested. **Hyprland** does not work yet (see [Known issues](KNOWN-ISSUES.md)).

---

## Features

- **Native ARM64 Linux (PRoot + seccomp)** — Downloads the official Arch Linux ARM rootfs directly in-app and runs native `aarch64` binaries without root or QEMU.
- **Direct GPU presentation (`EGL14` + `GLES20`)** — Uploads only dirty row bands via `glTexSubImage2D` straight onto the Android `Surface`, with automatic `Canvas` fallback when needed.
- **Fused NEON display bridge** — Single-pass `arm64` NEON diff, snapshot, and `BGRX → RGBA8888` conversion with `futex`-backed frame wakeups and a 3 ms coalesce pass to prevent mid-paint tearing.
- **Live window, panel, icon & text scaling** — Slider (`100%`–`200%` + Auto) in **Settings → Display** updating Xft DPI, GTK `WindowScalingFactor`, cursor size, Xfce panel size, Chromium flags, and Firefox `user.js`.
- **Multi-touch gestures** — 1-finger move/tap/double-tap-drag/long-press-drag, 2-finger natural scroll (swipe down = scroll up), 2-finger tap right-click, and 3-finger tap middle-click.
- **Two-way native clipboard** — Atomic UTF-8 text sync (`Android ↔ Linux`, 256 KB cap, SHA-256 loop prevention) supporting `xclip`, `xsel`, and `wl-clipboard`.
- **Android storage mount** — Bind-mounts shared storage into the guest at `/mnt/android` (with `/a` symlink and an **Android (A:)** GTK 3 bookmark).
- **Audio relay (PulseAudio + ALSA)** — Streams 48 kHz stereo `s16le` PCM over `/run/rootspace/audio.fifo` → `audio.sock` → Android `AudioTrack`.
- **Live boot console** — Optional `--console-raw` mode showing stripped, color-badged live boot logs (`[  OK  ]`, `[ WARN ]`, `[ FAIL ]`, `[ INFO ]`) with elapsed clock.
- **Power controls & Sleep** — Working `poweroff`, `reboot`, `shutdown`, and `SIGSTOP`/`SIGCONT` sleep overlay.

---

## Architecture

```text
Android Host (Java + NDK)                      Arch Linux ARM Guest (PRoot)
─────────────────────────                      ────────────────────────────
PanelView (EGL14/GLES20)  ◄── panel.sock ──┐
AudioLink (AudioTrack)    ◄── audio.sock ──┤
LinuxClipboard            ◄── clipboard/ ──┼── /run/rootspace (bind mount)
LinuxScale (live slider)  ── scale.pending─┤
AndroidStorageMount       ── /mnt/android ─┤
                                           ▼
liblinuxdisplay.so  ◄── fb0.raw (futex) ◄── rootspace-linux-bridge (fused NEON)
liblinuxdisplay.so  ── input.sock ────────► libX11 + libXtst (X11 injection)
audio-relay.c       ◄── audio.fifo ◄──────── PulseAudio (module-pipe-sink)
                                                    ▲
                                              Xvfb :0 + Xfce 4
```

---

## Controls & Gestures

| Gesture / Action | Result |
| --- | --- |
| **1-finger move / tap** | Move cursor / Left click |
| **1-finger double-tap & drag** | Left drag (also long-press & drag in Trackpad mode) |
| **2-finger swipe** | Smooth natural scroll (vertical & horizontal) |
| **2-finger tap** | Right click |
| **3-finger tap** | Middle click |
| **Bottom-right icon button** | Power, Keyboard dock, Reset input, Device info, Sleep |

---

## Settings

Open **Settings** from the keyboard dock or launcher shortcut:

- **Settings → Display** — **Linux display scale** slider (`100%`–`200%` + Auto) and brightness. Scales Xfce windows, panel, icons, cursor, and text **instantly** (avoid Xfce's own *Display → Scale* box — Xvfb resets it to `0`). Restart open apps/browser to rescale them.
- **Settings → Device** — Desktop environment, Display resolution, FPS cap, Zink/Vulkan, and Live boot console (**apply on next boot**), plus **Instant controls**: GPU screen presentation, Mouse mode, and Natural 2-finger scroll (**apply immediately**).

---

## Android Storage Notes

- Android mounts shared storage with `noexec`; invoke scripts via an interpreter (e.g. `sh /mnt/android/script.sh`) or copy binaries into the Linux rootfs.
- On Android 11+ (API 30+), scoped storage restricts access to other apps' `Android/data` and `Android/obb` directories even with All Files Access granted.

---

## Building

Requires the Android SDK/NDK and a Linux build host:

```sh
scripts/build-linux.sh   # Builds libproot, liblinuxdisplay, liblinuxbridge
scripts/build-apk.sh     # Builds and signs the Rootspace APK
```

See [`linux/README.md`](linux/README.md) for Linux guest runtime details, [`KNOWN-ISSUES.md`](KNOWN-ISSUES.md) for current limitations, and [`AGENTS.md`](AGENTS.md) for contributor guidelines.

---

## License & Credits

Fork of [tiann/iDroid](https://github.com/tiann/iDroid). Licensed under the terms in [LICENSE](LICENSE) (`GPL-3.0-or-later`).
