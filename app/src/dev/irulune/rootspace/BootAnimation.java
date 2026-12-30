// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;

/**
 * Boot animation featuring the Android-shaped penguin from the Rootspace sketch:
 * drops in smoothly, squashes softly on landing, opens its eyes, waves a flipper,
 * reveals the Rootspace wordmark, and fills a clean progress bar.
 */
final class BootAnimation {
    /** Seconds the animation plays for before holding still. */
    static final float INTRO = 1.7f;
    /** Nominal bounding box used by PanelView to scale and center the character. */
    static final float WIDTH = 232, TOP = -150, BOTTOM = 90;

    private static final int BODY = 0xFF1B3548;
    private static final int WHITE = 0xFFF5F7F9;
    private static final int PUPIL = 0xFF0A141C;
    private static final int AMBER = 0xFFFFB340;
    private static final int ACCENT = 0xFF4CB4F0;
    private static final int TRACK = 0xFF1B2C3A;

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint wordPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path beak = new Path();
    private final Path torso = new Path();
    private final RectF rect = new RectF();
    private final float[] torsoRadii = {0f, 0f, 0f, 0f, 38f, 38f, 38f, 38f};

    BootAnimation() {
        beak.moveTo(-16, -24);
        beak.lineTo(0, -34);
        beak.lineTo(16, -24);
        beak.lineTo(0, -13);
        beak.close();

        rect.set(-66f, -8f, 66f, 80f);
        torso.addRoundRect(rect, torsoRadii, Path.Direction.CW);

        wordPaint.setColor(WHITE);
        wordPaint.setTextAlign(Paint.Align.CENTER);
        wordPaint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        wordPaint.setTextSize(38f);
    }

    private static float ramp(float t, float from, float to) {
        return Math.max(0f, Math.min(1f, (t - from) / (to - from)));
    }

    private static float easeOutBack(float x) {
        float c1 = 1.70158f;
        float c3 = c1 + 1f;
        float m = x - 1f;
        return 1f + c3 * m * m * m + c1 * m * m;
    }

    private void oval(Canvas c, float x, float y, float rx, float ry, int color, int alpha) {
        paint.setColor(color);
        paint.setAlpha(alpha);
        rect.set(x - rx, y - ry, x + rx, y + ry);
        c.drawOval(rect, paint);
    }

    /** Draws the Android-shaped penguin at {@code t} seconds, origin at (cx, cy). */
    void draw(Canvas c, float cx, float cy, float unit, float t) {
        int alpha = (int) (255f * ramp(t, 0f, 0.28f));
        float drop = easeOutBack(ramp(t, 0f, 0.65f));
        float squash = (float) Math.sin(Math.PI * ramp(t, 0.52f, 0.88f)) * 0.10f;
        float open = ramp(t, 0.82f, 1.12f);
        float wave = (float) Math.sin(t * 9.0) * ramp(t, 1.0f, 1.2f) * (1f - ramp(t, 1.48f, 1.7f)) * 20f;
        float word = ramp(t, 0.78f, 1.2f);
        float prog = ramp(t, 0.15f, INTRO);

        c.save();
        c.translate(cx, cy);
        c.scale(unit, unit);

        c.save();
        c.translate(0f, -96f * (1f - drop));
        c.scale(1f + squash, 1f - squash, 0f, 80f);

        // Feet.
        oval(c, -30f, 82f, 22f, 11f, AMBER, alpha);
        oval(c, 30f, 82f, 22f, 11f, AMBER, alpha);

        // Left flipper arm.
        paint.setColor(BODY);
        paint.setAlpha(alpha);
        rect.set(-96f, -6f, -74f, 54f);
        c.drawRoundRect(rect, 11f, 11f, paint);

        // Right flipper waves once landed.
        c.save();
        c.translate(85f, 4f);
        c.rotate(wave);
        rect.set(-11f, -10f, 11f, 50f);
        c.drawRoundRect(rect, 11f, 11f, paint);
        c.restore();

        // Android-shaped rounded torso (distinct gap below dome head).
        c.drawPath(torso, paint);

        // White belly.
        oval(c, 0f, 38f, 42f, 34f, WHITE, alpha);

        // Android-shaped dome head.
        rect.set(-66f, -82f, 66f, 50f);
        c.drawArc(rect, 180f, 180f, true, paint);

        // Eyes opening smoothly.
        for (int side = -1; side <= 1; side += 2) {
            oval(c, side * 24f, -44f, 13f, 3f + 11f * open, WHITE, alpha);
            oval(c, side * 22f, -42f, 5.5f, 1.5f + 5f * open, PUPIL, alpha);
        }

        // Beak.
        paint.setColor(AMBER);
        paint.setAlpha(alpha);
        c.drawPath(beak, paint);

        c.restore();

        // Wordmark and clean progress bar underneath.
        if (word > 0f) {
            wordPaint.setAlpha((int) (255f * word));
            c.drawText("Rootspace", 0f, 146f, wordPaint);
        }
        float bw = 220f, bx = -bw / 2f, by = 168f;
        rect.set(bx, by, bx + bw, by + 8f);
        paint.setColor(TRACK);
        paint.setAlpha(255);
        c.drawRoundRect(rect, 4f, 4f, paint);
        if (prog > 0f) {
            rect.set(bx, by, bx + bw * prog, by + 8f);
            paint.setColor(ACCENT);
            c.drawRoundRect(rect, 4f, 4f, paint);
        }

        c.restore();
    }
}
