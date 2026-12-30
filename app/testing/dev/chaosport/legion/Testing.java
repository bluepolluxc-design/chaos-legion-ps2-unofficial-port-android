package dev.chaosport.legion;

import android.content.Intent;
import android.os.Handler;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;

/**
 * Hands-free test runs, started from a PC. Only in builds for development; builds for players use app/players instead.
 *   am start -S -n dev.chaosport.legion/.MainActivity --ez convert true [--ez tour true] [--ei seconds 6]
 *   ... --ez play true [--es keys 8000:8,12000:4000] [--ei autopilot 1] [--ei mission 2] [--ei part 4]
 *   --ez keep true with a mission: really save in the menu before it (otherwise such runs never save)
 * Results go to the log under "ChaosLegion".
 */
final class Testing {
    private static native void autopilot(int mode);
    private static native void mission(int mission, int part, boolean keep);
    private static native int helper();
    private static final String[] HELPER = {"", "   test player on", "   test player waits, you play"};
    static int buttons;

    static void automate(MainActivity main, Intent i) {
        if (i.getBooleanExtra("convert", false)) {
            i.removeExtra("convert");
            if (!main.hasSource()) MainActivity.log("auto: no PS2 copy found");
            main.startConversion();
        } else if (!main.busy() && i.getBooleanExtra("tour", false)) {
            i.removeExtra("tour");
            if (!main.hasStages()) MainActivity.log("auto: no converted stages found");
            else main.showStages(Math.max(3, i.getIntExtra("seconds", 6)));
        } else if (!main.busy() && i.getBooleanExtra("play", false)) {
            main.startGame();
            i.removeExtra("play");
        }
    }

    /** Hands the test options on to the game. */
    static Intent launch(Intent from, Intent game) {
        for (String k : new String[] {"mission", "part", "fps", "height", "shape"}) if (from.hasExtra(k)) game.putExtra(k, from.getIntExtra(k, 0));
        if (from.getBooleanExtra("play", false)) game.putExtra("autopilot", from.getIntExtra("autopilot", 0)).putExtra("keys", from.getStringExtra("keys"))
                .putExtra("keep", from.getBooleanExtra("keep", false));
        return game;
    }

    static void before(Intent i) {
        autopilot(i.getIntExtra("autopilot", 0));
        mission(i.getIntExtra("mission", 0), i.getIntExtra("part", 0), i.getBooleanExtra("keep", false));
    }

    static void after(GameActivity game, Intent i, Handler handler) { script(game, handler, i.getStringExtra("keys")); }

    static String label() { return HELPER[helper()]; }

    /**
     * Hands-free tests: "8000:8,12000:t4000,16000:g4000" presses START at 8 s, touches the on-screen CROSS at 12 s
     * and presses a gamepad's CROSS at 16 s, each for a tenth of a second.
     * "20000-25000:10" holds UP from 20 s to 25 s.
     */
    private static void script(final GameActivity game, Handler handler, String s) {
        if (s == null) return;
        for (String part : s.split(",")) {
            String[] p = part.split(":");
            if (p.length != 2 || p[1].isEmpty()) continue;
            final char kind = p[1].charAt(0);
            final boolean prefixed = kind == 't' || kind == 'g';
            final int bits;
            final long at, until;
            try {
                String[] t = p[0].split("-");
                at = Long.parseLong(t[0]);
                until = t.length > 1 ? Long.parseLong(t[1]) : at + 100;
                bits = Integer.parseInt(p[1].substring(prefixed ? 1 : 0), 16);
            } catch (NumberFormatException e) { continue; }
            handler.postDelayed(new Runnable() { @Override public void run() { MainActivity.log("test key " + (prefixed ? kind + " " : "") + Integer.toHexString(bits)); press(game, kind, bits, true); } }, at);
            handler.postDelayed(new Runnable() { @Override public void run() { press(game, kind, bits, false); } }, until);
        }
    }

    private static void press(GameActivity game, char kind, int bits, boolean down) {
        if (kind == 't') {
            float[] c = game.touch.centre(bits);
            if (c == null) return;
            long now = SystemClock.uptimeMillis();
            MotionEvent e = MotionEvent.obtain(now, now, down ? MotionEvent.ACTION_DOWN : MotionEvent.ACTION_UP, c[0], c[1], 0);
            game.dispatchTouchEvent(e);
            e.recycle();
        } else if (kind == 'g') {
            game.dispatchKeyEvent(new KeyEvent(down ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP, Pad.code(bits)));
        } else {
            buttons = down ? bits : 0;
            game.changed();
        }
    }
}
