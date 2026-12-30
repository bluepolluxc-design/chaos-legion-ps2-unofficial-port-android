package dev.chaosport.legion;

import android.app.Activity;
import android.graphics.Color;
import android.opengl.GLSurfaceView;
import android.os.Bundle;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FilenameFilter;
import java.util.Arrays;
import java.util.Locale;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/** Shows converted stages. One finger turns, two fingers move and zoom. */
public final class StageActivity extends Activity implements GLSurfaceView.Renderer {
    private static native void glCreated();
    private static native void glSize(int w, int h);
    private static native String glLoad(String path);
    private static native void glInput(float turnX, float turnY, float moveX, float moveY, float zoom);
    private static native void glDraw();

    private GLSurfaceView surface;
    private TextView label;
    private File[] files = new File[0];
    private int index;
    private volatile String wanted;
    private String info = "";                 // render thread
    private long second, frames, worst, last; // render thread
    private float px, py, spread;
    private int fingers;
    private volatile int tour;
    private int seen;
    private final Runnable next = new Runnable() {
        @Override public void run() {
            if (++seen >= files.length) { MainActivity.log("tour finished: " + seen + " stages"); tour = 0; return; }
            choose(1);
        }
    };

    static File[] list(File dir) {
        File[] f = dir.listFiles(new FilenameFilter() {
            @Override public boolean accept(File d, String n) { return n.toUpperCase(Locale.ROOT).matches("ST\\d\\d\\.PAC"); }
        });
        if (f == null) return new File[0];
        Arrays.sort(f);
        return f;
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        String dir = getIntent().getStringExtra("dir");
        if (dir != null) files = list(new File(dir));
        if (files.length == 0) { finish(); return; }
        if (saved != null) index = Math.min(saved.getInt("index"), files.length - 1);
        surface = new GLSurfaceView(this);
        surface.setEGLContextClientVersion(3);
        surface.setEGLConfigChooser(8, 8, 8, 0, 24, 0);
        surface.setPreserveEGLContextOnPause(true);
        surface.setRenderer(this);
        surface.setOnTouchListener(new View.OnTouchListener() {
            @Override public boolean onTouch(View v, MotionEvent e) { touch(e); return true; }
        });
        label = new TextView(this);
        label.setTextColor(Color.WHITE);
        label.setShadowLayer(4, 0, 0, Color.BLACK);
        label.setPadding(24, 0, 24, 0);
        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.addView(step("Previous", -1));
        bar.addView(step("Next", 1));
        bar.addView(label);
        FrameLayout all = new FrameLayout(this);
        all.addView(surface);
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(-1, -2, Gravity.TOP);
        all.addView(bar, p);
        bar.setFitsSystemWindows(true);
        setContentView(all);
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        tour = getIntent().getIntExtra("tour", 0);
        choose(0);
    }

    private Button step(String name, final int by) {
        Button b = new Button(this);
        b.setText(name);
        b.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { choose(by); }
        });
        return b;
    }

    private void choose(int by) {
        index = (index + by + files.length) % files.length;
        label.setText(files[index].getName());
        wanted = files[index].getAbsolutePath();
    }

    @Override protected void onSaveInstanceState(Bundle out) { super.onSaveInstanceState(out); out.putInt("index", index); }
    @Override protected void onPause() { super.onPause(); if (surface != null) surface.onPause(); if (label != null) label.removeCallbacks(next); }
    @Override protected void onResume() { super.onResume(); if (surface != null) surface.onResume(); }

    private void touch(MotionEvent e) {
        int act = e.getActionMasked();
        boolean up = act == MotionEvent.ACTION_POINTER_UP;
        int n = 0;
        float x = 0, y = 0;
        for (int i = 0; i < e.getPointerCount(); i++) if (!(up && i == e.getActionIndex())) { x += e.getX(i); y += e.getY(i); n++; }
        if (n == 0) return;
        x /= n;
        y /= n;
        float s = 0;
        for (int i = 0; i < e.getPointerCount(); i++) if (!(up && i == e.getActionIndex())) s += (float) Math.hypot(e.getX(i) - x, e.getY(i) - y) / n;
        if (act == MotionEvent.ACTION_MOVE && n == fingers) {
            float h = Math.max(1, surface.getHeight());
            final float dx = (x - px) / h, dy = (y - py) / h;
            final float zoom = n > 1 && spread > 10 && s > 10 ? s / spread : 1;
            final boolean turn = n == 1;
            surface.queueEvent(new Runnable() {
                @Override public void run() { glInput(turn ? dx : 0, turn ? dy : 0, turn ? 0 : dx, turn ? 0 : dy, zoom); }
            });
        }
        fingers = n;
        px = x;
        py = y;
        spread = s;
    }

    @Override public void onSurfaceCreated(GL10 gl, EGLConfig config) {
        glCreated();
        loaded = null;
    }

    private String loaded; // render thread

    @Override public void onSurfaceChanged(GL10 gl, int w, int h) { glSize(w, h); }

    @Override public void onDrawFrame(GL10 gl) {
        String w = wanted;
        if (w != null && !w.equals(loaded)) {
            info = new File(w).getName() + "  " + glLoad(w);
            loaded = w;
            second = 0;
            MainActivity.log("stage " + info);
            say(info);
            if (tour > 0) runOnUiThread(new Runnable() { @Override public void run() { label.removeCallbacks(next); label.postDelayed(next, tour * 1000L); } });
        }
        glDraw();
        long now = System.nanoTime();
        if (second == 0) { second = now; frames = 0; worst = 0; }
        else { frames++; worst = Math.max(worst, now - last); }
        last = now;
        if (now - second >= 1000000000L) {
            if (tour > 0) MainActivity.log("fps " + info + " " + Math.round(frames * 1e9 / (now - second)) + " slowest " + worst / 1000000 + " ms");
            say(info + "  " + Math.round(frames * 1e9 / (now - second)) + " fps, slowest frame " + worst / 1000000 + " ms");
            second = now;
            frames = 0;
            worst = 0;
        }
    }

    private void say(final String s) {
        runOnUiThread(new Runnable() { @Override public void run() { label.setText(s); } });
    }
}
