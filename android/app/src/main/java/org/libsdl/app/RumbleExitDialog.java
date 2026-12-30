package org.libsdl.app;

import android.app.Activity;
import android.app.Dialog;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.drawable.ColorDrawable;
import android.view.Gravity;
import android.view.View;
import android.view.Window;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/** "Quit?" popup in the same look as the launcher. */
final class RumbleExitDialog {
    private RumbleExitDialog() {
    }

    static Dialog create(Activity a, Runnable onExit, Runnable onSaveLog, Runnable onDebug) {
        final float d = a.getResources().getDisplayMetrics().density;
        final Dialog dialog = new Dialog(a);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);

        LinearLayout root = new LinearLayout(a);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.rgb(30, 30, 34));
        root.addView(new Checker(a), new LinearLayout.LayoutParams(-1, Math.round(14 * d)));

        LinearLayout body = new LinearLayout(a);
        body.setOrientation(LinearLayout.VERTICAL);
        int pad = Math.round(24 * d);
        body.setPadding(pad, Math.round(18 * d), pad, Math.round(20 * d));
        root.addView(body, new LinearLayout.LayoutParams(-1, -2));

        TextView title = new TextView(a);
        title.setText(RumbleUi.t(a, "Exit the game?", "Keluar dari game?"));
        title.setTextColor(RumbleUi.ACCENT);
        title.setTextSize(22);
        title.setTypeface(android.graphics.Typeface.DEFAULT, android.graphics.Typeface.BOLD_ITALIC);
        title.setGravity(Gravity.CENTER);
        body.addView(title, new LinearLayout.LayoutParams(-1, -2));

        TextView note = new TextView(a);
        note.setText(RumbleUi.t(a, "You will return to the launcher.",
                "Kamu akan kembali ke menu launcher."));
        note.setTextColor(Color.rgb(150, 155, 165));
        note.setTextSize(14);
        note.setGravity(Gravity.CENTER);
        note.setPadding(0, Math.round(6 * d), 0, Math.round(18 * d));
        body.addView(note, new LinearLayout.LayoutParams(-1, -2));

        LinearLayout row = new LinearLayout(a);
        body.addView(row, new LinearLayout.LayoutParams(-1, -2));

        Button stay = new Button(a);
        stay.setText(RumbleUi.t(a, "Keep playing", "Lanjut main"));
        RumbleUi.slant(stay, true);
        stay.setOnClickListener(v -> dialog.dismiss());

        Button exit = new Button(a);
        exit.setText(RumbleUi.t(a, "Exit", "Keluar"));
        RumbleUi.slant(exit, false);
        exit.setOnClickListener(v -> {
            dialog.dismiss();
            onExit.run();
        });

        LinearLayout.LayoutParams left = new LinearLayout.LayoutParams(0, Math.round(48 * d), 1);
        left.rightMargin = Math.round(8 * d);
        row.addView(stay, left);
        row.addView(exit, new LinearLayout.LayoutParams(0, Math.round(48 * d), 1));

        if (onSaveLog != null) {
            Button log = new Button(a);
            log.setText(RumbleUi.t(a, "Save log", "Simpan log"));
            RumbleUi.slant(log, false);
            log.setOnClickListener(v -> {
                dialog.dismiss();
                onSaveLog.run();
            });
            LinearLayout.LayoutParams under = new LinearLayout.LayoutParams(-1, Math.round(44 * d));
            under.topMargin = Math.round(8 * d);
            body.addView(log, under);
        }

        if (onDebug != null) {
            Button debug = new Button(a);
            debug.setText("Debug");
            RumbleUi.slant(debug, false);
            debug.setOnClickListener(v -> {
                dialog.dismiss();
                onDebug.run();
            });
            LinearLayout.LayoutParams lower = new LinearLayout.LayoutParams(-1, Math.round(44 * d));
            lower.topMargin = Math.round(8 * d);
            body.addView(debug, lower);
        }

        dialog.setContentView(root);
        Window w = dialog.getWindow();
        w.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        w.setDimAmount(0.7f);
        w.setLayout(Math.round(380 * d), -2);
        return dialog;
    }

    /** The checkered flag strip along the top edge. */
    private static final class Checker extends View {
        private final Paint paint = new Paint();

        Checker(Activity a) {
            super(a);
        }

        @Override
        protected void onDraw(Canvas canvas) {
            int size = Math.max(1, getHeight() / 2);
            for (int row = 0; row < 2; row++) {
                for (int col = 0; col * size < getWidth(); col++) {
                    paint.setColor((row + col) % 2 == 0 ? Color.WHITE : Color.BLACK);
                    canvas.drawRect(col * size, row * size,
                            (col + 1) * size, (row + 1) * size, paint);
                }
            }
        }
    }
}
