#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

DATA="${ROOTSPACE_DATA:-/data}"
DEVICE="${ROOTSPACE_DEVICE:-iPhone14,7}"
FW_DIR="$DATA/firmware"
ROOT_DIR="$DATA/root"
PANEL_PORT="${ROOTSPACE_PANEL_PORT:-27042}"
WEB_PORT="${ROOTSPACE_WEB_PORT:-8080}"
REFRESH="${ROOTSPACE_REFRESH:-60}"

mkdir -p "$FW_DIR"

if [ ! -f "$ROOT_DIR/.system-volume" ] || [ ! -f "$ROOT_DIR/private/var/.data-volume" ]; then
  echo "[rootspace] rootfs not initialized in $ROOT_DIR (device=$DEVICE)"
  LOCAL_IPSW="$(find "$FW_DIR" -maxdepth 1 -name '*.ipsw' | head -n 1 || true)"
  KEEP_FLAG=()
  if [ "${ROOTSPACE_KEEP_FIRMWARE:-0}" = "1" ]; then
    KEEP_FLAG=(-keep)
  fi
  if [ -n "$LOCAL_IPSW" ]; then
    echo "[rootspace] installing from local IPSW: $LOCAL_IPSW"
    fwprep install -local-ipsw -firmware "$FW_DIR" -root "$ROOT_DIR" -ikernel /usr/local/bin/ikernel -device "$DEVICE" "${KEEP_FLAG[@]}" < "$LOCAL_IPSW"
  else
    python3 /opt/rootspace/docker/fetch-firmware.py --device "$DEVICE" --out "$FW_DIR"
    echo "[rootspace] preparing iOS rootfs with fwprep install..."
    fwprep install -firmware "$FW_DIR" -root "$ROOT_DIR" -ikernel /usr/local/bin/ikernel -device "$DEVICE" "${KEEP_FLAG[@]}"
  fi
fi

# Install optional guest components if mounted under /opt/rootspace/guest
REFRESH_JOBS=0
if [ -f /opt/rootspace/guest/rootspace-dns ]; then
  mkdir -p "$ROOT_DIR/usr/libexec"
  cp -f /opt/rootspace/guest/rootspace-dns "$ROOT_DIR/usr/libexec/rootspace-dns"
  chmod 755 "$ROOT_DIR/usr/libexec/rootspace-dns"
  REFRESH_JOBS=1
fi

if [ -f /opt/rootspace/guest/rootspace-installd ]; then
  mkdir -p "$ROOT_DIR/usr/libexec"
  cp -f /opt/rootspace/guest/rootspace-installd "$ROOT_DIR/usr/libexec/rootspace-installd"
  chmod 755 "$ROOT_DIR/usr/libexec/rootspace-installd"
  REFRESH_JOBS=1
fi

if [ -f /opt/rootspace/guest/RootspaceAudio.driver/RootspaceAudio ] && [ -f /opt/rootspace/guest/RootspaceAudio.driver/Info.plist ]; then
  HAL_DIR="$ROOT_DIR/Library/Audio/Plug-Ins/HAL/RootspaceAudio.driver"
  mkdir -p "$HAL_DIR"
  cp -f /opt/rootspace/guest/RootspaceAudio.driver/RootspaceAudio "$HAL_DIR/RootspaceAudio"
  cp -f /opt/rootspace/guest/RootspaceAudio.driver/Info.plist "$HAL_DIR/Info.plist"
  chmod 755 "$HAL_DIR/RootspaceAudio"
  chmod 644 "$HAL_DIR/Info.plist"
fi

if [ "$REFRESH_JOBS" = "1" ]; then
  fwprep job -root "$ROOT_DIR" >/dev/null || true
fi

if [ "$WEB_PORT" != "0" ]; then
  python3 /opt/rootspace/docker/web-panel.py \
    --panel-host 127.0.0.1 \
    --panel-port "$PANEL_PORT" \
    --listen-host 0.0.0.0 \
    --listen-port "$WEB_PORT" &
fi

if [ "$#" -gt 0 ]; then
  exec ikernel --root "$ROOT_DIR" --panel-port "$PANEL_PORT" --refresh "$REFRESH" "$@"
fi

# shellcheck disable=SC2086
exec ikernel --root "$ROOT_DIR" --panel-port "$PANEL_PORT" --refresh "$REFRESH" ${ROOTSPACE_ARGS:-} /sbin/launchd
