#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Two-way UTF-8 text clipboard bridge between Android and Arch Linux ARM (X11 / Wayland).
set -u

CLIP_DIR="/run/rootspace/clipboard"
A2L="$CLIP_DIR/android_to_linux.txt"
L2A="$CLIP_DIR/linux_to_android.txt"
PID_FILE="/run/rootspace/clipboard.pid"
MAX_BYTES=262144
POLL_SECS="0.75"
IDLE_TOOL_SECS="5"
TMP_ROOT="${TMPDIR:-/tmp}"
SCRATCH="$TMP_ROOT/rootspace-clip-$$.read"
STAGE="$CLIP_DIR/.linux_to_android.tmp.$$"

mkdir -p "$CLIP_DIR" "$TMP_ROOT"

# Single-instance guard so session restarts do not leave duplicate pollers.
if [ -f "$PID_FILE" ]; then
  OLD_PID=$(cat "$PID_FILE" 2>/dev/null || true)
  if [ -n "$OLD_PID" ] && [ "$OLD_PID" != "$$" ] && kill -0 "$OLD_PID" 2>/dev/null; then
    kill "$OLD_PID" 2>/dev/null || true
    sleep 0.1
  fi
fi
printf '%s\n' "$$" > "$PID_FILE"

cleanup() {
  rm -f "$SCRATCH" "$STAGE"
  if [ -f "$PID_FILE" ] && [ "$(cat "$PID_FILE" 2>/dev/null || true)" = "$$" ]; then
    rm -f "$PID_FILE"
  fi
}
trap cleanup EXIT INT TERM

hash_file() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" 2>/dev/null | awk '{print $1}'
  else
    cksum "$1" 2>/dev/null | awk '{print $1":"$2}'
  fi
}

file_sig() {
  stat -c '%i:%y|%s' "$1" 2>/dev/null || echo ""
}

file_size() {
  stat -c '%s' "$1" 2>/dev/null || wc -c < "$1" 2>/dev/null | tr -d ' '
}

find_wayland_env() {
  if [ -n "${WAYLAND_DISPLAY:-}" ]; then
    local base="${XDG_RUNTIME_DIR:-/tmp/runtime-0}"
    if [ -S "$base/$WAYLAND_DISPLAY" ]; then
      WL_RUNTIME="$base"
      WL_DISPLAY="$WAYLAND_DISPLAY"
      return 0
    fi
  fi
  local dir sock
  for dir in "${XDG_RUNTIME_DIR:-/tmp/runtime-0}" /tmp/runtime-user /tmp/runtime-0; do
    [ -d "$dir" ] || continue
    for sock in "$dir"/wayland-[0-9]*; do
      [ -S "$sock" ] || continue
      WL_RUNTIME="$dir"
      WL_DISPLAY="${sock##*/}"
      return 0
    done
  done
  return 1
}

run_with_timeout() {
  if command -v timeout >/dev/null 2>&1; then
    timeout 1 "$@"
  else
    "$@"
  fi
}

BACKEND=""
PREV_BACKEND=""
WL_RUNTIME=""
WL_DISPLAY=""

detect_backend() {
  BACKEND=""
  if find_wayland_env && command -v wl-copy >/dev/null 2>&1 && command -v wl-paste >/dev/null 2>&1; then
    BACKEND="wayland"
    return 0
  fi
  if [ -n "${DISPLAY:-}" ]; then
    if command -v xclip >/dev/null 2>&1; then
      BACKEND="xclip"
      return 0
    fi
    if command -v xsel >/dev/null 2>&1; then
      BACKEND="xsel"
      return 0
    fi
  fi
  return 1
}

write_guest_clip() {
  local src="$1"
  case "$BACKEND" in
    wayland)
      XDG_RUNTIME_DIR="$WL_RUNTIME" WAYLAND_DISPLAY="$WL_DISPLAY" \
        wl-copy < "$src" >/dev/null 2>&1
      ;;
    xclip)
      xclip -selection clipboard -in < "$src" >/dev/null 2>&1
      ;;
    xsel)
      xsel --clipboard --input < "$src" >/dev/null 2>&1
      ;;
    *)
      return 1
      ;;
  esac
}

