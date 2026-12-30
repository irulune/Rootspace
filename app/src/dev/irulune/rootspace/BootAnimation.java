// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;

/**
 * Rootspace 2.0 orbital aurora boot animation drawn directly on the panel Canvas.
 * Keeps zero per-frame allocations for smooth 60/120 fps playback while PanelView waits.
 */
final class BootAnimation {
    /** Seconds the intro sequence moves for; from then on it gently breathes. */
    static final float INTRO = 1.9f;
    /** Nominal bounding box used by PanelView to scale and center the emblem. */
    static final float WIDTH = 232, TOP = -150, BOTTOM = 90;

    private static final int ACCENT = 0xFF38BDF8;
    private static final int ACCENT2 = 0xFF34D399;
    private static final int RIM_GLOW = 0xAA38BDF8;
    private static final int BODY_TOP = 0xFF2B4C66;
    private static final int BODY_BOT = 0xFF0E1D2B;
    private static final int AMBER = 0xFFFFB340;
    private static final int WHITE = 0xFFF4F7FB;
    private static final int PUPIL = 0xFF07111A;

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ringPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint dashPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint strokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint wordPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path body = new Path();
    private final Path beak = new Path();
    private final Path chevron = new Path();
    private final RectF ovalRect = new RectF();
    private final RectF arcRect = new RectF(-175, -195, 175, 155);
    private final RectF outerArcRect = new RectF(-206, -226, 206, 186);

    private final Shader haloShader = new RadialGradient(
            0, -20, 290,
            new int[] {0x5538BDF8, 0x2234D399, 0x00070B11},
            new float[] {0f, 0.45f, 1f},
            Shader.TileMode.CLAMP);
    private final Shader arcShader = new LinearGradient(
            -175, -195, 175, 155,
            new int[] {ACCENT, ACCENT2},
            null,
            Shader.TileMode.CLAMP);
    private final Shader bodyShader = new LinearGradient(
            0, -140, 0, 80,
            new int[] {BODY_TOP, BODY_BOT},
            null,
            Shader.TileMode.CLAMP);

    BootAnimation() {
        body.moveTo(0, -140);
        body.cubicTo(-62, -140, -82, -90, -82, -30);
        body.cubicTo(-82, 0, -104, 20, -104, 40);
        body.cubicTo(-104, 72, -52, 80, 0, 80);
        body.cubicTo(52, 80, 104, 72, 104, 40);
        body.cubicTo(104, 20, 82, 0, 82, -30);
        body.cubicTo(82, -90, 62, -140, 0, -140);

        beak.moveTo(-25, -48);
        beak.lineTo(0, -63);
        beak.lineTo(25, -48);
        beak.lineTo(0, -31);
        beak.close();

        chevron.moveTo(-26, 8);
        chevron.lineTo(-2, 30);
        chevron.lineTo(-26, 52);
        chevron.moveTo(8, 52);
        chevron.lineTo(30, 52);

        ringPaint.setStyle(Paint.Style.STROKE);
        ringPaint.setStrokeCap(Paint.Cap.ROUND);
        ringPaint.setStrokeWidth(7f);

        dashPaint.setStyle(Paint.Style.STROKE);
        dashPaint.setStrokeWidth(3.5f);
        dashPaint.setPathEffect(new DashPathEffect(new float[] {14f, 22f}, 0f));

        strokePaint.setStyle(Paint.Style.STROKE);
        strokePaint.setStrokeCap(Paint.Cap.ROUND);
        strokePaint.setStrokeJoin(Paint.Join.ROUND);

        wordPaint.setColor(WHITE);
        wordPaint.setTextAlign(Paint.Align.CENTER);
        wordPaint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        wordPaint.setTextSize(38f);
        wordPaint.setLetterSpacing(0.32f);
    }

    private static float ramp(float t, float from, float to) {
        return Math.max(0f, Math.min(1f, (t - from) / (to - from)));
    }

    private static float easeOutCubic(float x) {
        float inv = 1f - x;
        return 1f - inv * inv * inv;
    }

    private static float easeOutBack(float x) {
        float c1 = 1.70158f;
        float c3 = c1 + 1f;
        float m = x - 1f;
        return 1f + c3 * m * m * m + c1 * m * m;
    }

    private void oval(Canvas c, float x, float y, float rx, float ry, int color, int alpha) {
        paint.setShader(null);
        paint.setColor(color);
        paint.setAlpha(alpha);
        ovalRect.set(x - rx, y - ry, x + rx, y + ry);
        c.drawOval(ovalRect, paint);
    }

