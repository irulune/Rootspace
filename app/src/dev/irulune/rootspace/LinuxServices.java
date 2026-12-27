// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

/** The session script's part that stands in for hardware: sound and power. */
final class LinuxServices {
    private LinuxServices() { }

    static String script() {
        return String.join("\n",
            "# Power: command line, then the desktop's buttons through a private system bus.",
            "rm -f /run/rootspace/power",
            "cat > /usr/local/bin/poweroff <<'PWR'",
            "#!/bin/sh",
            "echo poweroff > /run/rootspace/power",
            "PWR",
            "cat > /usr/local/bin/reboot <<'PWR'",
            "#!/bin/sh",
            "echo reboot > /run/rootspace/power",
            "PWR",
            "cat > /usr/local/bin/shutdown <<'PWR'",
            "#!/bin/sh",
            "for a in \"$@\"; do case \"$a\" in",
            "  -r|--reboot) exec /usr/local/bin/reboot ;;",
            "  -c|--help) exit 0 ;;",
            "esac; done",
            "exec /usr/local/bin/poweroff",
            "PWR",
            "chmod 755 /usr/local/bin/poweroff /usr/local/bin/reboot /usr/local/bin/shutdown",
            "mkdir -p /run/dbus /run/systemd/seats",
            "rm -f /run/dbus/system_bus_socket",
            "cat > /tmp/rootspace-bus.conf <<'BUS'",
            "<busconfig>",
            "  <listen>unix:path=/run/dbus/system_bus_socket</listen>",
            "  <policy context=\"default\">",
            "    <allow user=\"*\"/><allow own=\"*\"/>",
            "    <allow send_destination=\"*\"/><allow receive_sender=\"*\"/>",
            "  </policy>",
            "</busconfig>",
            "BUS",
            "export DBUS_SYSTEM_BUS_ADDRESS=unix:path=/run/dbus/system_bus_socket",
            "if dbus-daemon --config-file=/tmp/rootspace-bus.conf --fork --nopidfile; then",
            "  \"$BRIDGE\" --logind &",
            "fi",
            "# Sound: PulseAudio into the FIFO that the app's display relay reads.",
            "if ! command -v pulseaudio >/dev/null 2>&1; then",
            "  pacman -S --noconfirm --needed pulseaudio pulseaudio-alsa || echo \"sound: install failed\"",
            "fi",
            "if command -v pulseaudio >/dev/null 2>&1; then",
            "  export PULSE_SERVER=unix:/tmp/pulse-native",
            "  rm -f /tmp/pulse-native /run/rootspace/audio.fifo",
            "  pulseaudio -n --daemonize=no --exit-idle-time=-1 --use-pid-file=no --disable-shm=yes \\",
            "    -L \"module-pipe-sink sink_name=rootspace file=/run/rootspace/audio.fifo format=s16le rate=48000 channels=2 use_system_clock_for_timing=yes\" \\",
            "    -L module-suspend-on-idle \\",
            "    -L \"module-native-protocol-unix auth-anonymous=1 socket=/tmp/pulse-native\" &",
            "fi",
            "") + "\n";
    }
}
