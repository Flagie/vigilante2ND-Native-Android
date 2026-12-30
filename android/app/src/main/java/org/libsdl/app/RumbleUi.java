package org.libsdl.app;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Color;
import android.view.Gravity;
import android.widget.Button;

/** Shared look and language choice for the launcher, button editor and dialogs. */
final class RumbleUi {
    static final int ACCENT = Color.rgb(255, 150, 60);

    private RumbleUi() {
    }

    static boolean indonesian(Context c) {
        return c.getSharedPreferences("ui", Context.MODE_PRIVATE).getBoolean("indonesian", false);
    }

    static void setIndonesian(Context c, boolean on) {
        c.getSharedPreferences("ui", Context.MODE_PRIVATE).edit().putBoolean("indonesian", on).apply();
    }

    static String t(Context c, String english, String indonesian) {
        return indonesian(c) ? indonesian : english;
    }

    /** Makes R.string follow the chosen language instead of the phone's. */
    static Context wrap(Context base) {
        Configuration config = new Configuration(base.getResources().getConfiguration());
        config.setLocale(new java.util.Locale(indonesian(base) ? "in" : "en"));
        return base.createConfigurationContext(config);
    }

    /** A slanted game-menu button; orange when primary or selected. */
    static void slant(Button b, boolean selected) {
        float density = b.getResources().getDisplayMetrics().density;
        int lean = Math.round(10 * density);
        b.setBackground(new android.graphics.drawable.RippleDrawable(
                android.content.res.ColorStateList.valueOf(Color.argb(90, 255, 255, 255)),
                new SlantDrawable(selected ? ACCENT : Color.rgb(44, 42, 50), lean), null));
        b.setTextColor(selected ? Color.BLACK : Color.WHITE);
        b.setTypeface(android.graphics.Typeface.DEFAULT, android.graphics.Typeface.BOLD_ITALIC);
        b.setGravity(Gravity.CENTER);
        b.setPadding(Math.round(22 * density), Math.round(6 * density),
                Math.round(18 * density), Math.round(6 * density));
        b.setAllCaps(true);
        b.setStateListAnimator(null);
    }

    private static final class SlantDrawable extends android.graphics.drawable.Drawable {
        private final android.graphics.Paint paint =
                new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
        private final android.graphics.Path path = new android.graphics.Path();
        private final int lean;

        SlantDrawable(int color, int lean) {
            paint.setColor(color);
            this.lean = lean;
        }

        @Override
        public void draw(android.graphics.Canvas canvas) {
            android.graphics.Rect r = getBounds();
            path.reset();
            path.moveTo(r.left + lean, r.top);
            path.lineTo(r.right, r.top);
            path.lineTo(r.right - lean, r.bottom);
            path.lineTo(r.left, r.bottom);
            path.close();
            canvas.drawPath(path, paint);
        }

        @Override
        public void setAlpha(int alpha) {
            paint.setAlpha(alpha);
        }

        @Override
        public void setColorFilter(android.graphics.ColorFilter filter) {
            paint.setColorFilter(filter);
        }

        @Override
        public int getOpacity() {
            return android.graphics.PixelFormat.TRANSLUCENT;
        }
    }
}
