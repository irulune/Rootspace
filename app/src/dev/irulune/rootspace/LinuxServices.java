// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import java.io.File;
import java.io.IOException;

/** The session script's part that stands in for hardware: sound and power. */
final class LinuxServices {
    private LinuxServices() { }

    /**
     * Writes static power wrappers and D-Bus system config from the Android host side
     * so boot does not fork ~10 shell commands through PRoot on every launch.
     */
    static void writeHostFiles(File root) throws IOException {
        File localBin = new File(root, "usr/local/bin");
        localBin.mkdirs();
        writeScript(new File(localBin, "poweroff"),
                "#!/bin/sh\necho poweroff > /run/rootspace/power\n");
        writeScript(new File(localBin, "reboot"),
                "#!/bin/sh\necho reboot > /run/rootspace/power\n");
        writeScript(new File(localBin, "shutdown"),
                "#!/bin/sh\n"
                + "for a in \"$@\"; do case \"$a\" in\n"
                + "  -r|--reboot) exec /usr/local/bin/reboot ;;\n"
                + "  -c|--help) exit 0 ;;\n"
                + "esac; done\n"
                + "exec /usr/local/bin/poweroff\n");

        File busDir = new File(root, "etc/rootspace");
        busDir.mkdirs();
        LinuxInstaller.writeIfChanged(new File(busDir, "bus.conf"),
                "<busconfig>\n"
                + "  <listen>unix:path=/run/dbus/system_bus_socket</listen>\n"
                + "  <policy context=\"default\">\n"
                + "    <allow user=\"*\"/><allow own=\"*\"/>\n"
                + "    <allow send_destination=\"*\"/><allow receive_sender=\"*\"/>\n"
                + "  </policy>\n"
                + "</busconfig>\n");
        File etcDir = new File(root, "etc");
        etcDir.mkdirs();
        LinuxInstaller.writeIfChanged(new File(etcDir, "asound.conf"),
                "pcm.!default { type pulse }\nctl.!default { type pulse }\n");
    }

    private static void writeScript(File file, String content) throws IOException {
        if (LinuxInstaller.writeIfChanged(file, content)) {
            LinuxInstaller.tryChmod(file.getPath(), 0755);
        }
    }

    static String script() {
        return String.join("\n",
            "# Power: private system bus + logind stand-in (static wrappers written on host).",
            "rm -f /run/rootspace/power /run/dbus/system_bus_socket",
            "mkdir -p /run/dbus /run/systemd/seats",
            "export DBUS_SYSTEM_BUS_ADDRESS=unix:path=/run/dbus/system_bus_socket",
            "if dbus-daemon --config-file=/etc/rootspace/bus.conf --fork --nopidfile; then",
            "  \"$BRIDGE\" --logind &",
            "fi",
            "# Sound: export socket immediately; start PulseAudio async with world-accessible socket and pipe sink.",
            "export PULSE_SERVER=unix:/tmp/pulse-native",
            "mkdir -p /root/.config/pulse",
            "printf 'default-server = unix:/tmp/pulse-native\\nautospawn = no\\n' > /root/.config/pulse/client.conf",
            "# Clipboard sync needs these tools; the desktop package lists do not include them.",
            "command -v xclip >/dev/null 2>&1 || pacman -S --noconfirm --needed xclip || echo \"clipboard: xclip install failed\"",
            "command -v wl-copy >/dev/null 2>&1 || pacman -S --noconfirm --needed wl-clipboard || echo \"clipboard: wl-clipboard install failed\"",
            "if ! command -v pulseaudio >/dev/null 2>&1; then",
            "  # pipewire-pulse conflicts with pulseaudio, and --noconfirm will not replace it.",
            "  pacman -Qq pipewire-pulse >/dev/null 2>&1 && pacman -Rdd --noconfirm pipewire-pulse",
            "  pacman -S --noconfirm --needed pulseaudio pulseaudio-alsa || echo \"sound: install failed\"",
            "fi",
            "# The stock default.pa loads udev detection, which Android denies and which is fatal.",
            "mkdir -p /etc/pulse",
            "cat > /etc/pulse/default.pa <<'EOF'",
            "load-module module-pipe-sink sink_name=rootspace file=/run/rootspace/audio.fifo format=s16le rate=48000 channels=2 use_system_clock_for_timing=yes",
            "load-module module-native-protocol-unix auth-anonymous=1 socket=/tmp/pulse-native auth-cookie-enabled=0",
            "set-default-sink rootspace",
            "EOF",
            "if command -v pulseaudio >/dev/null 2>&1; then",
            "  (",
            "    rm -f /tmp/pulse-native /run/rootspace/audio.fifo",
            "    mkfifo -m 0666 /run/rootspace/audio.fifo 2>/dev/null || true",
            "    pulseaudio -n --daemonize=no --exit-idle-time=-1 --use-pid-file=no --disable-shm=yes \\",
            "      -L \"module-pipe-sink sink_name=rootspace file=/run/rootspace/audio.fifo format=s16le rate=48000 channels=2 use_system_clock_for_timing=yes\" \\",
            "      -L \"module-native-protocol-unix auth-anonymous=1 socket=/tmp/pulse-native auth-cookie-enabled=0\" \\",
            "      > /run/rootspace/pulse.log 2>&1 &",
            "    _PAPID=$!",
            "    for _ in $(seq 1 40); do [ -S /tmp/pulse-native ] && break; sleep 0.1; done",
            "    if [ -S /tmp/pulse-native ]; then",
            "      chmod 0666 /tmp/pulse-native /run/rootspace/audio.fifo 2>/dev/null || true",
            "      command -v pactl >/dev/null 2>&1 && pactl set-default-sink rootspace 2>/dev/null || true",
            "    else",
            "      echo \"sound: PulseAudio did not start:\"; tail -n 20 /run/rootspace/pulse.log",
            "    fi",
            "    wait \"$_PAPID\"",
            "  ) &",
            "fi",
            "") + "\n";
    }
}
