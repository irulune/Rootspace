#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

# Puts the speaker's driver (guest/audio, built by scripts/build-audio.sh) where the phone's
# audio server looks for drivers that are not Apple's: /Library/Audio/Plug-Ins/HAL in the
# root on the device (ROOTSPACE_TARGET as for scripts/device.sh). Without it iOS has no audio
# device and plays into nothing.
set -e
cd "$(dirname "$0")/.."
. scripts/device.sh
B=build/guest-audio/RootspaceAudio.driver
if [ ! -f "$B/RootspaceAudio" ]; then
  echo "no sound: scripts/build-audio.sh has not run" >&2
  exit 0
fi
H="$D/root/Library/Audio/Plug-Ins/HAL/RootspaceAudio.driver"
dsh "mkdir -p '$H'"
dpush "$B/RootspaceAudio" "$H/RootspaceAudio"
dpush "$B/Info.plist" "$H/Info.plist"
