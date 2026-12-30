package com.flagie.debugkit;

import android.app.Activity;
import android.content.Context;
import android.graphics.Bitmap;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.PixelCopy;
import android.view.SurfaceView;
import android.view.View;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.PrintWriter;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * Alat debug satu file, tanpa library tambahan. Bisa disalin ke aplikasi Android apa pun.
 * Pakai: DebugKit.init(this) lalu DebugKit.log("tag", "pesan").
 */
public final class DebugKit {
    private static final String LOG = "debugkit.log";
    private static final long MAX_LOG = 2 * 1024 * 1024;
    private static File dir;
    private static boolean installed;

    private DebugKit() { }

    public static synchronized void init(Context c) {
        dir = c.getFilesDir();
        if (installed) return;
        installed = true;
        File f = new File(dir, LOG);
        if (f.length() > MAX_LOG) f.renameTo(new File(dir, "debugkit-lama.log"));
        log("info", c.getPackageName() + " | " + Build.MANUFACTURER + " " + Build.MODEL
                + " | Android " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")");
        final Thread.UncaughtExceptionHandler old = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            try (PrintWriter w = new PrintWriter(new File(dir, "java-crash-" + System.currentTimeMillis() + ".txt"))) {
                w.println("Thread: " + thread.getName());
                error.printStackTrace(w);
            } catch (Exception ignored) { }
            if (old != null) old.uncaughtException(thread, error);
        });
    }

    public static synchronized void log(String tag, String message) {
        Log.d("DebugKit", tag + ": " + message);
        if (dir == null) return;
        String time = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.US).format(new Date());
        try (FileOutputStream out = new FileOutputStream(new File(dir, LOG), true)) {
            out.write((time + " [" + tag + "] " + message + "\n").getBytes("UTF-8"));
        } catch (IOException ignored) { }
    }

    private static final String OLD = "lalu-";
    private static boolean rotated;

    /** Panggil saat game dibuka: file sesi lalu disimpan satu kali, yang lebih lama dibuang.
     *  Laporan crash tidak disentuh (dihapus setelah berhasil diekspor). */
    public static synchronized void newSession(Context c) {
        if (rotated) return;
        rotated = true;
        File[] list = c.getFilesDir().listFiles();
        if (list != null) {
            for (File f : list) if (f.getName().startsWith(OLD)) f.delete();
            for (File f : list) {
                String n = f.getName();
                if (f.isFile() && !n.startsWith(OLD) && (n.endsWith(".log")
                        || (n.startsWith("screenshot-") && n.endsWith(".png")))) {
                    f.renameTo(new File(f.getParentFile(), OLD + n));
                }
            }
        }
        init(c);
        log("sesi", "=== SESI BARU ===");
    }

    /** Hasil screenshot: file PNG, atau null kalau gagal. */
    public interface Shot { void done(File png); }

    /** view boleh SurfaceView (game) atau View biasa. */
    public static void screenshot(Activity a, View view, Shot shot) {
        if (dir == null) init(a);
        if (view == null || view.getWidth() <= 0 || view.getHeight() <= 0) { shot.done(null); return; }
        Bitmap bitmap = Bitmap.createBitmap(view.getWidth(), view.getHeight(), Bitmap.Config.ARGB_8888);
        File png = new File(dir, "screenshot-" + System.currentTimeMillis() + ".png");
        if (view instanceof SurfaceView) {
            try {
                PixelCopy.request((SurfaceView) view, bitmap,
                        result -> shot.done(result == PixelCopy.SUCCESS && save(bitmap, png) ? png : null),
                        new Handler(Looper.getMainLooper()));
            } catch (IllegalArgumentException e) {
                shot.done(null);
            }
        } else {
            view.draw(new android.graphics.Canvas(bitmap));
            shot.done(save(bitmap, png) ? png : null);
        }
    }

    private static boolean save(Bitmap bitmap, File png) {
        bitmap.setHasAlpha(false); // tanpa ini bagian transparan tampak putih
        try (OutputStream out = new FileOutputStream(png)) {
            return bitmap.compress(Bitmap.CompressFormat.PNG, 100, out);
        } catch (IOException e) {
            return false;
        }
    }

    /** Semua log, laporan crash, screenshot, dan logcat aplikasi sendiri dalam satu zip. */
    public static void exportZip(Context c, OutputStream target) throws IOException {
        if (dir == null) init(c);
        java.util.List<File> crashes = new java.util.ArrayList<>();
        try (ZipOutputStream zip = new ZipOutputStream(target)) {
            add(zip, c.getFilesDir(), "", crashes);
            zip.putNextEntry(new ZipEntry("logcat.txt"));
            try {
                Process p = new ProcessBuilder("logcat", "-d", "-t", "3000").redirectErrorStream(true).start();
                copy(p.getInputStream(), zip);
                p.destroy();
            } catch (IOException e) {
                zip.write(("logcat gagal: " + e).getBytes("UTF-8"));
            }
            zip.closeEntry();
        }
        for (File f : crashes) f.delete(); // hanya kalau zip selesai tanpa error
    }

    /* Hanya file debug yang diambil, jadi data pengguna tidak ikut. */
    private static void add(ZipOutputStream zip, File folder, String prefix, java.util.List<File> crashes) throws IOException {
        File[] list = folder.listFiles();
        if (list == null) return;
        for (File f : list) {
            String n = f.getName();
            if (f.isDirectory()) {
                add(zip, f, prefix + n + "/", crashes);
            } else if (n.endsWith(".log") || (n.contains("crash") && n.endsWith(".txt"))
                    || (n.contains("screenshot-") && n.endsWith(".png"))) {
                String entry = n.startsWith(OLD) ? "sebelumnya/" + n.substring(OLD.length()) : n;
                zip.putNextEntry(new ZipEntry(prefix + entry));
                try (InputStream in = new FileInputStream(f)) {
                    copy(in, zip);
                }
                zip.closeEntry();
                if (n.contains("crash") && n.endsWith(".txt")) crashes.add(f);
            }
        }
    }

    private static void copy(InputStream in, OutputStream out) throws IOException {
        byte[] buf = new byte[8192];
        for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
    }
}
