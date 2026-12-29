// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;

/** What the panel shows while the system starts: a penguin drops in, lands and opens its eyes. */
final class BootAnimation {
    /** Seconds the picture moves for; from then on it holds still. */
    static final float INTRO = 1.4f;
    /** The picture's width and how far it reaches above and below the origin. */
    static final float WIDTH = 232, TOP = -150, BOTTOM = 90;

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path body = new Path(), beak = new Path();

    BootAnimation() {
        body.moveTo(0, -140);
        body.cubicTo(-62, -140, -82, -90, -82, -30);
        body.cubicTo(-82, 0, -104, 20, -104, 40);
        body.cubicTo(-104, 72, -52, 80, 0, 80);
        body.cubicTo(52, 80, 104, 72, 104, 40);
        body.cubicTo(104, 20, 82, 0, 82, -30);
        body.cubicTo(82, -90, 62, -140, 0, -140);
        beak.moveTo(-26, -48);
        beak.lineTo(0, -64);
        beak.lineTo(26, -48);
        beak.lineTo(0, -30);
        beak.close();
    }

    private static float ramp(float t, float from, float to) {
        return Math.max(0, Math.min(1, (t - from) / (to - from)));
    }

    private void oval(Canvas c, float x, float y, float rx, float ry, int color, int alpha) {
        paint.setColor(color);
        paint.setAlpha(alpha);
        c.drawOval(x - rx, y - ry, x + rx, y + ry, paint);
    }

    /** Draws the picture at `t` seconds, its origin at (cx, cy), `unit` pixels to a unit. */
    void draw(Canvas c, float cx, float cy, float unit, float t) {
        int alpha = (int) (255 * ramp(t, 0, 0.3f));
        float fall = 1 - ramp(t, 0, 0.55f);
        float squash = (float) Math.sin(Math.PI * ramp(t, 0.55f, 0.95f)) * 0.12f;
        float open = ramp(t, 1.05f, 1.3f);
        c.save();
        c.translate(cx, cy);
        c.scale(unit, unit);
        c.translate(0, -90 * fall * fall);
        c.scale(1 + squash, 1 - squash, 0, 80);
        oval(c, -48, 76, 34, 13, 0xFFFFB340, alpha);
        oval(c, 48, 76, 34, 13, 0xFFFFB340, alpha);
        paint.setColor(0xFF2B5670);
        paint.setAlpha(alpha);
        c.drawPath(body, paint);
        oval(c, 0, 18, 56, 60, 0xFFF5F5F7, alpha);
        for (int side = -1; side <= 1; side += 2) {
            oval(c, side * 30, -84, 19, 2 + 22 * open, 0xFFF5F5F7, alpha);
            oval(c, side * 26, -82, 8, 1 + 9 * open, 0xFF0A141C, alpha);
        }
        paint.setColor(0xFFFFB340);
        paint.setAlpha(alpha);
        c.drawPath(beak, paint);
        c.restore();
    }
}
