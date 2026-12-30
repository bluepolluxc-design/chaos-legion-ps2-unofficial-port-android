package dev.chaosport.legion;

import android.content.Intent;
import android.os.Handler;

/** Builds for players have no test player and take no test options: every method here does nothing. */
final class Testing {
    static final int buttons = 0;
    static void automate(MainActivity main, Intent i) {}
    static Intent launch(Intent from, Intent game) { return game; }
    static void before(Intent i) {}
    static void after(GameActivity game, Intent i, Handler handler) {}
    static String label() { return ""; }
}
