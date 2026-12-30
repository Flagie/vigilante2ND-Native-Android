package org.libsdl.app;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

/** Menu awal: pilih disc, bahasa, lalu MAIN. */
public class LauncherActivity extends Activity {
    private static final int PICK_FOLDER = 7001;
    private boolean importing, settings;
    private int tab;
    private static final int SAVE_OUT = 2, SAVE_IN = 3, LOG_OUT = 4;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        com.flagie.debugkit.DebugKit.init(this);
        android.view.WindowManager.LayoutParams lp = getWindow().getAttributes(); // pakai area kamera juga
        lp.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(lp);
        build();
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus && android.os.Build.VERSION.SDK_INT >= 30) getWindow().setDecorFitsSystemWindows(false);
        if (focus) getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }

    private File discDir() {
        return new File(getFilesDir(), "disc");
    }

    private boolean hasDisc() {
        return new File(discDir(), "game.bin").length() > 0
                && new File(discDir(), "game.cue").exists();
    }

    private String t(String en, String id) {
        return RumbleUi.t(this, en, id);
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private static final int BG = Color.rgb(18, 18, 18), PANEL = Color.rgb(30, 30, 34);

    private TextView label(String s, float size, int color) {
        TextView v = new TextView(this);
        v.setText(s);
        v.setTextSize(size);
        v.setTextColor(color);
        return v;
    }

    private LinearLayout column() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        return c;
    }

    private LinearLayout.LayoutParams stacked(int width, int bottom) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(width, -2);
        p.bottomMargin = dp(bottom);
        return p;
    }

    private Button button(String s, boolean primary, Runnable action) {
        Button b = new Button(this);
        b.setText(s);
        RumbleUi.slant(b, primary);
        b.setEnabled(!importing);
        b.setOnClickListener(v -> action.run());
        return b;
    }

    private void menu(LinearLayout page, String s, boolean primary, Runnable action) {
        Button b = button(s, primary, action);
        b.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        if (primary) b.setTextSize(24);
        page.addView(b, stacked(dp(280), 8));
    }

    private void show(View body) {
        LinearLayout page = column();
        page.setBackgroundColor(BG);
        page.addView(body, new LinearLayout.LayoutParams(-1, 0, 1));
        setContentView(page);
    }

    private android.widget.ScrollView scroll(View child) {
        android.widget.ScrollView v = new android.widget.ScrollView(this);
        v.setFillViewport(true);
        v.addView(child);
        return v;
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception e) {
            return "?";
        }
    }

    /** Satu baris membulat: nama di kiri, kontrol di kanan. */
    private LinearLayout row(LinearLayout rows, String name) {
        LinearLayout r = new LinearLayout(this);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setMinimumHeight(dp(52));
        r.setPadding(dp(18), dp(2), dp(8), dp(2));
        android.graphics.drawable.GradientDrawable shape = new android.graphics.drawable.GradientDrawable();
        shape.setColor(PANEL);
        shape.setCornerRadius(dp(8));
        r.setBackground(shape);
        r.addView(label(name, 16, Color.WHITE), new LinearLayout.LayoutParams(0, -2, 1));
        rows.addView(r, stacked(-1, 6));
        return r;
    }

    private void action(LinearLayout rows, String name, String text, Runnable run) {
        row(rows, name).addView(button(text, false, run), new LinearLayout.LayoutParams(dp(216), -2));
    }

    private Button arrow(String symbol, Runnable run) {
        Button b = new Button(this);
        b.setText(symbol);
        b.setTextSize(26);
        b.setTextColor(RumbleUi.ACCENT);
        b.setBackgroundColor(Color.TRANSPARENT);
        b.setPadding(0, 0, 0, 0);
        b.setOnClickListener(v -> run.run());
        return b;
    }

    private void option(LinearLayout rows, String name, String key, int def, String... values) {
        android.content.SharedPreferences p = getSharedPreferences("gfx", MODE_PRIVATE);
        int now = p.getInt(key, def);
        LinearLayout r = row(rows, name);
        r.addView(arrow("‹", () -> {
            p.edit().putInt(key, (now + values.length - 1) % values.length).commit();
            build();
        }), new LinearLayout.LayoutParams(dp(48), dp(48)));
        TextView v = label(values[now], 16, Color.WHITE);
        v.setGravity(Gravity.CENTER);
        r.addView(v, new LinearLayout.LayoutParams(dp(120), -2));
        r.addView(arrow("›", () -> {
            p.edit().putInt(key, (now + 1) % values.length).commit();
            build();
        }), new LinearLayout.LayoutParams(dp(48), dp(48)));
    }

    private void buildSettings() {
        LinearLayout page = column();
        page.setPadding(dp(48), dp(10), dp(48), dp(10));
        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = label(t("SETTINGS", "PENGATURAN"), 22, RumbleUi.ACCENT);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD_ITALIC);
        header.addView(title, new LinearLayout.LayoutParams(0, -2, 1));
        header.addView(button(t("‹ Back", "‹ Kembali"), false, () -> { settings = false; build(); }));
        page.addView(header, stacked(-1, 8));

        LinearLayout tabs = column(), rows = column();
        String[] names = { t("Display", "Tampilan"), t("Graphics", "Grafis"), t("Controls", "Kontrol"), "Mods", "Data" };
        for (int i = 0; i < names.length; i++) {
            final int n = i;
            Button b = button(names[i], tab == i, () -> { tab = n; build(); });
            b.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            tabs.addView(b, stacked(-1, 6));
        }
        String off = t("Off", "Mati"), on = t("On", "Nyala");
        if (tab == 0) {
            action(rows, t("Language", "Bahasa"), t("English", "Indonesia"), () -> {
                RumbleUi.setIndonesian(this, !RumbleUi.indonesian(this));
                build();
            });
            option(rows, t("Resolution", "Resolusi"), "res", 3, "1x", "2x", "3x", "4x");
            option(rows, t("Aspect ratio", "Rasio layar"), "aspect", 1, "4:3", "3:2", "16:10");
            option(rows, t("Stretch to screen", "Stretch penuh"), "stretch", 1, off, on);
            option(rows, t("Smooth scaling", "Gambar halus"), "smooth", 1, off, on);
        } else if (tab == 1) {
            option(rows, "Renderer", "gpu", 1, "CPU", "GPU (beta)");
            option(rows, "CPU overclock", "cpu", 0, "1x", "2x", "3x", "4x");
            option(rows, t("Screen FPS", "FPS layar"), "fpsmode", 2, "60", "30", "FreeSync");
            // Display API (Vulkan) hidden until a native Vulkan backend exists; OpenGL ES 3.2 is locked at 60 FPS.
            option(rows, t("Texture filter", "Filter tekstur"), "filter", 0, off, "1", "2");
            option(rows, "Anti-aliasing", "aa", 0, off, "2x", "4x");
            option(rows, "PGXP", "pgxp", 0, off, t("Full", "Penuh"), t("Light", "Ringan"));
            option(rows, t("PGXP range", "Jangkauan PGXP"), "pgxpfar", 2, t("All", "Semua"),
                    t("Far", "Jauh"), t("Medium", "Sedang"), t("Near", "Dekat"));
            option(rows, "True color", "color", 0, off, on);
            option(rows, "Dithering", "dither", 1, off, on);
        } else if (tab == 2) {
            action(rows, t("Gamepad mapping", "Mapping gamepad"), t("Set", "Atur"),
                    () -> RumbleGamepadMapping.show(this));
            String[] levels = { off, t("Light", "Ringan"), t("Medium", "Sedang"), t("Strong", "Kuat") };
            int now = RumbleTouchOverlay.hapticLevel(this);
            action(rows, t("Button vibration", "Getar tombol"), levels[now], () -> {
                RumbleTouchOverlay.setHapticLevel(this, (now + 1) % levels.length);
                RumbleTouchOverlay.buzz(this);
                build();
            });
        } else if (tab == 4) {
            action(rows, "Save game", t("Export", "Ekspor"), () -> create(SAVE_OUT, "memcard1.mcd"));
            action(rows, "Save game", t("Import", "Impor"), this::confirmImport);
            action(rows, "Disc image", t("Replace", "Ganti"), this::pick);
            option(rows, t("On-screen info", "Info di layar"), "info", 0, off, on);
            boolean logOn = getSharedPreferences("rumble", MODE_PRIVATE).getInt("debug_log", 0) != 0;
            action(rows, t("Debug log", "Log debug"), logOn ? on : off, () -> {
                getSharedPreferences("rumble", MODE_PRIVATE).edit().putInt("debug_log", logOn ? 0 : 1).apply();
                build();
            });
            if (logOn) {
                action(rows, t("Save log", "Simpan log"), t("Save", "Simpan"), () -> create(LOG_OUT, "nrengine.log"));
            }
        } else {
            option(rows, t("Skip intro cutscene", "Lewati cutscene intro"), "skipintro", 0, off, on);
            option(rows, t("Infinite health", "Darah tak terbatas"), "infhealth", 0, off, on);
            option(rows, t("Infinite ammo", "Peluru tak terbatas"), "infammo", 0, off, on);
            option(rows, t("Fast reload", "Reload cepat"), "fastreload", 0, off, on);
            option(rows, t("Unlock all characters", "Buka semua karakter"), "unlockchars", 0, off, on);
            option(rows, t("Unlock all maps", "Buka semua map"), "unlockmaps", 0, off, on);
        }
        LinearLayout body = new LinearLayout(this);
        body.addView(scroll(tabs), new LinearLayout.LayoutParams(dp(170), -1));
        LinearLayout.LayoutParams content = new LinearLayout.LayoutParams(0, -1, 1);
        content.leftMargin = dp(16);
        body.addView(scroll(rows), content);
        page.addView(body, new LinearLayout.LayoutParams(-1, 0, 1));
        show(page);
    }

    private void create(int request, String name) {
        Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("application/octet-stream");
        i.putExtra(Intent.EXTRA_TITLE, name);
        startActivityForResult(i, request);
    }

    private void confirmImport() {
        new android.app.AlertDialog.Builder(this)
                .setMessage(t("Import a save? The current save is replaced.", "Impor save? Save sekarang akan diganti."))
                .setPositiveButton(t("Import", "Impor"), (d, w) -> {
                    Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                    i.addCategory(Intent.CATEGORY_OPENABLE);
                    i.setType("*/*");
                    startActivityForResult(i, SAVE_IN);
                })
                .setNegativeButton(t("Cancel", "Batal"), null)
                .show();
    }

    private static File find(File dir, String name) {
        File[] list = dir.listFiles();
        if (list == null) return null;
        for (File f : list) {
            File hit = f.isDirectory() ? find(f, name) : f.getName().equals(name) ? f : null;
            if (hit != null) return hit;
        }
        return null;
    }

    private void transfer(int request, Uri uri) {
        File f = find(getFilesDir(), request == LOG_OUT ? "nrengine.log" : "memcard1.mcd");
        if (f == null) {
            toast(t("No file yet. Play once first.", "Belum ada file. Main dulu sekali."));
            return;
        }
        try {
            if (request == SAVE_IN) {
                byte[] card = new byte[131072];
                try (java.io.DataInputStream in = new java.io.DataInputStream(getContentResolver().openInputStream(uri))) {
                    in.readFully(card);
                    if (in.read() != -1 || card[0] != 'M' || card[1] != 'C') throw new java.io.IOException();
                }
                try (OutputStream out = new FileOutputStream(f)) {
                    out.write(card);
                }
            } else {
                try (InputStream in = new java.io.FileInputStream(f);
                     OutputStream out = getContentResolver().openOutputStream(uri)) {
                    byte[] buf = new byte[65536];
                    for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
                }
            }
            toast(t("Done.", "Selesai."));
        } catch (Exception e) {
            toast(t("Failed.", "Gagal."));
        }
    }

    private void toast(String s) {
        Toast.makeText(this, s, Toast.LENGTH_LONG).show();
    }

    @Override
    public void onBackPressed() {
        if (settings) { settings = false; build(); } else super.onBackPressed();
    }

    private void build() {
        if (settings) { buildSettings(); return; }
        LinearLayout left = column();
        // logo ada di gambar latar (sampai kira-kira 38% tinggi layar): isi mulai di bawahnya
        left.setPadding(dp(40), Math.round(getResources().getDisplayMetrics().heightPixels * 0.40f), dp(24), dp(12));
        left.addView(label(t("Mod by Flagie", "Mod oleh Flagie"), 14, Color.LTGRAY), stacked(-1, 8));
        if (hasDisc()) menu(left, t("PLAY", "MAIN"), true, () -> startActivity(new Intent(this, GameActivity.class)));
        menu(left, t("Settings", "Pengaturan"), false, () -> { settings = true; build(); });
        menu(left, t("Edit touch buttons", "Atur posisi tombol sentuh"), false,
                () -> RumbleTouchOverlay.showEditor(this));

        // status disc, versi, dan kredit: satu kotak kecil di pojok kanan bawah
        LinearLayout info = column();
        android.graphics.drawable.GradientDrawable box = new android.graphics.drawable.GradientDrawable();
        box.setColor(0xC0121212);
        box.setCornerRadius(dp(8));
        info.setBackground(box);
        info.setPadding(dp(14), dp(10), dp(14), dp(10));
        info.addView(label(importing ? t("Importing disc image…", "Mengimpor disc image…")
                : hasDisc() ? t("✓ Disc image ready", "✓ Disc image dimuat")
                : t("No disc image yet (.cue + .bin, PS1)", "Belum ada disc image (.cue + .bin, PS1)"),
                13, Color.WHITE), stacked(-2, 4));
        if (!hasDisc()) info.addView(button(t("Select disc", "Pilih disc"), true, this::pick), stacked(-2, 6));
        info.addView(label(t("Original source: ", "Sumber asli: ")
                + "NR Engine, ChromusMaster (MIT)\ngithub.com/ChromusMaster/Nascar-Rumble-PC\n"
                + t("Android port: ", "Port Android: ") + "Flagie  ·  "
                + t("Version ", "Versi ") + version(), 10, Color.LTGRAY), stacked(-2, 0));

        LinearLayout right = column();
        right.setGravity(Gravity.BOTTOM | Gravity.END);
        right.setPadding(0, dp(16), dp(24), dp(16));
        right.addView(info, stacked(-2, 0));

        LinearLayout columns = new LinearLayout(this);
        columns.addView(scroll(left), new LinearLayout.LayoutParams(0, -1, 1.2f));
        columns.addView(right, new LinearLayout.LayoutParams(0, -1, 1));
        // latar penuh; bagian kiri digelapkan supaya tulisan tetap terbaca
        android.widget.FrameLayout home = new android.widget.FrameLayout(this);
        android.widget.ImageView cover = new android.widget.ImageView(this);
        cover.setImageResource(getResources().getIdentifier("cover", "drawable", getPackageName()));
        cover.setScaleType(android.widget.ImageView.ScaleType.CENTER_CROP);
        home.addView(cover, new android.widget.FrameLayout.LayoutParams(-1, -1));
        View shade = new View(this);
        shade.setBackground(new android.graphics.drawable.GradientDrawable(
                android.graphics.drawable.GradientDrawable.Orientation.LEFT_RIGHT,
                new int[] { 0xD0121212, 0x70121212, 0x00121212 }));
        home.addView(shade, new android.widget.FrameLayout.LayoutParams(-1, -1));
        home.addView(columns, new android.widget.FrameLayout.LayoutParams(-1, -1));
        show(home);
    }

    private void pick() {
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK_FOLDER);
    }

    /** Cari .cue / .bin di folder yang diizinkan (tanpa subfolder). */
    private void scanFolder(Uri tree) {
        java.util.List<Uri> cues = new java.util.ArrayList<>(), bins = new java.util.ArrayList<>(),
                others = new java.util.ArrayList<>();
        java.util.List<String> cueNames = new java.util.ArrayList<>();
        Uri children = android.provider.DocumentsContract.buildChildDocumentsUriUsingTree(
                tree, android.provider.DocumentsContract.getTreeDocumentId(tree));
        try (android.database.Cursor c = getContentResolver().query(children, new String[] {
                android.provider.DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                android.provider.DocumentsContract.Document.COLUMN_DISPLAY_NAME }, null, null, null)) {
            while (c != null && c.moveToNext()) {
                Uri u = android.provider.DocumentsContract.buildDocumentUriUsingTree(tree, c.getString(0));
                String name = c.getString(1) == null ? "" : c.getString(1);
                String low = name.toLowerCase(java.util.Locale.ROOT);
                if (low.endsWith(".cue")) { cues.add(u); cueNames.add(name); }
                else {
                    others.add(u);
                    if (low.endsWith(".bin")) bins.add(u);
                }
            }
        } catch (Exception e) {
            toast(t("Cannot read the folder", "Folder tidak bisa dibaca"));
            return;
        }
        if (cues.size() == 1) {
            others.add(cues.get(0));
            startImport(others);
        } else if (cues.size() > 1) {
            new android.app.AlertDialog.Builder(this).setTitle(t("Choose a disc", "Pilih disc"))
                    .setItems(cueNames.toArray(new String[0]), (d, which) -> {
                        others.add(cues.get(which));
                        startImport(others);
                    }).show();
        } else if (bins.size() == 1) {
            startImport(bins);
        } else {
            toast(t("No .cue or single .bin in this folder", "Tidak ada .cue atau satu .bin di folder ini"));
        }
    }

    private void startImport(java.util.List<Uri> uris) {
        importing = true;
        build();
        new Thread(() -> {
            final String error = importDisc(uris);
            runOnUiThread(() -> {
                importing = false;
                build();
                if (error != null) toast(error);
            });
        }).start();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (result != RESULT_OK || data == null) return;
        if (request == PICK_FOLDER) { scanFolder(data.getData()); return; }
        transfer(request, data.getData());
    }

    private String nameOf(Uri uri) {
        try (android.database.Cursor c = getContentResolver().query(uri,
                new String[] { android.provider.OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0);
        } catch (Exception ignored) {
        }
        String last = uri.getLastPathSegment();
        return last == null ? "" : last.substring(last.lastIndexOf('/') + 1);
    }

    /** null = berhasil, selain itu pesan kesalahan. */
    private String importDisc(java.util.List<Uri> uris) {
        String bad = t("Not a valid raw .bin image", "Bukan file .bin yang valid");
        java.util.Map<String, Uri> byName = new java.util.HashMap<>();
        Uri cue = null;
        for (Uri u : uris) {
            String n = nameOf(u).toLowerCase(java.util.Locale.ROOT);
            byName.put(n, u);
            if (n.endsWith(".cue")) cue = u;
        }
        if (cue == null) {
            if (uris.size() != 1) return t("Select the .cue together with its .bin files", "Pilih .cue bersama semua .bin-nya");
            return copy(java.util.Collections.singletonList(uris.get(0)),
                    "FILE \"game.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n") ? null : bad;
        }
        CueImport sheet;
        try (InputStream in = getContentResolver().openInputStream(cue)) {
            java.io.ByteArrayOutputStream text = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[4096];
            for (int n; (n = in.read(buf)) > 0; ) {
                text.write(buf, 0, n);
                if (text.size() > 65536) return t("Invalid .cue file", "File .cue tidak valid");
            }
            sheet = new CueImport(new String(text.toByteArray(), StandardCharsets.UTF_8));
        } catch (Exception e) {
            return t("Cannot read the .cue file", "File .cue tidak bisa dibaca");
        }
        if (sheet.sources.isEmpty()) return t("Invalid .cue file", "File .cue tidak valid");
        java.util.List<Uri> files = new java.util.ArrayList<>();
        for (String name : sheet.sources) {
            Uri u = byName.get(name.toLowerCase(java.util.Locale.ROOT));
            if (u == null) return t("Missing in folder: ", "Tidak ada di folder: ") + name;
            files.add(u);
        }
        return copy(files, sheet.text) ? null : bad;
    }

    /** Salin semua track ke file sementara dulu; disc lama baru diganti kalau semuanya berhasil. */
    private boolean copy(java.util.List<Uri> uris, String cueText) {
        File dir = discDir();
        dir.mkdirs();
        java.util.List<File> temps = new java.util.ArrayList<>();
        try {
            for (Uri uri : uris) {
                File tmp = new File(dir, CueImport.target(temps.size()) + ".tmp");
                temps.add(tmp);
                long total = 0;
                try (InputStream in = getContentResolver().openInputStream(uri);
                     OutputStream out = new FileOutputStream(tmp)) {
                    byte[] buf = new byte[1 << 20];
                    for (int n; (n = in.read(buf)) > 0; total += n) out.write(buf, 0, n);
                }
                // sektor mentah PS1 selalu kelipatan 2352 byte
                if (total == 0 || total % 2352 != 0) return false;
            }
            File[] old = dir.listFiles();
            if (old != null) for (File f : old) if (!f.getName().endsWith(".tmp")) f.delete();
            for (int k = 0; k < temps.size(); k++)
                if (!temps.get(k).renameTo(new File(dir, CueImport.target(k)))) return false;
            try (OutputStream cue = new FileOutputStream(new File(dir, "game.cue"))) {
                cue.write(cueText.getBytes(StandardCharsets.UTF_8));
            }
            return true;
        } catch (Exception e) {
            return false;
        } finally {
            for (File tmp : temps) tmp.delete();
        }
    }
}
