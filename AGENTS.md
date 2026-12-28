# AGENTS.md

Rootspace runs Arch Linux ARM desktops in an Android app with PRoot, without root or CPU
emulation. This branch is Linux only.

- `linux/`: display relay, sound relay, guest bridge ([linux/README.md](linux/README.md)).
- `app/src/dev/irulune/rootspace/Linux*.java`: install, session script, controls.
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
- XDamage: an idle screen is compared twice a second instead of 20 times. On x86-64 with
  `Xvfb`, idle bridge CPU went from 1.40% to 0.30%. Not tried on a device.
- PRoot compiler flags do not matter. On x86-64 with gcc, a process and file heavy script took
  2.44 s under PRoot with `-O2`, `-O3` or `-O3 -flto` (0.57 s without PRoot). The build uses `-O3`;
  do not spend time on LTO. Not measured with the NDK on arm64.

Open (needs a device):

- Check that the cursor and the screen update normally with XDamage.
- Fast-core startup boost: built, off by default. `touch /root/.rootspace-boost` turns it on.
  Compare the `TIMING: xfdesktop running` line over several boots with and without it, and keep
  it only if faster (iDroid: `kernel/launch_boost.h`).
- Compare Zink with software rendering; make it the default only where it is stable and faster.