    /** Draws the orbital aurora boot emblem at {@code t} seconds, origin at (cx, cy). */
    void draw(Canvas c, float cx, float cy, float unit, float t) {
        float bloom = easeOutCubic(ramp(t, 0f, 0.72f));
        float arcP = easeOutCubic(ramp(t, 0.08f, 0.95f));
        float alphaF = ramp(t, 0.1f, 0.45f);
        int alpha = (int) (255 * alphaF);
        float drop = easeOutBack(ramp(t, 0.12f, 0.76f));
        float squash = (float) Math.sin(Math.PI * ramp(t, 0.6f, 0.98f)) * 0.11f;
        float eyes = easeOutCubic(ramp(t, 0.9f, 1.28f));
        float badge = easeOutCubic(ramp(t, 1.0f, 1.48f));
        float word = easeOutCubic(ramp(t, 1.1f, 1.65f));
        float sonar = ramp(t, 0.6f, 1.55f);

        c.save();
        c.translate(cx, cy);
        c.scale(unit, unit);

        // 1. Aurora radial glow behind emblem.
        paint.setShader(haloShader);
        paint.setAlpha((int) (235 * bloom));
        c.drawCircle(0, -20, 290 * (0.65f + 0.35f * bloom), paint);
        paint.setShader(null);

        // 2. Sonar pulse ring when emblem lands.
        if (sonar > 0f && sonar < 1f) {
            strokePaint.setColor(ACCENT);
            strokePaint.setStrokeWidth(5f);
            strokePaint.setAlpha((int) (145 * (1f - sonar)));
            c.drawCircle(0, -20, 120f + sonar * 185f, strokePaint);
        }

        // 3. Faint orbital track + gradient sweeping arc.
        ringPaint.setShader(null);
        ringPaint.setColor(0x14FFFFFF);
        c.drawArc(arcRect, 0f, 360f, false, ringPaint);
        ringPaint.setShader(arcShader);
        ringPaint.setAlpha((int) (255 * bloom));
        float spin = t * 52f;
        c.drawArc(arcRect, -90f + spin, 250f * arcP, false, ringPaint);

        // 4. Outer dashed counter-rotating orbit.
        c.save();
        c.rotate(-t * 24f);
        dashPaint.setColor(ACCENT);
        dashPaint.setAlpha((int) (110 * bloom));
        c.drawArc(outerArcRect, 0f, 360f, false, dashPaint);
        c.restore();

        // 5. Stylized Rootspace Penguin with rim stroke and chest terminal chevron.
        c.save();
        c.translate(0, -90f * (1f - drop));
        c.scale(1f + squash, 1f - squash, 0f, 80f);

        oval(c, -48, 76, 34, 13, AMBER, alpha);
        oval(c, 48, 76, 34, 13, AMBER, alpha);

        paint.setShader(bodyShader);
        paint.setAlpha(alpha);
        c.drawPath(body, paint);
        paint.setShader(null);

        strokePaint.setColor(RIM_GLOW);
        strokePaint.setStrokeWidth(4.5f);
        strokePaint.setAlpha((int) (alpha * 0.85f));
        c.drawPath(body, strokePaint);

        oval(c, 0, 18, 56, 60, WHITE, alpha);

        if (badge > 0f) {
            strokePaint.setColor(ACCENT);
            strokePaint.setStrokeWidth(8f);
            strokePaint.setAlpha((int) (alpha * badge));
            c.drawPath(chevron, strokePaint);
        }

        for (int side = -1; side <= 1; side += 2) {
            oval(c, side * 30, -84, 19, 2 + 22 * eyes, WHITE, alpha);
            oval(c, side * 26, -82, 8, 1 + 9 * eyes, PUPIL, alpha);
            if (eyes > 0.45f) {
                oval(c, side * 22, -87, 3.8f * eyes, 3.8f * eyes, ACCENT, alpha);
            }
        }

        paint.setColor(AMBER);
        paint.setAlpha(alpha);
        c.drawPath(beak, paint);
        c.restore();

        // 6. Wide-tracked wordmark and glowing progress rail inside the splash footprint.
        if (word > 0f) {
            wordPaint.setAlpha((int) (255 * word));
            c.drawText("ROOTSPACE", 0f, 148f + (1f - word) * 18f, wordPaint);

            float rw = 240f, rx = -rw / 2f, ry = 172f;
            ovalRect.set(rx, ry, rx + rw, ry + 8f);
            paint.setColor(0x22FFFFFF);
            paint.setAlpha((int) (220 * word));
            c.drawRoundRect(ovalRect, 4f, 4f, paint);

            float fillW = rw * easeOutCubic(ramp(t, 1.15f, INTRO));
            if (fillW > 8f) {
                ovalRect.set(rx, ry, rx + fillW, ry + 8f);
                paint.setShader(arcShader);
                paint.setAlpha((int) (255 * word));
                c.drawRoundRect(ovalRect, 4f, 4f, paint);
                paint.setShader(null);
            }
        }

        c.restore();
    }
}
