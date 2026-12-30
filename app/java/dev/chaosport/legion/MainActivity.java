package dev.chaosport.legion;

import android.Manifest;
import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.util.Log;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.util.ArrayList;
import java.util.List;

/** Development shell: loads the game code and reports what works on this phone. */
public final class MainActivity extends Activity {
    static { System.loadLibrary("chaoslegion"); }

    private static native String status(String dataDir, String saveDir);

    private native String convert(String source, String outDir);

    private TextView text, summary;
    private Button access, convert, view, play, details, rate, size, shape;
    private static final String[] SHAPES = {"full screen", "16:9", "4:3, as on the PS2"};
    private static final int[] HEIGHTS = {0, 1080, 720, 540, 360};
    private SharedPreferences settings;
    private File stages;
    private File source, target;
    private boolean converting;
    private String result = "";
    private String report = "";
    private final Pad pad = new Pad();
    private File best;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        fillScreen(this);
        text = new TextView(this);
        text.setTextSize(15);
        text.setTextColor(0xffe6e2da);
        text.setPadding(24, 24, 24, 24);
        text.setVisibility(View.GONE);
        summary = new TextView(this);
        summary.setTextSize(17);
        summary.setTextColor(0xfff4f1ea);
        summary.setPadding(24, 24, 24, 24);
        ScrollView scroll = new ScrollView(this);
        details = new Button(this);
        details.setText("Show details");
        details.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                boolean open = text.getVisibility() != View.VISIBLE;
                text.setVisibility(open ? View.VISIBLE : View.GONE);
                details.setText(open ? "Hide details" : "Show details");
            }
        });
        access = new Button(this);
        access.setText("Allow a ChaosLegion folder on phone storage or SD card");
        access.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { askForAccess(); }
        });
        convert = new Button(this);
        convert.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { startConversion(); }
        });
        view = new Button(this);
        view.setText("Look at the converted stages");
        view.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                showStages(0);
            }
        });
        play = new Button(this);
        play.setText("Start the game");
        play.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { startGame(); }
        });
        settings = getSharedPreferences("settings", MODE_PRIVATE);
        rate = new Button(this);
        rate.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                settings.edit().putInt("fps", settings.getInt("fps", 60) == 30 ? 60 : 30).apply();
                showSettings();
            }
        });
        size = new Button(this);
        size.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                int now = settings.getInt("height", 0), next = 0;
                for (int i = 0; i < HEIGHTS.length - 1; i++) if (HEIGHTS[i] == now) next = HEIGHTS[i + 1];
                if (next >= screenHeight()) for (int h : HEIGHTS) if (h < screenHeight() && h > 0) { next = h; break; } // a smaller screen: skip what it can't show
                if (now != 0 && next >= now) next = 0;
                settings.edit().putInt("height", next).apply();
                showSettings();
            }
        });
        shape = new Button(this);
        shape.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                settings.edit().putInt("shape", (settings.getInt("shape", 0) + 1) % SHAPES.length).apply();
                showSettings();
            }
        });
        LinearLayout choices = new LinearLayout(this);
        choices.addView(rate, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
        choices.addView(size, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
        showSettings();
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.addView(summary);
        column.addView(play);
        column.addView(choices);
        column.addView(shape);
        column.addView(convert);
        column.addView(access);
        column.addView(view);
        column.addView(details);
        column.addView(text);
        scroll.addView(column);
        // The dimmed cover picture fills the screen; the figure stands on its right, so the buttons keep to the left.
        ImageView back = new ImageView(this);
        back.setImageResource(R.drawable.start_background);
        back.setScaleType(ImageView.ScaleType.CENTER_CROP);
        LinearLayout row = new LinearLayout(this);
        row.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override public android.view.WindowInsets onApplyWindowInsets(View v, android.view.WindowInsets w) {
                int left = 0, right = 0;  // keep the buttons clear of the camera hole; the picture goes under it
                if (android.os.Build.VERSION.SDK_INT >= 28 && w.getDisplayCutout() != null) { left = w.getDisplayCutout().getSafeInsetLeft(); right = w.getDisplayCutout().getSafeInsetRight(); }
                v.setPadding(left, 0, right, 0);
                return w;
            }
        });
        row.addView(scroll, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
        row.addView(new View(this), new LinearLayout.LayoutParams(0, 1, 1));
        FrameLayout all = new FrameLayout(this);
        all.addView(back, new FrameLayout.LayoutParams(-1, -1));
        all.addView(row, new FrameLayout.LayoutParams(-1, -1));
        setContentView(all);
    }

    /** The picture gets the whole screen; a swipe brings the bars back. */
    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    /** Draw on both sides of the camera hole too, or the system leaves a black strip there. */
    static void fillScreen(android.app.Activity a) {
        if (android.os.Build.VERSION.SDK_INT < 28) return;
        android.view.WindowManager.LayoutParams p = a.getWindow().getAttributes();
        p.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        a.getWindow().setAttributes(p);
    }

    private int screenHeight() {
        android.util.DisplayMetrics m = new android.util.DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(m);
        return Math.min(m.widthPixels, m.heightPixels);
    }

    private void showSettings() {
        int h = settings.getInt("height", 0);
        rate.setText("Frame rate: " + (settings.getInt("fps", 60) == 30 ? "30 FPS (slower phones)" : "60 FPS"));
        shape.setText("Picture: " + SHAPES[settings.getInt("shape", 0)]);
        size.setText("Resolution: " + (h == 0 || h >= screenHeight() ? screenHeight() + "p (full)" : h + "p" + (h == 360 ? " (fastest)" : "")));
    }

    @Override protected void onNewIntent(Intent i) { super.onNewIntent(i); setIntent(i); }

    @Override protected void onResume() {
        super.onResume();
        refresh();
        Testing.automate(this, getIntent());
    }

    boolean busy() { return converting; }
    boolean hasSource() { return source != null; }
    boolean hasStages() { return stages != null; }

    void startGame() {
        startActivity(Testing.launch(getIntent(), new Intent(this, GameActivity.class).putExtra("data", best.getAbsolutePath())
                .putExtra("save", new File(getFilesDir(), "save").getAbsolutePath()).putExtra("fps", settings.getInt("fps", 60))
                .putExtra("height", settings.getInt("height", 0)).putExtra("shape", settings.getInt("shape", 0))));
    }

    static void log(String s) { for (String line : s.split("\n")) Log.i("ChaosLegion", line); }

    /** tour: seconds per stage when they change by themselves, 0 for buttons only. */
    void showStages(int tour) {
        if (stages != null) startActivity(new Intent(this, StageActivity.class).putExtra("dir", stages.getAbsolutePath()).putExtra("tour", tour));
    }

    private void refresh() {
        List<File> places = places();
        best = places.get(0);
        StringBuilder found = new StringBuilder("\nPlaces checked for game data:\n");
        for (File f : places) {
            int n = score(f);
            if (n > score(best)) best = f;
            found.append("  ").append(f).append(n == 0 ? ": none" : ": " + n + " of " + KEY.length + " parts").append('\n');
        }
        File saves = new File(getFilesDir(), "save");
        saves.mkdirs();
        backUpSaves(saves, new File(places.get(0), "save-backup"));
        report = status(best.getAbsolutePath(), saves.getAbsolutePath()) + "\nUsing: " + best + "\n" + found
                + "\nThis is a test version. It converts your PS2 copy, shows its stages and starts the game.\n";
        access.setVisibility(hasAccess() ? View.GONE : View.VISIBLE);
        stages = null;
        for (File f : places) if (StageActivity.list(new File(f, "BG")).length > 0) { stages = new File(f, "BG"); break; }
        view.setVisibility(stages == null || converting ? View.GONE : View.VISIBLE);
        play.setVisibility(converting || score(best) == 0 ? View.GONE : View.VISIBLE);
        if (!converting) {
            source = null;
            for (File f : places) {
                source = ps2Copy(f);
                if (source == null) continue;
                target = f.canWrite() ? f : places.get(0);
                break;
            }
            convert.setText("Convert my PS2 copy");
        }
        convert.setVisibility(source == null && !converting ? View.GONE : View.VISIBLE);
        if (source != null) report += "\nPS2 copy found: " + source + "\nConverted files go to: " + target + "\n";
        else report += "\nTo use your PS2 copy, put the .iso file, or LEGION.DAT and LEGION.IDX from it, in one of the folders above.\n";
        boolean ready = play.getVisibility() == View.VISIBLE;
        summary.setText(converting ? "Converting your PS2 copy. Please keep the app open."
                : ready ? "Your game files are ready."
                : source != null ? "PS2 copy found. Convert it once, then the game can start."
                : "Put your PS2 copy (.iso) in the ChaosLegion folder on the phone or the SD card.");
        show();
    }

    /** Keeps a copy of the saved games where a PC can reach it. Nothing reads it back by itself. */
    private static void backUpSaves(File from, File to) {
        File[] files = from.listFiles();
        if (files == null) return;
        for (File f : files) {
            if (!f.isFile() || !f.getName().endsWith(".DAT")) continue;
            File copy = new File(to, f.getName()), part = new File(to, f.getName() + ".new");
            if (copy.lastModified() >= f.lastModified() && copy.length() == f.length()) continue;
            to.mkdirs();
            try {
                try (java.io.FileInputStream in = new java.io.FileInputStream(f); java.io.FileOutputStream out = new java.io.FileOutputStream(part)) {
                    byte[] b = new byte[65536];
                    for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
                }
                log("save backup " + f.getName() + ", " + f.length() + " bytes, saved " + new java.util.Date(f.lastModified()) + (part.renameTo(copy) ? "" : ", FAILED"));
            } catch (java.io.IOException e) { log("save backup failed: " + f.getName() + " " + e); }
        }
    }

    /** An .iso in this folder, or the folder itself when it holds LEGION.IDX and LEGION.DAT. */
    private static File ps2Copy(File dir) {
        if (new File(dir, "LEGION.IDX").isFile() && new File(dir, "LEGION.DAT").isFile()) return dir;
        File[] files = dir.listFiles();
        if (files != null) for (File f : files) if (f.isFile() && f.getName().toLowerCase(java.util.Locale.ROOT).endsWith(".iso")) return f;
        return null;
    }

    void startConversion() {
        if (converting || source == null) return;
        converting = true;
        summary.setText("Converting your PS2 copy. Please keep the app open.");
        play.setVisibility(View.GONE);
        convert.setEnabled(false);
        view.setVisibility(View.GONE);
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        final long began = System.nanoTime();
        final String from = source.getAbsolutePath(), to = target.getAbsolutePath();
        new Thread(new Runnable() {
            @Override public void run() {
                final String r = convert(from, to);
                log("conversion took " + (System.nanoTime() - began) / 1000000000L + " s\n" + r + "conversion finished");
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        converting = false;
                        result = "\n" + r;
                        convert.setEnabled(true);
                        getWindow().clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                        refresh();
                        Testing.automate(MainActivity.this, getIntent());
                    }
                });
            }
        }, "convert").start();
    }

    /** Called by the native converter from its worker thread. */
    @SuppressWarnings("unused")
    private void progress(final int done, final int total, final String name) {
        runOnUiThread(new Runnable() {
            @Override public void run() { if (converting) convert.setText("Converting " + done + " of " + total + "  " + name); }
        });
    }

    private static final String[] KEY = {"CLDIP.DAT", "ENG_LAN.dat", "config.txt", "ALG", "BG", "IHT", "TIM", "model", "sound"};

    /** The app's own folder and a "ChaosLegion" folder, on phone storage first and then on each SD card. */
    private List<File> places() {
        List<File> out = new ArrayList<>();
        for (File own : getExternalFilesDirs(null)) {
            if (own == null) continue; // card removed or not ready
            out.add(own);
            String path = own.getAbsolutePath();
            int cut = path.indexOf("/Android/data/");
            if (cut > 0) out.add(new File(path.substring(0, cut), "ChaosLegion"));
        }
        if (out.isEmpty()) out.add(getFilesDir());
        return out;
    }

    private static int score(File dir) {
        String[] names = dir.list();
        int n = 0;
        if (names != null) for (String k : KEY) for (String name : names) if (k.equalsIgnoreCase(name)) { n++; break; }
        return n;
    }

    private boolean hasAccess() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private void askForAccess() {
        if (Build.VERSION.SDK_INT < 30) {
            requestPermissions(new String[] {Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE}, 1);
            return;
        }
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:" + getPackageName())));
        } catch (ActivityNotFoundException e) {
            startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
        }
    }

    private void show() {
        text.setText(report + result + "\nGamepad: buttons " + Integer.toHexString(pad.buttons())
                + "  left " + pad.lx + "," + pad.ly + "  right " + pad.rx + "," + pad.ry);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (!pad.key(e)) return super.dispatchKeyEvent(e);
        show();
        return true;
    }

    @Override public boolean onGenericMotionEvent(MotionEvent e) {
        if (!pad.motion(e)) return super.onGenericMotionEvent(e);
        show();
        return true;
    }
}
