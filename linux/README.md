# Native Linux Runtime (`linux/`)

This module adds native, rootless **Arch Linux ARM** (`aarch64`) desktop environment support
(**Xfce 4**, **KDE Plasma**, **Sway**, and **Hyprland**) alongside Rootspace's existing Apple OS guests.

Because modern Android devices already run an arm64 Linux kernel, Linux user space runs with
**no CPU emulation and no root**. PRoot (with `seccomp` fast-path filtering) provides
unprivileged rootfs path virtualization, and a lightweight shared-memory display/input bridge
connects directly to Rootspace's existing `PanelLink` / `PanelView` surface.

## Components

| Path | Binary | Purpose |
| --- | --- | --- |
| `rootspace_linux_proto.h` | header | Shared binary structs for `/run/rootspace/fb0.raw` (`ILFB`) and `/run/rootspace/input.sock` (`ILIN`). |
| `display/rootspace-linux-display.c` | `liblinuxdisplay.so` | Android host daemon speaking the exact `PanelLink` (`kernel/hostlink.h`) wire protocol over `panel.sock`. Maps `<home>/run/fb0.raw` and relays touch/pointer/mouse/keyboard/wheel events to `<home>/run/input.sock`. |
| `guest/rootspace-linux-bridge.c` | `liblinuxbridge.so` | Guest-side glibc binary copied into `/usr/local/bin/rootspace-linux-bridge` inside Arch Linux ARM. Renders live `pacman`/boot output during first-run setup (`--console`), then mirrors `Xvfb`'s `-fbdir` XWD framebuffer to `/run/rootspace/fb0.raw` and injects input via `dlopen`'d `libX11.so.6` + `libXtst.so.6` (`--xvfb`). |
| `guest/font8x16.h` | header | Compact clean-room 5×7 bitmap font for the live boot and install console. |
| `scripts/build-linux.sh` | script | Builds `liblinuxdisplay.so`, `liblinuxbridge.so`, `libproot.so`, and `libprootloader.so` into `build/linux/`. |

## Desktop environments

Configured by `app/src/dev/irulune/rootspace/LinuxDesktop.java` and launched by the generated
`/usr/local/bin/rootspace-linux-session` script inside the rootfs:

- **Xfce 4 (`xfce`)**: `Xvfb` + `startxfce4`
- **KDE Plasma (`kde`)**: `Xvfb` + `startplasma-x11`
- **Sway (`sway`)**: `Xvfb` + `WLR_BACKENDS=x11 WLR_NO_HARDWARE_CURSORS=1 sway` (nested wlroots inside Xvfb so it shares the same framebuffer + XTest input bridge)
- **Hyprland (`hyprland`)**: `Xvfb` + `WLR_BACKENDS=x11 AQ_BACKEND=x11 WLR_NO_HARDWARE_CURSORS=1 AQ_NO_HARDWARE_CURSORS=1 WLR_RENDERER_ALLOW_SOFTWARE=1 Hyprland` with a lightweight default `/root/.config/hypr/hyprland.conf` (blur/shadows/animations disabled for smooth performance; `Super+Return`/`Super+Q` opens `foot`, `Super+R` opens `wofi`, `Super+C` closes window, `Super+M` exits)

## Graphics acceleration

- Software rendering (`LIBGL_ALWAYS_SOFTWARE=1`) is enabled by default for maximum compatibility across Adreno/Mali/PowerVR devices.
- Optional **Vulkan / Zink** mode can be toggled in **Settings → Linux Desktop** (passes `MESA_LOADER_DRIVER_OVERRIDE=zink` and `GALLIUM_DRIVER=zink`).

## Building

```sh
scripts/build-linux.sh
scripts/build-apk.sh
```

`scripts/build-apk.sh` automatically packages `liblinuxdisplay.so` (when the NDK is present)
and bundles `liblinuxbridge.so`, `libproot.so`, and `libprootloader.so` from `build/linux/`
when built.
