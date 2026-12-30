package dev.chaosport.legion;

import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

/** Gamepad state, with button bits in PlayStation 2 order. */
final class Pad {
    static final int SELECT = 0x0001, L3 = 0x0002, R3 = 0x0004, START = 0x0008, UP = 0x0010, RIGHT = 0x0020, DOWN = 0x0040, LEFT = 0x0080,
            L2 = 0x0100, R2 = 0x0200, L1 = 0x0400, R1 = 0x0800, TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000;
    private int keys, axes;
    int lx = 128, ly = 128, rx = 128, ry = 128;

    int buttons() { return keys | axes; }

    void clear() { keys = axes = 0; lx = ly = rx = ry = 128; }

    // Android key code, button
    private static final int[][] CODES = {
        {KeyEvent.KEYCODE_BUTTON_SELECT, SELECT},
        {KeyEvent.KEYCODE_BUTTON_THUMBL, L3},
        {KeyEvent.KEYCODE_BUTTON_THUMBR, R3},
        {KeyEvent.KEYCODE_BUTTON_START, START},
        {KeyEvent.KEYCODE_DPAD_UP, UP},
        {KeyEvent.KEYCODE_DPAD_RIGHT, RIGHT},
        {KeyEvent.KEYCODE_DPAD_DOWN, DOWN},
        {KeyEvent.KEYCODE_DPAD_LEFT, LEFT},
        {KeyEvent.KEYCODE_BUTTON_L2, L2},
        {KeyEvent.KEYCODE_BUTTON_R2, R2},
        {KeyEvent.KEYCODE_BUTTON_L1, L1},
        {KeyEvent.KEYCODE_BUTTON_R1, R1},
        {KeyEvent.KEYCODE_BUTTON_Y, TRIANGLE},
        {KeyEvent.KEYCODE_BUTTON_B, CIRCLE},
        {KeyEvent.KEYCODE_BUTTON_A, CROSS},
        {KeyEvent.KEYCODE_BUTTON_X, SQUARE},
    };

    private static int bit(int code) {
        for (int[] c : CODES) if (c[0] == code) return c[1];
        return 0;
    }

    static int code(int bit) {
        for (int[] c : CODES) if (c[1] == bit) return c[0];
        return KeyEvent.KEYCODE_UNKNOWN;
    }

    /** True when the event was a pad button. */
    boolean key(KeyEvent e) {
        int b = bit(e.getKeyCode());
        if (b == 0) return false;
        if (e.getAction() == KeyEvent.ACTION_DOWN) keys |= b;
        else if (e.getAction() == KeyEvent.ACTION_UP) keys &= ~b;
        return true;
    }

    private static int axis(MotionEvent e, int a) {
        float v = e.getAxisValue(a);
        return Math.abs(v) < 0.12f ? 128 : Math.max(0, Math.min(255, Math.round(127.5f + v * 127.5f)));
    }

    /** True when the event came from sticks, a hat or analogue triggers. */
    boolean motion(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK)) return false;
        lx = axis(e, MotionEvent.AXIS_X);
        ly = axis(e, MotionEvent.AXIS_Y);
        rx = axis(e, MotionEvent.AXIS_Z);
        ry = axis(e, MotionEvent.AXIS_RZ);
        float hx = e.getAxisValue(MotionEvent.AXIS_HAT_X), hy = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        axes = (hy < -0.5f ? UP : 0) | (hx > 0.5f ? RIGHT : 0) | (hy > 0.5f ? DOWN : 0) | (hx < -0.5f ? LEFT : 0)
                | (Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE)) > 0.4f ? L2 : 0)
                | (Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS)) > 0.4f ? R2 : 0);
        return true;
    }
}
