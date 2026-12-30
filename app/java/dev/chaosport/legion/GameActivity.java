package dev.chaosport.legion;

import android.app.Activity;
import android.graphics.Color;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.hardware.input.InputManager;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.TextView;

/** Runs the game itself, in its own process because the game can only be started once per process. */
public final class GameActivity extends Activity implements SurfaceHolder.Callback, TouchPad.Listener {
    static { System.loadLibrary("chaoslegion"); }

    private native void start(String dataDir, String saveDir);
    private static native void window(Surface surface);
    private static native void sound(boolean on);
    private static native void video(int height, int fps, int shape);
    private static native void quit();
    private static native void touchButtons(boolean on); // the game moves its life bar and map out of their way
    private static native int frames();
    private static native void pad(int buttons, int lx, int ly, int rx, int ry);

    private final Pad pad = new Pad();
    private final Handler handler = new Handler(Looper.getMainLooper());
    TouchPad touch;
    private TextView fps;
    private int lastFrames;
    private long lastTime;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        MainActivity.fillScreen(this);
        String data = getIntent().getStringExtra("data"), save = getIntent().getStringExtra("save");
        if (data == null || save == null) { finish(); return; }
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        SurfaceView v = new SurfaceView(this);
        v.getHolder().addCallback(this);
        touch = new TouchPad(this, this);
        FrameLayout all = new FrameLayout(this);
        all.addView(v);
        all.addView(touch);
        fps = new TextView(this);
        fps.setTextColor(Color.WHITE);
        fps.setTextSize(13);
        fps.setShadowLayer(4, 0, 0, Color.BLACK); // readable on any picture
        float dp = getResources().getDisplayMetrics().density;
        fps.setPadding(Math.round(48 * dp), Math.round(12 * dp), 0, 0); // clear of rounded screen corners, above L2, left of the life bar
        all.addView(fps, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT)); // top left
        setContentView(all);
        video(getIntent().getIntExtra("height", 0), getIntent().getIntExtra("fps", 60), getIntent().getIntExtra("shape", 0));
        Testing.before(getIntent());
        start(data, save);
        inputs = (InputManager) getSystemService(INPUT_SERVICE);
        inputs.registerInputDeviceListener(pads, handler);
        if (padConnected()) showTouch(false);
        Testing.after(this, getIntent(), handler);
    }

    /** With a controller connected the touch buttons go away; they come back when it leaves, or when the screen is touched. */
    private InputManager inputs;
    private final InputManager.InputDeviceListener pads = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int id) { if (isPad(InputDevice.getDevice(id))) { MainActivity.log("controller connected"); showTouch(false); } }
        @Override public void onInputDeviceRemoved(int id) {
            if (padConnected() || touch.getVisibility() == View.VISIBLE) return;
            MainActivity.log("no controller any more");
            pad.clear(); // nothing stays pressed
            changed();
            showTouch(true);
        }
        @Override public void onInputDeviceChanged(int id) {}
    };

    private void showTouch(boolean on) {
        touch.setVisibility(on ? View.VISIBLE : View.GONE);
        touchButtons(on);
    }

    private static boolean isPad(InputDevice d) {
        return d != null && !d.isVirtual() && d.hasKeys(KeyEvent.KEYCODE_BUTTON_A)[0] && d.getMotionRange(MotionEvent.AXIS_X, InputDevice.SOURCE_JOYSTICK) != null;
    }

    private static boolean padConnected() {
        for (int id : InputDevice.getDeviceIds()) if (isPad(InputDevice.getDevice(id))) return true;
        return false;
    }

    /** Shows how many pictures the game finished in the last second. */
    private final Runnable count = new Runnable() {
        @Override public void run() {
            int n = frames();
            long now = SystemClock.elapsedRealtime();
            if (lastTime != 0) fps.setText(Math.round((n - lastFrames) * 1000f / Math.max(1, now - lastTime)) + " FPS" + Testing.label());
            lastFrames = n;
            lastTime = now;
            handler.postDelayed(this, 1000);
        }
    };

    @Override public void changed() {
        pad(pad.buttons() | touch.buttons | Testing.buttons, touch.lx != 128 ? touch.lx : pad.lx, touch.ly != 128 ? touch.ly : pad.ly,
                touch.rx != 128 ? touch.rx : pad.rx, touch.ry != 128 ? touch.ry : pad.ry);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (!pad.key(e)) return super.dispatchKeyEvent(e);
        showTouch(false); // back as soon as the screen is touched
        changed();
        return true;
    }

    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        if (touch != null && touch.getVisibility() != View.VISIBLE) showTouch(true);
        return super.dispatchTouchEvent(e);
    }

    @Override public boolean onGenericMotionEvent(MotionEvent e) {
        if (!pad.motion(e)) return super.onGenericMotionEvent(e);
        if (pad.buttons() != 0 || pad.lx != 128 || pad.ly != 128 || pad.rx != 128 || pad.ry != 128) showTouch(false);
        changed();
        return true;
    }

    @Override public void surfaceCreated(SurfaceHolder h) {}
    @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int height) { window(h.getSurface()); }
    @Override public void surfaceDestroyed(SurfaceHolder h) { window(null); }

    @Override protected void onPause() { super.onPause(); sound(false); handler.removeCallbacks(count); if (touch != null) { pad.clear(); changed(); } }
    @Override protected void onResume() { super.onResume(); sound(true); lastTime = 0; if (fps != null) count.run(); }

    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    @Override protected void onDestroy() {
        super.onDestroy();
        handler.removeCallbacksAndMessages(null);
        if (inputs != null) inputs.unregisterInputDeviceListener(pads);
        if (touch != null) quit(); // ended() then closes the process
    }

    /** Called from the game thread once the game has finished. */
    @SuppressWarnings("unused")
    private void ended() {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                finish();
                handler.postDelayed(new Runnable() { @Override public void run() { android.os.Process.killProcess(android.os.Process.myPid()); } }, 300);
            }
        });
    }
}
