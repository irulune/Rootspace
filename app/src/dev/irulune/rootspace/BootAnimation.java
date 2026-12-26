// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;

/** What the panel shows while the system is not there yet: a prompt with a blinking cursor. */
final class BootAnimation {
    /** Seconds after which the picture has faded in; from then on only the cursor blinks. */
    static final float INTRO = 0.5f;
    /** The picture's width and how far it reaches above and below the origin. */
    static final float WIDTH = 232, TOP = -150, BOTTOM = 74;

    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path chevron = new Path();

    BootAnimation() {
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeCap(Paint.Cap.ROUND);
        stroke.setStrokeJoin(Paint.Join.ROUND);
        stroke.setStrokeWidth(22);
        chevron.moveTo(-90, -90);
        chevron.lineTo(-30, -38);
        chevron.lineTo(-90, 14);
    }

    /** Draws the picture at `t` seconds, its origin at (cx, cy), `unit` pixels to a unit. */
    void draw(Canvas c, float cx, float cy, float unit, float t) {
        int alpha = (int) (255 * Math.max(0, Math.min(1, t / INTRO)));
        c.save();
        c.translate(cx, cy);
        c.scale(unit, unit);
        stroke.setColor(0xFF3DDC84);
        stroke.setAlpha(alpha);
        c.drawPath(chevron, stroke);
        if (t < INTRO || (t - INTRO) % 1f < 0.5f) {
            stroke.setColor(0xFFF5F5F7);
            stroke.setAlpha(alpha);
            c.drawLine(0, 14, 90, 14, stroke);
        }
        c.restore();
    }
}
