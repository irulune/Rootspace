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