read_guest_clip() {
  local dst="$1"
  : > "$dst"
  case "$BACKEND" in
    wayland)
      XDG_RUNTIME_DIR="$WL_RUNTIME" WAYLAND_DISPLAY="$WL_DISPLAY" \
        run_with_timeout wl-paste --no-newline --type text > "$dst" 2>/dev/null
      ;;
    xclip)
      run_with_timeout xclip -selection clipboard -out > "$dst" 2>/dev/null
      ;;
    xsel)
      run_with_timeout xsel --clipboard --output > "$dst" 2>/dev/null
      ;;
    *)
      return 1
      ;;
  esac
}

LAST_HASH=""
LAST_A2L_SIG=""

# Seed from existing L2A so restarting the helper does not re-broadcast stale text.
if [ -f "$L2A" ]; then
  _sz=$(file_size "$L2A")
  if [ -n "$_sz" ] && [ "$_sz" -gt 0 ] && [ "$_sz" -le "$MAX_BYTES" ]; then
    LAST_HASH=$(hash_file "$L2A")
  fi
fi

while :; do
  if ! detect_backend; then
    sleep "$IDLE_TOOL_SECS"
    continue
  fi

  if [ "$BACKEND" != "$PREV_BACKEND" ]; then
    PREV_BACKEND="$BACKEND"
    LAST_A2L_SIG=""
  fi

  # 1) Android -> Linux
  if [ -f "$A2L" ]; then
    SIG=$(file_sig "$A2L")
    if [ -n "$SIG" ] && [ "$SIG" != "$LAST_A2L_SIG" ]; then
      SZ=$(file_size "$A2L")
      if [ -n "$SZ" ] && [ "$SZ" -gt 0 ] && [ "$SZ" -le "$MAX_BYTES" ]; then
        H=$(hash_file "$A2L")
        if [ -n "$H" ] && [ "$H" != "$LAST_HASH" ]; then
          if write_guest_clip "$A2L"; then
            LAST_HASH="$H"
            LAST_A2L_SIG="$SIG"
          fi
        else
          LAST_A2L_SIG="$SIG"
        fi
      else
        LAST_A2L_SIG="$SIG"
      fi
    fi
  fi

  # 2) Linux -> Android
  if read_guest_clip "$SCRATCH"; then
    SZ=$(file_size "$SCRATCH")
    if [ -n "$SZ" ] && [ "$SZ" -gt 0 ] && [ "$SZ" -le "$MAX_BYTES" ]; then
      H=$(hash_file "$SCRATCH")
      if [ -n "$H" ] && [ "$H" != "$LAST_HASH" ]; then
        cp -f "$SCRATCH" "$STAGE" && mv -f "$STAGE" "$L2A"
        LAST_HASH="$H"
      fi
    fi
  fi

  # 3) Live window/icon/panel/DPI scale apply (zero extra daemon)
  if [ -f /run/rootspace/scale.pending ]; then
    _DPI=$(cat /run/rootspace/scale.pending 2>/dev/null | tr -cd '0-9')
    rm -f /run/rootspace/scale.pending
    if [ -n "$_DPI" ] && [ "$_DPI" -ge 96 ] && [ "$_DPI" -le 192 ]; then
      _WS=1
      [ "$_DPI" -ge 144 ] && _WS=2
      _CS=$(( (24 * _DPI + 48) / 96 ))
      _PS=$(( (26 * _DPI + 48) / 96 ))
      command -v xrdb >/dev/null 2>&1 && [ -f /root/.Xresources ] && xrdb -merge /root/.Xresources >/dev/null 2>&1 || true
      if command -v xfconf-query >/dev/null 2>&1; then
        xfconf-query -c xsettings -p /Xft/DPI -n -t int -s "$_DPI" >/dev/null 2>&1 || true
        xfconf-query -c xsettings -p /Gdk/WindowScalingFactor -n -t int -s "$_WS" >/dev/null 2>&1 || true
        xfconf-query -c xsettings -p /Gtk/CursorThemeSize -n -t int -s "$_CS" >/dev/null 2>&1 || true
        xfconf-query -c xfce4-panel -p /panels/panel-1/size -n -t int -s "$_PS" >/dev/null 2>&1 || true
      fi
    fi
  fi

  sleep "$POLL_SECS"
done
