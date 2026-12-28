// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.content.Context;
import android.os.Build;
import android.os.PowerManager;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * Lowers the rate at which the guest bridge mirrors the screen while the phone is hot. The rate
 * goes through a file in the run directory, which the bridge reads once a second.
 */
final class LinuxThermal {
    private static final String TAG = "RootspaceLinux";
    static final String FILE = "thermal_fps";

    private static PowerManager power;
    private static Object listener;  // Object: the listener type needs API 29

    private LinuxThermal() { }

    static synchronized void start(Context c, File runDir) {
        stop();
        File file = new File(runDir, FILE);
        file.delete();
        if (Build.VERSION.SDK_INT < 29) return;
        power = c.getApplicationContext().getSystemService(PowerManager.class);
        PowerManager.OnThermalStatusChangedListener l = status -> write(file, status);
        power.addThermalStatusListener(c.getApplicationContext().getMainExecutor(), l);
        listener = l;
    }

    static synchronized void stop() {
        if (Build.VERSION.SDK_INT >= 29 && listener != null) {
            power.removeThermalStatusListener((PowerManager.OnThermalStatusChangedListener) listener);
            listener = null;
        }
    }

    private static void write(File file, int status) {
        int fps = status >= PowerManager.THERMAL_STATUS_CRITICAL ? 20
                : status >= PowerManager.THERMAL_STATUS_SEVERE ? 30 : 60;
        try {
            Files.write(file.toPath(), Integer.toString(fps).getBytes(StandardCharsets.US_ASCII));
        } catch (IOException e) {
            Log.w(TAG, "Cannot write " + file, e);
        }
    }
}
