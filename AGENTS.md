# AGENTS.md

Rootspace runs Arch Linux ARM desktops in an Android app with PRoot, without root or CPU
emulation. This branch is Linux only.

- `linux/`: display relay, sound relay, guest bridge ([linux/README.md](linux/README.md)).
- `app/src/dev/irulune/rootspace/Linux*.java`: install, session script, controls.
- `HomeActivity`, `Kit`, `Distro`: setup, home and search. Untested on a device: user account
  under PRoot, sleep (SIGSTOP), trackpad mode, FPS cap.
- Build: `scripts/build-linux.sh`, then `scripts/build-apk.sh`.

## Still to do

The Java app still holds Apple-guest code (Kernel, MainActivity, SettingsActivity and the
links). `Device.java` offers only Linux. Remove the dead code, checking that it compiles.

## Rules

- `SPDX-License-Identifier: GPL-3.0-or-later` on every new source file.
- Every commit has a `Signed-off-by:` trailer.
- Say which harness and model you are under "AI assistance" in the pull request.

## Performance plan

Ideas taken from [tiann/iDroid](https://github.com/tiann/iDroid), applied to the Linux runtime.
Measure with the `TIMING:` lines before and after each change.

Done:

- Leaner Xfce (no `xfce4-goodies`), Xfwm compositing off.
- Only changed rows of the frame are sent.
- Boot is timed up to the first picture.
- PRoot compiler flags do not matter: on x86-64 `-O2`, `-O3` and `-O3 -flto` timed the same.
- Eliminated host-side full-frame `memcpy` + `memcmp` + `px_sent` buffer (8–13 MB saved):
  `IlfbHeader` now publishes `dirty_y0`/`dirty_y1` (still 64 bytes), so `rootspace-linux-display.c`
  copies only the changed row band when `seq1 == last_seq + 2` (with safe full-frame fallback).
- Cross-process `FUTEX_WAIT`/`FUTEX_WAKE` on shared `hdr->seq` replaces `4 ms` polling sleeps.
- ARM64 NEON fused single-pass snapshot + BGRX→RGBA conversion (`vld1q_u8` + `vqtbl1q_u8` +
  `vorrq_u8` byte-shuffle with per-chunk skip, 4 px/insn) in `rootspace-linux-bridge.c`,
  reading live `Xvfb_screen0` once per changed row (SWAR fallback on x86).
- End-to-end partial-row Bitmap updates: `PanelLink.Listener.onFrame(..., first, rows)` +
  `DisplayLink.copyRowsNative` (`AndroidBitmap_lockPixels`, `-ljnigraphics`) avoids copying all
  8+ MB via `copyPixelsFromBuffer()` on small UI/cursor/clock updates, and `sharpPaint` skips
  bilinear filtering when frames match the screen rectangle 1:1.
- Safe `usleep` fallback inside `futex_wait_seq` so denied/unsupported `futex` never busy-spins.
- `scripts/build-apk.sh` now compiles `liblinuxdisplay.so` with `-O3 -march=armv8-a -fomit-frame-pointer`.
- Incremental dirty-rect boot splash (`draw_boot` draws background + wordmark once, re-reads log only
  when `stat()` changes).
- 4 MB `SO_RCVBUF` on `HostSocket` matching the display relay's 4 MB `SO_SNDBUF`.
- Host-side static file seeding (`LinuxServices.writeHostFiles`, `writeDesktopSeeds`), cached
  `Xvfb -crtcs` probe, single `su` call, marker-guarded `cp -rn`/`chown -R`, async delayed PulseAudio,
  XFCE-only 2 s `xfdesktop` probe, and anti-bloat env vars (`GTK_A11Y=none`, `GVFS_DISABLE_FUSE=1`,
  `GIO_USE_VFS=local`, `QT_LINUX_ACCESSIBILITY_ALWAYS_ON=0`).
- Guarded Zink against software `lvp_icd`/`swrast` (prevents OpenGL→Zink→lavapipe→CPU double emulation).
- Excluded GeoIP redirector `mirror.archlinuxarm.org` from mirror latency ranking so it cannot stall
  first-boot installs with a fast 302 redirect.

Open (needs a device):

- Fast-core startup boost: built, off by default. `touch /root/.rootspace-boost` turns it on.
  Compare the `TIMING: xfdesktop running` line over several boots with and without it, and keep
  it only if faster (iDroid: `kernel/launch_boost.h`).
- Compare Zink with software rendering; make it the default only where it is stable and faster.
- Future biggest step (inspired by Termux:X11 `Xlorie`, GameNative, and iDroid `DisplayLink`):
  replace `Xvfb -fbdir` + `PanelLink` socket copies with an `AHardwareBuffer` / `ASurfaceControl`
  direct presentation path (zero-copy GPU upload) and add a real Vulkan ICD (Turnip for Adreno,
  PanVK/Vortek for Mali).

## Notes from GameNative & Termux:X11

Read from [utkarshdalal/GameNative](https://github.com/utkarshdalal/GameNative) and
[termux/termux-x11](https://github.com/termux/termux-x11), which run PC/Linux desktops on Android.

- GameNative compiles FEX code caches ahead of time and picks graphics drivers by GPU (Turnip for
  Adreno, Vortek serving Zink via a separate server process for Mali).
- Termux:X11 (`Xlorie`) avoids `Xvfb -fbdir` file writeback entirely by presenting directly through
  `AHardwareBuffer` and supporting DRI3 for direct Mesa/Zink rendering.
- GameNative uses `AHardwareBuffer`/`ASurfaceControl` and a GPU BGRA→RGBA converter, plus core-cluster
  affinity and scoped CPU locks around hardware buffers.
- Both keep cross-process frame sync event-driven rather than polling full framebuffers every few ms.

For Rootspace:

- Open: GPU colour conversion or `AHardwareBuffer`/`DisplayLink` direct presentation to cut the
  remaining `PanelLink` socket + `copyPixelsFromBuffer` copy. Measure copy cost first.
- Open: a GPU route. The desktop package lists in `LinuxDesktop.java` install `mesa` but no
  Vulkan driver package, so the Zink switch probably finds no hardware Vulkan device (now guarded
  against accidentally picking software `lvp_icd`/lavapipe). Check with `vulkaninfo` on a device.
  Adreno could use Turnip (`vulkan-freedreno`); Mali needs something like Vortek or PanVK on kbase.

## Reverted: XDamage and the thermal frame cap

On an Infinix X6856 (MT6897), YouTube Shorts fell from 40-50 to about 20 fps (user report,
2026-12-29) with a build that had both. The cause is not confirmed; x86 tests with `Xvfb` did not
reproduce it. Do not add either back without measuring video playback on a device.
