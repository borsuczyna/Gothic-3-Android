package org.gothic3.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Outline;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.ViewOutlineProvider;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.PopupMenu;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * Launcher in the style of OpenGothic-Android: a card of the game with its state and one main button
 * (access to the files, choice of the folder, play) and a menu. The chosen folder is written to
 * g3path.txt in the folder of the application (getExternalFilesDir), which the engine reads at the start.
 */
public final class LauncherActivity extends Activity {
    private static final int REQUEST_STORAGE = 1;
    private static final int CREAM = 0xfff1e6cf;
    private static final int GREY  = 0xffb9b2a6;
    private static final int GOLD  = 0xffd4a64a;
    private static final File LOG   = new File("/storage/emulated/0/Download/Gothic3-log.txt");
    private static final File CRASH = new File("/storage/emulated/0/Download/Gothic3-crash.txt");

    private TextView state;
    private Button   primary;

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if(focus)
            GameActivity.hideBars(getWindow());   // back from a dialog or the settings: full screen again
    }

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        GameActivity.fullScreen(getWindow());
        installCrashLog();

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.HORIZONTAL);
        page.setGravity(Gravity.CENTER);
        page.setPadding(dp(24), dp(16), dp(24), dp(16));
        page.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[] {0xff15110d, 0xff070605}));

        // left: the header
        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.VERTICAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView name = text("Gothic 3", 34, CREAM);
        name.setTypeface(Typeface.create("serif", Typeface.BOLD));
        header.addView(name);
        header.addView(text("Android · wersja " + version(), 14, GREY));
        TextView note = text("Wymaga własnej kopii Gothic 3 (Steam, GOG).\nGothic 3 © THQ Nordic, projekt fanowski.", 12, GREY);
        note.setPadding(0, dp(18), 0, 0);
        header.addView(note);
        page.addView(header, new LinearLayout.LayoutParams(0, -2, 1));

        // right: the card of the game
        page.addView(buildCard(), new LinearLayout.LayoutParams(dp(300), dp(330)));
        setContentView(page);
    }

    @Override
    protected void onResume() {
        super.onResume();
        refresh();
    }

    // ---------------------------------------------------------------- card

    private View buildCard() {
        final int radius = dp(22);
        FrameLayout card = new FrameLayout(this);
        card.setClipToOutline(true);
        card.setOutlineProvider(new ViewOutlineProvider() {
            @Override
            public void getOutline(View view, Outline outline) {
                outline.setRoundRect(0, 0, view.getWidth(), view.getHeight(), radius);
            }
        });
        card.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {0xff5a4630, 0xff2a2018, 0xff0d0a08}));

        // an own cover can be put as cover.png / cover.jpg / cover.webp into the folder of the application
        Bitmap cover = loadCover();
        if (cover != null) {
            ImageView img = new ImageView(this);
            img.setScaleType(ImageView.ScaleType.CENTER_CROP);
            img.setImageBitmap(cover);
            card.addView(img, new FrameLayout.LayoutParams(-1, -1));
        } else {
            TextView mark = text("III", 120, 0x33f1e6cf);
            mark.setTypeface(Typeface.create("serif", Typeface.BOLD));
            mark.setGravity(Gravity.CENTER);
            card.addView(mark, new FrameLayout.LayoutParams(-1, -1, Gravity.TOP));
        }

        View shade = new View(this);
        shade.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {0x00000000, 0x00000000, 0xf0070605}));
        card.addView(shade, new FrameLayout.LayoutParams(-1, -1));

        LinearLayout info = new LinearLayout(this);
        info.setOrientation(LinearLayout.VERTICAL);
        info.setPadding(dp(14), dp(10), dp(14), dp(14));
        card.addView(info, new FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM));

        TextView title = text("Gothic 3", 24, CREAM);
        title.setTypeface(Typeface.create("serif", Typeface.NORMAL));
        info.addView(title);
        info.addView(text("Przeglądarka świata · Geldern", 14, GREY));

        state = text("", 12, GREY);
        state.setMaxLines(4);
        state.setPadding(0, dp(6), 0, dp(8));
        info.addView(state);

        primary = new Button(this);
        primary.setAllCaps(false);
        primary.setTextSize(16);
        primary.setTextColor(0xff1a1208);
        primary.setBackground(round(GOLD, dp(12)));
        primary.setOnClickListener(v -> onPrimary());
        info.addView(primary, new LinearLayout.LayoutParams(-1, dp(46)));

        TextView menu = text("⋮", 22, CREAM);
        menu.setGravity(Gravity.CENTER);
        menu.setBackground(round(0x66070605, dp(18)));
        menu.setOnClickListener(this::showMenu);
        FrameLayout.LayoutParams mp = new FrameLayout.LayoutParams(dp(36), dp(36), Gravity.TOP | Gravity.END);
        mp.setMargins(0, dp(10), dp(10), 0);
        card.addView(menu, mp);
        return card;
    }

    private void onPrimary() {
        if (!hasAccess()) { requestAccess(); return; }
        if (currentData() == null) { showPicker(startFolder()); return; }
        startActivity(new Intent(this, GameActivity.class));
    }

    private void showMenu(View anchor) {
        PopupMenu m = new PopupMenu(this, anchor);
        m.getMenu().add(0, 1, 0, "Zmień folder z danymi");
        m.getMenu().add(0, 2, 1, "Pokaż log");
        m.getMenu().add(0, 3, 2, "Pokaż raport awarii");
        m.getMenu().add(0, 4, 3, "Dostęp do plików");
        m.setOnMenuItemClickListener(item -> {
            switch (item.getItemId()) {
                case 1: if (hasAccess()) showPicker(startFolder()); else requestAccess(); return true;
                case 2: showText("Log", logFile()); return true;
                case 3: showText("Raport awarii", CRASH); return true;
                case 4: requestAccess(); return true;
            }
            return false;
        });
        m.show();
    }

    private void refresh() {
        boolean ok   = hasAccess();
        String  path = savedPath();
        File    data = currentData();
        if (!ok) {
            state.setText("Aplikacja potrzebuje dostępu do plików, żeby czytać dane gry.");
            primary.setText("Zezwól na dostęp do plików");
        } else if (data == null) {
            state.setText(path.isEmpty() ? "Wskaż folder Gothic 3 albo jego folder Data."
                                         : "Brak plików gry (_compiledMesh.pak) w:\n" + path);
            primary.setText("Wybierz folder z danymi");
        } else {
            state.setText(data.getAbsolutePath());
            primary.setText("Graj");
        }
    }

    // ---------------------------------------------------------------- access to the files

    private boolean hasAccess() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R)
            return Environment.isExternalStorageManager();
        return checkSelfPermission(android.Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private void requestAccess() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                Intent i = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                i.setData(Uri.parse("package:" + getPackageName()));
                startActivity(i);
            } catch (Exception e) {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            }
        } else {
            requestPermissions(new String[] {android.Manifest.permission.READ_EXTERNAL_STORAGE,
                    android.Manifest.permission.WRITE_EXTERNAL_STORAGE}, REQUEST_STORAGE);
        }
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        refresh();
    }

    // ---------------------------------------------------------------- the folder of the game

    private File appFolder() {
        File dir = getExternalFilesDir(null);
        if (dir == null)
            dir = getFilesDir();
        dir.mkdirs();
        return dir;
    }

    /** The log: in the folder of the game (Gothic3Android next to Data) when the engine could write there, else Download. */
    private File logFile() {
        File data = currentData();
        if (data != null && data.getParentFile() != null) {
            File f = new File(new File(data.getParentFile(), "Gothic3Android"), "Gothic3-log.txt");
            if (f.exists())
                return f;
        }
        return LOG;
    }

    private File configFile() {
        return new File(appFolder(), "g3path.txt");
    }

    private String savedPath() {
        File f = configFile();
        if (!f.exists())
            return "";
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] b = new byte[4096];
            int n = in.read(b);
            return n > 0 ? new String(b, 0, n, StandardCharsets.UTF_8).trim() : "";
        } catch (Exception e) {
            return "";
        }
    }

    private void savePath(String path) {
        try (FileOutputStream out = new FileOutputStream(configFile())) {
            out.write((path + "\n").getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            message("Nie udało się zapisać wyboru: " + e.getMessage());
        }
    }

    private File currentData() {
        String p = savedPath();
        return p.isEmpty() ? null : dataFolder(new File(p));
    }

    private File startFolder() {
        String p = savedPath();
        File f = p.isEmpty() ? null : new File(p);
        if (f != null && f.isDirectory() && f.canRead())
            return f;
        return Environment.getExternalStorageDirectory();
    }

    /** The folder with the archives: the given one or its Data subfolder, null when neither has them. */
    private static File dataFolder(File dir) {
        if (dir == null)
            return null;
        if (hasArchives(dir))
            return dir;
        File data = new File(dir, "Data");
        return hasArchives(data) ? data : null;
    }

    private static boolean hasArchives(File dir) {
        String[] names = dir.list();
        if (names == null)
            return false;
        for (String n : names)
            if (n.equalsIgnoreCase("_compiledMesh.pak"))
                return true;
        return false;
    }

    private void showPicker(final File dir) {
        final List<File>   dirs  = new ArrayList<>();
        final List<String> names = new ArrayList<>();
        File parent = dir.getParentFile();
        if (parent != null && parent.canRead()) {
            dirs.add(parent);
            names.add("⬆  ..");
        }
        File[] list = dir.listFiles();
        if (list != null) {
            Arrays.sort(list, (a, b) -> a.getName().compareToIgnoreCase(b.getName()));
            for (File f : list) {
                if (!f.isDirectory() || f.getName().startsWith("."))
                    continue;
                dirs.add(f);
                names.add((dataFolder(f) != null ? "★  " : "📁  ") + f.getName());
            }
        }
        ListView view = new ListView(this);
        view.setAdapter(new ArrayAdapter<>(this, android.R.layout.simple_list_item_1, names));
        final File found = dataFolder(dir);
        AlertDialog.Builder b = new AlertDialog.Builder(this)
                .setTitle(dir.getAbsolutePath())
                .setView(view)
                .setNegativeButton("Anuluj", null);
        if (found != null)
            b.setPositiveButton("Wybierz ten folder", (d, w) -> { savePath(found.getAbsolutePath()); refresh(); });
        final AlertDialog dlg = b.create();
        view.setOnItemClickListener((a, v, pos, id) -> {
            dlg.dismiss();
            showPicker(dirs.get(pos));
        });
        dlg.show();
    }

    // ---------------------------------------------------------------- logs

    private void installCrashLog() {
        final Thread.UncaughtExceptionHandler prev = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((t, e) -> {
            try (FileOutputStream out = new FileOutputStream(CRASH)) {
                StringWriter sw = new StringWriter();
                e.printStackTrace(new PrintWriter(sw));
                out.write(("Launcher: " + sw).getBytes(StandardCharsets.UTF_8));
            } catch (Exception ignored) {
            }
            if (prev != null)
                prev.uncaughtException(t, e);
        });
    }

    private void showText(String title, File f) {
        String s;
        if (!f.exists()) {
            s = "Brak pliku " + f.getAbsolutePath();
        } else {
            try (FileInputStream in = new FileInputStream(f)) {
                byte[] b = new byte[(int) Math.min(f.length(), 64 * 1024)];
                int n = in.read(b);
                s = new String(b, 0, Math.max(n, 0), StandardCharsets.UTF_8);
            } catch (Exception e) {
                s = "Nie można odczytać: " + e.getMessage();
            }
        }
        TextView t = text(s, 12, 0xffe8e2d6);
        t.setTextIsSelectable(true);
        t.setPadding(dp(16), dp(8), dp(16), dp(8));
        ScrollView sv = new ScrollView(this);
        sv.addView(t);
        new AlertDialog.Builder(this).setTitle(title).setView(sv).setPositiveButton("OK", null).show();
    }

    // ---------------------------------------------------------------- helpers

    private Bitmap loadCover() {
        for (String n : new String[] {"cover.png", "cover.jpg", "cover.webp"}) {
            File f = new File(appFolder(), n);
            if (f.exists()) {
                Bitmap b = BitmapFactory.decodeFile(f.getAbsolutePath());
                if (b != null)
                    return b;
            }
        }
        return null;
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception e) {
            return "?";
        }
    }

    private void message(String s) {
        new AlertDialog.Builder(this).setMessage(s).setPositiveButton("OK", null).show();
    }

    private TextView text(String s, int size, int color) {
        TextView v = new TextView(this);
        v.setText(s);
        v.setTextSize(size);
        v.setTextColor(color);
        return v;
    }

    private GradientDrawable round(int fill, int radius) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(radius);
        return d;
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }
}
