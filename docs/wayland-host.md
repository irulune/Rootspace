# Wayland host: replacing Xvfb

`Xvfb -fbdir` draws into one file with no frame boundary, so changing the transport after
`fb0.raw` cannot remove its tearing. A Wayland compositor gets whole frames: a client's
`wl_surface.commit` says when a buffer is complete.

## Stages

1. `linux/guest/rootspace-wlhost.c`: a small compositor in the guest (`wl_shm`, `xdg-shell`,
   input) that publishes to the existing `fb0.raw`. No `/dev/dri`, no Java or NDK changes.
2. Start desktops on it behind an opt-in marker: Sway nested, Xfce through rootful `Xwayland`.
3. Drive frame callbacks from Android's vsync instead of a timer.
4. Move the compositor to the Android side and accept GPU buffers (`AHardwareBuffer`).

## Hyprland is still blocked

Read from the sources on 2026-12-30 (Aquamarine `590a73b`, Hyprland `5e21432`), not run:

- Aquamarine's only allocator is GBM on a DRM file descriptor. The headless backend has none,
  and `CBackend::start` fails with "no allocator available".
- Its Wayland backend takes the parent's `zwp_linux_dmabuf_v1` main device and resolves it with
  `drmGetDeviceFromDevId`, which needs a real DRM device.
- Hyprland's renderer creates EGL from a GBM device or an EGL DRM device.

So a Wayland host, even with a Vulkan driver in the guest, is not enough. Hyprland also needs
a patched Aquamarine and renderer (an allocator without DRM), which means maintaining a fork.

## GPU drivers

Turnip is for Adreno only. MediaTek and other Mali devices (for example the MT6897 in the
Infinix X6856) need a different route, such as Vortek or PanVK. Probe the device before choosing.
