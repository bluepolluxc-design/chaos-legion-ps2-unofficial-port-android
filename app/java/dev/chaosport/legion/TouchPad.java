package dev.chaosport.legion;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.util.SparseIntArray;
import android.view.MotionEvent;
import android.view.View;

/** On-screen controls: move on the left, buttons on the right, drag anywhere else on the right half to turn the camera. */
final class TouchPad extends View {
    interface Listener { void changed(); }

    int buttons, lx = 128, ly = 128, rx = 128, ry = 128;

    private static final int STICK = -1, CAMERA = -2;
    // name, bit, centre x and y measured from the nearer side edge and the bottom in units of a tenth of the height, radius
    private static final Object[][] KEYS = {
        {"\u25B3", Pad.TRIANGLE, 2.4f, 4.6f, .72f, true}, {"\u25CB", Pad.CIRCLE, 1.0f, 3.2f, .72f, true},
        {"\u2715", Pad.CROSS, 2.4f, 1.8f, .72f, true}, {"\u25A1", Pad.SQUARE, 3.8f, 3.2f, .72f, true},
        {"R1", Pad.R1, 1.2f, 7.0f, .62f, true}, {"R2", Pad.R2, 1.2f, 8.6f, .62f, true},
        {"L1", Pad.L1, 1.2f, 7.0f, .62f, false}, {"L2", Pad.L2, 1.2f, 8.6f, .62f, false},
        {"SELECT", Pad.SELECT, 1.2f, 5.4f, .56f, false}, {"START", Pad.START, 1.2f, 5.4f, .56f, true}, // beside the picture on wide screens
        {"\u25B2", Pad.UP, 6.4f, 2.9f, .5f, false}, {"\u25BC", Pad.DOWN, 6.4f, 0.9f, .5f, false},
        {"\u25C0", Pad.LEFT, 5.4f, 1.9f, .5f, false}, {"\u25B6", Pad.RIGHT, 7.4f, 1.9f, .5f, false},
    };
    private static final float SX = 2.4f, SY = 3.0f, SR = 1.7f;

    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG), shade = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG), fill = new Paint(Paint.ANTI_ALIAS_FLAG), back = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final SparseIntArray held = new SparseIntArray(); // finger -> key index, STICK or CAMERA
    private float knobX, knobY, camX, camY;
    private final Listener listener;

    TouchPad(Context c, Listener l) {
        super(c);
        listener = l;
        line.setStyle(Paint.Style.STROKE);
        line.setColor(Color.argb(170, 255, 255, 255));
        shade.setStyle(Paint.Style.STROKE);
        shade.setColor(Color.argb(110, 0, 0, 0));
        text.setShadowLayer(5, 0, 0, Color.BLACK);
        back.setColor(Color.argb(80, 0, 0, 0));
        fill.setColor(Color.argb(90, 255, 255, 255));
        text.setColor(Color.argb(220, 255, 255, 255));
        text.setTextAlign(Paint.Align.CENTER);
    }

    private float unit() { return getHeight() / 10f; }
    private float x(Object[] k) { return (Boolean) k[5] ? getWidth() - (Float) k[2] * unit() : (Float) k[2] * unit(); }
    private float y(Object[] k) { return getHeight() - (Float) k[3] * unit(); }

    /** Where a button is on the screen, for hands-free tests. */
    float[] centre(int bit) {
        int[] at = new int[2];
        getLocationInWindow(at);
        for (Object[] k : KEYS) if ((Integer) k[1] == bit) return new float[] {at[0] + x(k), at[1] + y(k)};
        return null;
    }

    private int hit(float px, float py) {
        int best = CAMERA;
        float near = 1.5f; // a little larger than drawn
        for (int i = 0; i < KEYS.length; i++) {
            float d = (float) Math.hypot(px - x(KEYS[i]), py - y(KEYS[i])) / ((Float) KEYS[i][4] * unit());
            if (d < near) { near = d; best = i; }
        }
        if (best == CAMERA && px < getWidth() * 0.45f) return STICK;
        return best;
    }

    private static int stick(float v) { return Math.max(0, Math.min(255, Math.round(128 + v * 127))); }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int act = e.getActionMasked(), at = e.getActionIndex(), id = e.getPointerId(at);
        if (act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_POINTER_DOWN) {
            int h = hit(e.getX(at), e.getY(at));
            if (h < 0 && held.indexOfValue(h) >= 0) return true; // one finger per stick
            held.put(id, h);
            if (h == CAMERA) { camX = e.getX(at); camY = e.getY(at); }
        } else if (act == MotionEvent.ACTION_UP || act == MotionEvent.ACTION_CANCEL) held.clear();
        else if (act == MotionEvent.ACTION_POINTER_UP) held.delete(id);
        buttons = 0;
        lx = ly = rx = ry = 128;
        knobX = knobY = 0;
        for (int i = 0; i < e.getPointerCount(); i++) {
            int n = held.indexOfKey(e.getPointerId(i));
            if (n < 0) continue;
            int h = held.valueAt(n);
            float px = e.getX(i), py = e.getY(i);
            if (h == STICK || h == CAMERA) {
                float r = (h == STICK ? SR : 1.6f) * unit();
                float dx = (px - (h == STICK ? SX * unit() : camX)) / r, dy = (py - (h == STICK ? getHeight() - SY * unit() : camY)) / r;
                float len = Math.max(1, (float) Math.hypot(dx, dy));
                dx /= len;
                dy /= len;
                if (h == STICK) { lx = stick(dx); ly = stick(dy); knobX = dx; knobY = dy; }
                else { rx = stick(dx); ry = stick(dy); }
            } else {
                int now = hit(px, py); // sliding between buttons works
                if (now >= 0) h = now;
                held.put(e.getPointerId(i), h);
                buttons |= (Integer) KEYS[h][1];
            }
        }
        listener.changed();
        invalidate();
        return true;
    }

    /** A dark ring under the white one keeps the controls visible on bright pictures. */
    private void ring(Canvas c, float x, float y, float r) {
        c.drawCircle(x, y, r, shade);
        c.drawCircle(x, y, r, line);
    }

    @Override protected void onDraw(Canvas c) {
        float u = unit();
        line.setStrokeWidth(Math.max(2, u / 28));
        shade.setStrokeWidth(3 * line.getStrokeWidth());
        float sx = SX * u, sy = getHeight() - SY * u;
        ring(c, sx, sy, SR * u);
        c.drawCircle(sx + knobX * SR * u * .6f, sy + knobY * SR * u * .6f, .7f * u, fill);
        for (Object[] k : KEYS) {
            float r = (Float) k[4] * u, kx = x(k), ky = y(k);
            c.drawCircle(kx, ky, r, back);
            if ((buttons & (Integer) k[1]) != 0) c.drawCircle(kx, ky, r, fill);
            ring(c, kx, ky, r);
            text.setTextSize(((String) k[0]).length() > 2 ? r * .45f : r * .9f);
            c.drawText((String) k[0], kx, ky - (text.ascent() + text.descent()) / 2, text);
        }
    }
}
