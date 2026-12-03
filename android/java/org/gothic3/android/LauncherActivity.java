package org.gothic3.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.NativeActivity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.FileInputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * First screen: access to the files, the choice of the Gothic 3 folder and the start of the viewer.
 * The chosen path is written to g3path.txt in the folder of the application (getExternalFilesDir),
 * which the native code reads at the start.
 */
public final class LauncherActivity extends Activity {
    private static final int REQUEST_STORAGE = 1;

    private TextView status;
    private Button   access;
    private Button   play;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        int pad = dp(24);
        root.setPadding(pad, pad, pad, pad);
        root.setBackgroundColor(Color.rgb(24, 22, 20));

        TextView title = new TextView(this);
        title.setText("Gothic 3 – Android");
        title.setTextSize(28);
        title.setTextColor(Color.rgb(230, 210, 170));
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        status = new TextView(this);
        status.setTextSize(15);
        status.setTextColor(Color.rgb(220, 220, 220));
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, dp(16), 0, dp(16));
        root.addView(status);

        access = button(root, "Zezwól na dostęp do plików", v -> requestAccess());
        button(root, "Wybierz folder z danymi", v -> {
            if (hasAccess()) showPicker(Environment.getExternalStorageDirectory());
            else requestAccess();
        });
        play = button(root, "Uruchom", v -> startActivity(new Intent(this, NativeActivity.class)));

        setContentView(root);
    }

    @Override
    protected void onResume() {
        super.onResume();
        refresh();
    }

    private Button button(LinearLayout root, String text, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setOnClickListener(l);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dp(320), LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(8);
        root.addView(b, lp);
        return b;
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    // ---- access to the files ----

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
            requestPermissions(new String[] {android.Manifest.permission.READ_EXTERNAL_STORAGE}, REQUEST_STORAGE);
        }
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        refresh();
    }

    // ---- the folder of the game ----

    private File configFile() {
        File dir = getExternalFilesDir(null);
        if (dir != null) dir.mkdirs();
        return new File(dir, "g3path.txt");
    }

    private String savedPath() {
        try (FileInputStream in = new FileInputStream(configFile())) {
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
            new AlertDialog.Builder(this).setMessage("Nie udało się zapisać ścieżki: " + e.getMessage())
                    .setPositiveButton("OK", null).show();
        }
    }

    /** The folder with the archives: the given one or its Data subfolder, null when neither has them. */
    private static File dataFolder(File dir) {
        if (dir == null) return null;
        if (hasArchives(dir)) return dir;
        File data = new File(dir, "Data");
        return hasArchives(data) ? data : null;
    }

    private static boolean hasArchives(File dir) {
        String[] names = dir.list();
        if (names == null) return false;
        for (String n : names)
            if (n.equalsIgnoreCase("_compiledMesh.pak")) return true;
        return false;
    }

    private void refresh() {
        boolean ok = hasAccess();
        String  path = savedPath();
        File    data = path.isEmpty() ? null : dataFolder(new File(path));
        access.setVisibility(ok ? View.GONE : View.VISIBLE);
        play.setEnabled(ok && data != null);
        StringBuilder s = new StringBuilder();
        if (!ok)
            s.append("Aplikacja potrzebuje dostępu do plików, żeby czytać dane gry.\n\n");
        if (path.isEmpty())
            s.append("Nie wybrano folderu z danymi Gothic 3.\nWybierz folder gry albo jego folder Data.");
        else if (data == null)
            s.append("W folderze nie ma plików gry (_compiledMesh.pak):\n").append(path);
        else
            s.append("Dane gry:\n").append(data.getAbsolutePath());
        status.setText(s);
    }

    private void showPicker(final File dir) {
        final List<File> dirs = new ArrayList<>();
        final List<String> names = new ArrayList<>();
        File parent = dir.getParentFile();
        if (parent != null && parent.canRead()) {
            dirs.add(parent);
            names.add("⬆  ..");
        }
        File[] list = dir.listFiles(File::isDirectory);
        if (list != null) {
            Arrays.sort(list, (a, b) -> a.getName().compareToIgnoreCase(b.getName()));
            for (File f : list) {
                if (f.getName().startsWith(".")) continue;
                dirs.add(f);
                names.add((dataFolder(f) != null ? "★  " : "📁  ") + f.getName());
            }
        }
        ListView view = new ListView(this);
        view.setAdapter(new ArrayAdapter<>(this, android.R.layout.simple_list_item_1, names));
        final File found = dataFolder(dir);
        final AlertDialog dlg = new AlertDialog.Builder(this)
                .setTitle(dir.getAbsolutePath())
                .setView(view)
                .setPositiveButton(found != null ? "Wybierz ten folder" : "Tu nie ma danych gry", (d, w) -> {
                    if (found != null) {
                        savePath(found.getAbsolutePath());
                        refresh();
                    }
                })
                .setNegativeButton("Anuluj", null)
                .create();
        view.setOnItemClickListener((a, v, pos, id) -> {
            dlg.dismiss();
            showPicker(dirs.get(pos));
        });
        dlg.show();
        if (found == null)
            dlg.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(false);
    }
}
