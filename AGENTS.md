# AGENTS.md

Guidance for coding agents working in Rootspace, a fork of [tiann/iDroid](https://github.com/tiann/iDroid)
that adds Arch Linux ARM desktops. Read this file first; load the
deeper references under `docs/` and `gpu/` only when your task touches those areas.

## Project overview

Rootspace runs the user space of an unmodified iOS firmware (`iOS 27.2.1` / `24B156` for
`iPhone14,7`) natively on arm64 Android inside an ordinary app, without root or CPU
emulation:

- **`ikernel`** (`kernel/`, C++20) stands in for XNU, trapping guest `svc #0x80` via
  `seccomp` and answering BSD syscalls, Mach traps, Mach IPC/MIG, `kqueue`/`kevent`,
  pthread workqueues, and IOKit.
- **Processes & state:** each iOS process is a Linux process (`fork`); shared kernel state
  (ports, messages, process table, surfaces) lives in one shared memory arena.
- **Firmware preparation:** `tools/fwprep` (Go) unpacks the IPSW's AEA/APFS images,
  prepares the dyld shared cache, builds the IOKit registry from the device tree, and
  initializes the Data volume.
- **Hardware rendering:** Metal runs on Android Vulkan through `reims-vgpu` + `metal2vulkan`
  (`gpu/`). A device without it is not supported: CPU rendering is something the user has
  to choose ([gpu/README.md](gpu/README.md)).

## Linux runtime

- Sources: `linux/` (display and bridge), `app/src/dev/irulune/rootspace/Linux*.java` (install, session
  script, controls); build with `scripts/build-linux.sh`. Details: [linux/README.md](linux/README.md).
- The session script is generated as Java strings in `LinuxInstaller.writeSessionScript`.
- The rootfs runs under rootless PRoot: no DRM device, so pacman's sandbox is off and rendering is
  software or Zink.

## Current work: Linux boot time and performance (PR #1, branch `rebrand-rootspace`)

For the next agent or session. Update this section as you go; remove it before merging.

Goal: boot in about 30 s and a smoother desktop. Test device: Infinix X1103, MT8781 (Mali-G57),
6 GB, Android 16, no computer/adb. The user sends the ZIP from Settings (logs).

Done: logs in Settings, `bwrap` stand-in for glycin (fixed the Xfce crash), `TMPDIR=/tmp`,
Firefox content sandbox off (tabs not yet confirmed), some autostarts hidden, `TIMING:` lines,
Native resolution.

Measured 2026-12-27 at 2560x1600: user reports 3:13 boot. `xfdesktop` runs 9 s after the session
script starts, so process startup inside the script is not most of it. The display bridge exited
at once (`unsupported Xvfb XWD 0x0 bpp=0`), so what reached the screen is unclear.

Native filled only 1280x1024 of 2560x1600: Xvfb 26.1 (what Arch ships) creates its monitor at
1280x1024 before it reads `-screen`. The session now passes `-crtcs 1@WxH`. Reproduced and checked
with `xrandr` on an Xvfb 26.1.0 build; not yet confirmed on device.

2026-12-27: the 01:30 Xvfb failure was a doubled `\\n` in the session script; fixed. Added the Android
keyboard (`LinuxKeyboard.java`; non-ASCII goes on HID page 0xFF10), a new key row and palette.
Not yet tried on device.

First boot: skips docs and non-English messages (`NoExtract`) and the hwdb and catalog hooks; new
boot picture in `draw_boot`. Speed gain not measured: compare the `TIMING:` lines of a fresh install.

First boot measured 2026-12-27 (Infinix X6856, 12 GB, 1280x720, build without the changes above):
desktop command at 753 s, `xfdesktop` at 787 s, first picture at 795 s. pacman upgraded ten
`linux-firmware-*` packages and built an initramfs; both are now skipped. Not yet re-measured.

Second boot measured 2026-12-27 14:33 (same phone, 1280x720): first picture 4.1 s after boot,
`xfdesktop` at 6 s of script time. The 30 s goal is met for normal boots.

Sound and power (not built as an APK or tried on device): PulseAudio's pipe sink feeds
`linux/display/audio-relay.c`, which serves AudioLink on `audio.sock`. Shut down and restart go
through `linux/guest/rootspace-logind.c` or the `poweroff`/`reboot` wrappers
(`LinuxServices.java`) to `/run/rootspace/power`. Relay and logind tested on x86-64 Ubuntu.

Next:
1. Confirm the monitor size fix on device; get a stopwatch time at 1280x720 and the ZIP.
2. `TIMING:` lines now give ms from boot to the script start and to the first picture (first
   non-black pixel at the screen's middle). Read them in the next ZIP. The 2026-12-27 01:06 ZIP had
   `xfdesktop running after 18s` of script time.
3. `linux/display` now sends only the changed rows (`ID_ROWS`). Check smoothness on device. The app
   still uploads the whole bitmap for each update.
4. Optional, off by default: PanVK (kbase) + Zink for Mali-G57; pin a version, check source and license.

## Non-negotiable rules

- **Nothing of Apple's & license compatibility ([CONTRIBUTING.md](CONTRIBUTING.md)).**
  Never commit firmware binaries, libraries, shared cache, plists, images, device trees,
  anything extracted/decrypted/disassembled from firmware, keys/certificates, protection
  bypasses, code under a GPL-3.0-incompatible license, or code copied from Apple's APSL
  open sources (XNU, dyld, libdispatch, CF, etc.). Read Apple's open sources (e.g. under
  `work/src/`) only to understand behavior, then write clean-room code. Interface names,
  syscall/MIG numbers, and struct layouts are allowed when the file documents their origin
  (e.g. `kernel/gen/` from `tools/gen_*_names.py`).
- **License header on every new source file.** Put `SPDX-License-Identifier:` on line 1 (or
  line 2 after `#!`):
  - `GPL-3.0-or-later` everywhere by default.
  - `GPL-2.0-or-later OR LGPL-3.0-or-later` under `gpu/patches/` and `gpu/bundle/compat/`.
  - `MIT` under `tools/fwprep/aea/`.
  - `GPL-2.0-or-later` under `tools/fwprep/lzraven/`.
  - Code from another project (under a GPL-3.0-compatible license) keeps its copyright and
    license notice, and the commit states where it came from.
- **DCO sign-off.** Every commit must include a `Signed-off-by:` trailer (`git commit -s`).
- **Say which harness and model you are.** Fill in "AI assistance" in the pull request
  description, also when not using the template. Do not guess: write `unknown` for what your
  session does not tell you.
- **Match XNU and firmware behavior.** Judge changes by what the firmware actually does.
  Behavior that differs from XNU needs a clear reason. Vendor- or device-specific switches
  on product paths need evidence that a general fix is not possible.
- **Keep `tools/fwprep` as the single source of truth.** Both the Android app
  (`libfwprep.so`) and computer-side scripts run `tools/fwprep`. Put new shared-cache code
  patches in `codePatches` in `tools/fwprep/cache.go` (apply incrementally with
  `fwprep cache -patch-only DIR`).
- **GPU patches live in `gpu/patches/`,** a series per upstream source: unnumbered
  `<slug>.patch` files (one change a patch) listed in apply order in `gpu/patches/NAME/series`.
  Work in `work/src/reims-vgpu` and `work/src/metal2vulkan` on the branch `rootspace`, where each
  patch is a commit: a new change is a new commit, a change to an existing patch a `--fixup` of
  its commit squashed in (`git rebase -i --autosquash refs/rootspace/base`). Then run
  `scripts/gpu-sources.sh save` to export the patches and update `series`
  ([gpu/README.md](gpu/README.md), "The patches"). Never commit anything under `work/` or
  `build/`.
- **Android app execution model.** `app/` (`dev.irulune.rootspace`) is plain Java with no Gradle
  (`scripts/build-apk.sh`). The app itself can only execute binaries packaged as native
  libraries (`lib/arm64/lib*.so`); however, `adb shell run-as dev.irulune.rootspace` can execute
  binaries placed in `files/dev/` for fast iteration without rebuilding the APK.

## Repository map

| Path | Role |
| --- | --- |
| `kernel/` | `ikernel` (C++20 static arm64 binary): traps, BSD, Mach/IPC/MIG, VM, IOKit, IOSurface, host links; `kernel/gen/` holds generated tables |
| `app/` | Android app (`dev.irulune.rootspace`, plain Java + JNI, no Gradle): setup guide, boot, screen/display relay, touch, audio, IPA installer |
| `gpu/` | Hardware rendering: `gpu-host`, patches to `reims-vgpu`/`metal2vulkan`, iOS Metal bundle compat stubs, device records, GPU tests & perf scripts |
| `guest/` | Rootspace code running inside iOS (arm64e, iOS SDK): AirDrop to Quick Share (`guest/airdrop/`), HEVC encoder for screen mirroring (`guest/airplay/`), speaker audio and haptics plugin (`guest/audio/`), Camera2 capture provider (`guest/camera/`), mobile signal in the status bar (`guest/cellular/`), clipboard helper (`guest/clipboard/`), IPv4 DNS bridge (`guest/dns/`), GameController HID feedback plugin (`guest/gamepad/`), IPA installer daemon (`guest/installer/`), location daemon (`guest/location/`), Maps widget snapshot adapter (`guest/maps/`), Core Motion from host sensors (`guest/panel/`), IPA share sheet and Android Files provider (`guest/share/`) |
| `tools/fwprep/` | Firmware preparation tool (Go + cgo LZFSE), built for both Android and host |
| `tools/` | `panel.py` (panel/audio client), `display-relay.c`, `gen_logo.py`, `gen_*_names.py` |
| `fw/` | Firmware analysis (`isa_census.py`) |
| `scripts/` | Build, deploy, boot, test, and symbolication scripts (`device.sh` defines `ROOTSPACE_TARGET`) |
| `tests/` | `tests/guest/` (arm64e iOS self-checking tests), `tests/abi/` (programs run on both XNU and ikernel, whose records must agree) and `tests/host/` (ikernel unit tests on device) |
| `docs/` | Developer documentation (`architecture.md`, `building.md`, `development.md`, `gpu/`) |
| `linux/` | Arch Linux ARM runtime: display, guest bridge, protocol header |
| `spikes/` | Host capability probes (`p0probe.c`) and Camera2 stream smoke test (`camera/`) |
| `work/`, `build/` | Git-ignored working files (firmware, rootfs, `work/src/` reference repos) and build outputs |

## Quick commands

Target selection: `ANDROID_SERIAL` selects the device (default `emulator-5554`).
`ROOTSPACE_TARGET` selects where iOS lives (`shell` = `/data/local/tmp/rootspace`, default;
`app` = app data dir via `run-as dev.irulune.rootspace` — runs tests in `files/dev/` beside a
running app without killing it or rebuilding the APK; `local` = no device, this arm64 Linux
machine with the firmware in `work/local/root`, for `run.sh`/`test-guest.sh`/`test-host.sh`).

```sh
# Build
scripts/build.sh                    # ikernel -> build/android/ikernel
scripts/build-fwprep.sh             # fwprep -> build/{android,host}/fwprep
scripts/build-camera.sh             # Camera2 guest provider -> build/camera
scripts/build-airplay.sh            # screen mirroring encoder -> build/guest-airplay
scripts/build-audio.sh              # speaker driver -> build/guest-audio
scripts/build-gamepad.sh            # controller feedback plugin -> build/guest-gamepad
scripts/build-dns.sh                # DNS bridge for Network.framework -> build/guest-dns
scripts/build-installer.sh          # IPA installer, Maps widget, share/Files, sensors -> build/guest-installer
scripts/build-location.sh           # location daemon -> build/guest-location
scripts/build-cellular.sh           # mobile signal in the status bar -> build/guest-cellular
scripts/build-apk.sh                # Android APK -> build/apk/rootspace.apk
scripts/build-guest.sh              # tests/guest -> build/guest (needs iOS SDK)
scripts/build-linux.sh              # Linux display and bridge

# Test & debug
scripts/test-guest.sh [test...]     # self-checking guest + host tests
scripts/test-abi.sh [test...]       # ABI tests: ikernel's answers against XNU's kept records
scripts/test-abi.sh xnu|record      # on a Mac: check / rewrite those records from its XNU
ROOTSPACE_TARGET=app scripts/test-guest.sh
ROOTSPACE_TARGET=local scripts/test-guest.sh   # on arm64 Linux, no device or adb
scripts/run.sh --log missing /usr/local/bin/foundation
scripts/boot.sh [ikernel args]      # boot full iOS as shell user (scripts/boot.sh stop)
scripts/demo.sh                     # install APK & open app (scripts/demo.sh stop)
scripts/sym.sh 0x18053efd8          # symbolize guest address against work/fw shared cache
```

## Gotchas (things that cost time)

- **Toybox `grep` on Android:** `a\|b` silently matches nothing. Use `grep -E 'a|b'` (and
  `-a` on logs), or pull the file and search on macOS.
- **Dumping guest stacks:** `adb shell kill -30 PID` (host PID of a guest process) writes
  every guest thread's PC and backtrace to the log; resolve addresses with `scripts/sym.sh`.
  Note: freezes the process for several seconds.
- **Guest `stderr` and `os_log`:** only reach the log with `--log trap` for programs named
  by `--only`. Add `--guest-env OS_ACTIVITY_DT_MODE=1` to route `os_log` to `stderr`.
- **Shared arena collisions:** `scripts/run.sh` under `shell` stops any booted `shell`
  system because they share the arena. Running a standalone guest beside a booted system
  requires `--scratch DIR` (done automatically by `ROOTSPACE_TARGET=app scripts/run.sh` and
  `scripts/test-gpu.sh`).
- **Slow `/proc` scans as app user:** walking all of `/proc` takes ~8 seconds on a phone
  (every other user's entry fails individually). Filter with `ps -o pid= -u $(id -u)` first.
- **Diagnosing slow boots:** a slow boot usually means a hung or crash-looping daemon, not
  heavy work. Check which daemon is restarting and watch for watchdogs at 10, 60, 240, and
  300 seconds.
- **First boot of a fresh Data volume:** migrates 49 system apps and takes minutes; on the
  emulator it runs ~3× slower if the app window is in front (every progress-bar frame crosses
  the panel link).
- **`launchd` job cache:** this firmware's `launchd` loads jobs **only** from
  `/System/Library/xpc/launchd.plist`. Dropping a plist in `LaunchDaemons` is ignored. Use
  `fwprep job` (or inspect `scripts/test-audio.sh` for temporary one-boot test jobs).
- **Code signing:** `dyld` refuses unsigned binaries inside the root; ad hoc signing
  (`codesign -s -`) is enough.

## Read more when needed (progressive disclosure)

Load only the document that matches your current task:

| When your task involves… | Read |
| --- | --- |
| Android settings, user-facing text or translations | [docs/settings-and-translations.md](docs/settings-and-translations.md) |
| `kernel/` internals, file-by-file breakdown, app internals, panel/audio links, `fwprep` pipeline | [docs/architecture.md](docs/architecture.md) |
| Toolchains, building components, `demo.sh` staging, host-side `work/` firmware layout, `fwprep` CLI | [docs/building.md](docs/building.md) |
| `ikernel` CLI flags (`--log`, `--probe`, `--poke`, `--scratch`, etc.), `files/ikernel.args`/`.run`, `ROOTSPACE_TARGET`, `panel.py`, `prepare-data.sh`, `fwprep cache -patch-only` | [docs/development.md](docs/development.md) |
| Hardware rendering (`reims-vgpu`, `metal2vulkan`, `gpu-host`, Metal bundle), GPU build/tests/FPS benchmarks, GPU debugging | [gpu/README.md](gpu/README.md) |
| GPU root-cause analyses & driver workarounds (e.g. Adreno in-place attachment reads) | [docs/gpu/README.md](docs/gpu/README.md) |
| Known user-facing bugs, device/kernel/CPU floors, GPU compatibility status | [KNOWN-ISSUES.md](KNOWN-ISSUES.md) |
| Checking a kernel behavior against real XNU, adding an ABI test, listing a deviation | [tests/abi/README.md](tests/abi/README.md) |
| License exceptions, DCO sign-off, clean-room policy, trademark rules | [CONTRIBUTING.md](CONTRIBUTING.md), [TRADEMARKS.md](TRADEMARKS.md) |
