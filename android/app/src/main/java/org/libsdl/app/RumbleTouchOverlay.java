package org.libsdl.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;

/**
 * On-screen controls, shown only when no physical gamepad is connected.
 *
 * Drawn here rather than in the renderer: this way it sits at panel resolution
 * instead of the emulated 512x216, hit-testing is in the same coordinates as the
 * drawing, and none of it touches the PSX graphics pipeline.
 *
 * The button mask handed to native is active-low in PSX bit order, matching what
 * the pad itself produces, so the native side needs no translation.
 */
public class RumbleTouchOverlay extends View {

    // PSX button bits. Same order as RAW_BTN_* in namespace_Gamepad.h.
    private static final int BTN_SELECT   = 0x0001;
    private static final int BTN_START    = 0x0008;
    private static final int BTN_UP       = 0x0010;
    private static final int BTN_RIGHT    = 0x0020;
    private static final int BTN_DOWN     = 0x0040;
    private static final int BTN_LEFT     = 0x0080;
    private static final int BTN_L2       = 0x0100;
    private static final int BTN_R2       = 0x0200;
    private static final int BTN_L1       = 0x0400;
    private static final int BTN_R1       = 0x0800;
    private static final int BTN_TRIANGLE = 0x1000;
    private static final int BTN_CIRCLE   = 0x2000;
    private static final int BTN_CROSS    = 0x4000;
    private static final int BTN_SQUARE   = 0x8000;

    private static final int ALL_RELEASED = 0xFFFF;

    /** Not a pad button: opens the port's settings list. Gamepad use only. */
    private static final int BTN_MENU = 0;

    static final String[] HAPTIC_NAMES = { "Mati", "Ringan", "Sedang", "Kuat" };
    private static final int[] HAPTIC_MS = { 0, 15, 28, 45 };
    private static final int[] HAPTIC_AMPLITUDE = { 0, 70, 150, 255 };

    static int hapticLevel(Context context) {
        return context.getSharedPreferences("haptic", Context.MODE_PRIVATE)
                .getInt("level", 2);
    }

    static void setHapticLevel(Context context, int level) {
        context.getSharedPreferences("haptic", Context.MODE_PRIVATE)
                .edit().putInt("level", level).apply();
    }

    /** One short buzz at the chosen strength. */
    @SuppressWarnings("deprecation")
    static void buzz(Context context) {
        final int level = hapticLevel(context);
        final android.os.Vibrator v =
                (android.os.Vibrator) context.getSystemService(Context.VIBRATOR_SERVICE);
        if (level <= 0 || level >= HAPTIC_MS.length || v == null || !v.hasVibrator()) {
            return;
        }
        if (android.os.Build.VERSION.SDK_INT >= 26) {
            v.vibrate(android.os.VibrationEffect.createOneShot(HAPTIC_MS[level],
                    v.hasAmplitudeControl() ? HAPTIC_AMPLITUDE[level]
                            : android.os.VibrationEffect.DEFAULT_AMPLITUDE));
        } else {
            v.vibrate(HAPTIC_MS[level]);
        }
    }
    private static final int[] SHOCK_AMPLITUDE = { 0, 80, 160, 255 };

    /** Strength of the hit/crash vibration, same names as HAPTIC_NAMES. */
    static int shockLevel(Context context) {
        return context.getSharedPreferences("haptic", Context.MODE_PRIVATE)
                .getInt("shock", 2);
    }

    static void setShockLevel(Context context, int level) {
        context.getSharedPreferences("haptic", Context.MODE_PRIVATE)
                .edit().putInt("shock", level).apply();
    }

    /** Vibrates for ms at the chosen shock strength; scale is the game's 0..1. */
    @SuppressWarnings("deprecation")
    static void shock(Context context, float scale, int ms) {
        final int level = shockLevel(context);
        final android.os.Vibrator v =
                (android.os.Vibrator) context.getSystemService(Context.VIBRATOR_SERVICE);
        if (level <= 0 || level >= SHOCK_AMPLITUDE.length || v == null || !v.hasVibrator()) {
            return;
        }
        if (android.os.Build.VERSION.SDK_INT >= 26 && v.hasAmplitudeControl()) {
            v.vibrate(android.os.VibrationEffect.createOneShot(ms,
                    Math.max(1, Math.round(SHOCK_AMPLITUDE[level] * scale))));
        } else {
            // No amplitude control: strength can only be expressed as length.
            v.vibrate(Math.max(10, ms * level / 3));
        }
    }

    private boolean menuOnly = false;

    static boolean menuButtonWithPad(Context context) {
        return context.getSharedPreferences("pad_ui", Context.MODE_PRIVATE)
                .getBoolean("menu_button", true);
    }

    static void setMenuButtonWithPad(Context context, boolean on) {
        context.getSharedPreferences("pad_ui", Context.MODE_PRIVATE)
                .edit().putBoolean("menu_button", on).apply();
    }

    public void setMenuOnly(boolean only) {
        if (only == menuOnly) {
            return;
        }
        release(-1);
        menuOnly = only;
        push();
        invalidate();
    }

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint label = new Paint(Paint.ANTI_ALIAS_FLAG);

    /** A round button: centre, radius, the bit it presses and its caption. */
    private static final class Btn {
        float cx, cy, r;
        final int bit;
        final String caption;
        int pointerId = -1;
        /** Also pressed by the thumb that is holding X. */
        boolean slid;

        boolean down() {
            return pointerId >= 0 || slid;
        }

        Btn(int bit, String caption) {
            this.bit = bit;
            this.caption = caption;
        }

        boolean contains(float x, float y) {
            final float dx = x - cx;
            final float dy = y - cy;
            // Generous hit area: fingers are imprecise and the art is small.
            final float hit = r * 1.35f;
            return (dx * dx + dy * dy) <= (hit * hit);
        }
    }

    private final Btn[] buttons = {
        new Btn(BTN_CROSS,    "X"),      // accelerate
        new Btn(BTN_SQUARE,   "□"), // brake
        new Btn(BTN_CIRCLE,   "O"),      // fire
        new Btn(BTN_TRIANGLE, "△"), // look back
        new Btn(BTN_L1,       "L1"),     // hop
        new Btn(BTN_R1,       "R1"),     // hop
        new Btn(BTN_L2,       "L2"),
        new Btn(BTN_R2,       "R2"),
        new Btn(BTN_START,    "START"),
        new Btn(BTN_SELECT,   "SELECT"),
    };

    // Analog stick.
    private float stickCx, stickCy, stickR, knobR;
    private int stickPointerId = -1;
    private float knobX, knobY;

    private int lastMask = ALL_RELEASED;
    private int lastX = 0;
    private int lastY = 0;

    private static final String PREFS = "touch_layout";
    private boolean editMode = false;
    private int dragId = -1;
    private Btn dragBtn; // null while dragging the stick
    private float dragDx, dragDy;

    /** Full-screen layout editor: drag anything, then save or reset. */
    public static void showEditor(Context context) {
        final android.app.Dialog dialog = new android.app.Dialog(context,
                android.R.style.Theme_Black_NoTitleBar_Fullscreen);
        final RumbleTouchOverlay view = new RumbleTouchOverlay(context);
        view.editMode = true;
        view.raceMode = true; // show every button

        final android.widget.LinearLayout bar = new android.widget.LinearLayout(context);
        final String[] names = { "Simpan", "Reset", "Batal" };
        final String[] english = { "Save", "Reset", "Cancel" };
        float density = context.getResources().getDisplayMetrics().density;
        for (int i = 0; i < names.length; i++) {
            final String name = names[i];
            final android.widget.Button button = new android.widget.Button(context);
            button.setText(RumbleUi.t(context, english[i], name));
            RumbleUi.slant(button, name.equals("Simpan"));
            button.setOnClickListener(v -> {
                if (name.equals("Reset")) {
                    view.resetLayout();
                    return;
                }
                if (name.equals("Simpan")) {
                    view.saveLayout();
                }
                dialog.dismiss();
            });
            android.widget.LinearLayout.LayoutParams params =
                    new android.widget.LinearLayout.LayoutParams(
                            Math.round(130 * density), Math.round(48 * density));
            params.setMargins(Math.round(5 * density), 0, Math.round(5 * density), 0);
            bar.addView(button, params);
        }

        final android.widget.FrameLayout root = new android.widget.FrameLayout(context);
        root.addView(view);
        root.addView(bar, new android.widget.FrameLayout.LayoutParams(
                android.view.ViewGroup.LayoutParams.WRAP_CONTENT,
                android.view.ViewGroup.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.CENTER));
        dialog.setContentView(root);
        dialog.getWindow().getDecorView().setSystemUiVisibility(
                SYSTEM_UI_FLAG_FULLSCREEN | SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        dialog.show();
    }

    private android.content.SharedPreferences prefs() {
        return getContext().getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    /** Positions are stored as fractions so they survive a size change. */
    private void loadLayout(int w, int h) {
        final android.content.SharedPreferences p = prefs();
        stickCx = p.getFloat("stick_x", stickCx / w) * w;
        stickCy = p.getFloat("stick_y", stickCy / h) * h;
        knobX = stickCx;
        knobY = stickCy;
        for (Btn b : buttons) {
            b.cx = p.getFloat(b.bit + "_x", b.cx / w) * w;
            b.cy = p.getFloat(b.bit + "_y", b.cy / h) * h;
        }
    }

    private void saveLayout() {
        final float w = getWidth();
        final float h = getHeight();
        if (w <= 0 || h <= 0) {
            return;
        }
        final android.content.SharedPreferences.Editor e = prefs().edit();
        e.putFloat("stick_x", stickCx / w).putFloat("stick_y", stickCy / h);
        for (Btn b : buttons) {
            e.putFloat(b.bit + "_x", b.cx / w).putFloat(b.bit + "_y", b.cy / h);
        }
        e.apply();
    }

    private void resetLayout() {
        prefs().edit().clear().apply();
        layoutControls(getWidth(), getHeight());
        invalidate();
    }

    private void drag(MotionEvent event) {
        final int action = event.getActionMasked();
        final int index = event.getActionIndex();

        if (action == MotionEvent.ACTION_DOWN) {
            final float x = event.getX(index);
            final float y = event.getY(index);
            dragBtn = null;
            for (Btn b : buttons) {
                if (b.contains(x, y)) {
                    dragBtn = b;
                    break;
                }
            }
            final boolean onStick = Math.hypot(x - stickCx, y - stickCy) <= stickR;
            if (dragBtn == null && !onStick) {
                return;
            }
            dragId = event.getPointerId(index);
            dragDx = (dragBtn != null ? dragBtn.cx : stickCx) - x;
            dragDy = (dragBtn != null ? dragBtn.cy : stickCy) - y;
        } else if (action == MotionEvent.ACTION_MOVE && dragId >= 0) {
            final int i = event.findPointerIndex(dragId);
            if (i < 0) {
                return;
            }
            final float x = Math.max(0, Math.min(getWidth(), event.getX(i) + dragDx));
            final float y = Math.max(0, Math.min(getHeight(), event.getY(i) + dragDy));
            if (dragBtn != null) {
                dragBtn.cx = x;
                dragBtn.cy = y;
            } else {
                stickCx = knobX = x;
                stickCy = knobY = y;
            }
            invalidate();
        } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
            dragId = -1;
        }
    }

    public RumbleTouchOverlay(Context context) {
        super(context);
        setFocusable(false);
        setClickable(false);

        fill.setStyle(Paint.Style.FILL);
        ring.setStyle(Paint.Style.STROKE);
        ring.setColor(Color.argb(150, 255, 255, 255));
        label.setColor(Color.argb(190, 255, 255, 255));
        label.setTextAlign(Paint.Align.CENTER);
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        layoutControls(w, h);
    }

    private void layoutControls(int w, int h) {
        // Scale everything off the short edge so the controls stay the same
        // physical size whatever the aspect ratio is.
        final float unit = Math.min(w, h);
        final float r = unit * 0.085f;

        ring.setStrokeWidth(Math.max(2f, unit * 0.005f));
        label.setTextSize(r * 0.72f);

        stickR = unit * 0.20f;
        knobR = stickR * 0.42f;
        // Default positions. Sideways distances are in short-edge units from the
        // left edge, right edge or centre, so they hold on any screen width.
        stickCx = unit * 0.269f;
        stickCy = h * 0.730f;
        knobX = stickCx;
        knobY = stickCy;

        place(BTN_L1, unit * 0.155f, h * 0.155f, r * 0.9f);
        place(BTN_L2, unit * 0.342f, h * 0.155f, r * 0.8f);
        place(BTN_R2, w - unit * 0.342f, h * 0.155f, r * 0.8f);
        place(BTN_R1, w - unit * 0.156f, h * 0.155f, r * 0.9f);
        place(BTN_MENU, w - unit * 0.127f, h * 0.054f, r * 0.72f);

        place(BTN_TRIANGLE, w - unit * 0.249f, h * 0.594f, r);
        place(BTN_SQUARE,   w - unit * 0.406f, h * 0.752f, r);
        place(BTN_CIRCLE,   w - unit * 0.092f, h * 0.752f, r);
        place(BTN_CROSS,    w - unit * 0.249f, h * 0.908f, r);

        place(BTN_SELECT, w * 0.5f - unit * 0.198f, h * 0.920f, r * 0.72f);
        place(BTN_START,  w * 0.5f + unit * 0.237f, h * 0.920f, r * 0.72f);

        loadLayout(w, h);
    }

    private boolean raceMode = true; // NR Engine belum memberi tahu kapan balapan
    private boolean onMainMenu = false;

    public void setOnMainMenu(boolean main) {
        if (main == onMainMenu) {
            return;
        }
        release(-1);
        onMainMenu = main;
        push();
        invalidate();
    }

    /** Menus only need the stick, X, triangle and START. */
    private boolean isShown(Btn b) {
        if (editMode) {
            return true;
        }
        // MENU belongs to the main menu and character select, never gameplay.
        if (b.bit == BTN_MENU) {
            return onMainMenu;
        }
        if (menuOnly) {
            return false;
        }
        return raceMode || b.bit == BTN_CROSS || b.bit == BTN_TRIANGLE || b.bit == BTN_START;
    }

    public void setRaceMode(boolean race) {
        if (race == raceMode) {
            return;
        }
        raceMode = race;
        for (Btn b : buttons) {
            if (!isShown(b)) {
                b.pointerId = -1;
                b.slid = false;
            }
        }
        push();
        invalidate();
    }

    private void place(int bit, float cx, float cy, float r) {
        for (Btn b : buttons) {
            if (b.bit == bit) {
                b.cx = cx;
                b.cy = cy;
                b.r = r;
                return;
            }
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);

        if (!menuOnly) {
            drawStick(canvas);
        }

        for (Btn b : buttons) {
            if (isShown(b)) {
                drawButton(canvas, b);
            }
        }
    }

    /** Dark well with an orange rim and arrows, and a shaded orange knob. */
    private void drawStick(Canvas canvas) {
        final boolean held = stickPointerId >= 0;
        final float stroke = ring.getStrokeWidth();

        fill.setColor(Color.argb(105, 20, 18, 28));
        canvas.drawCircle(stickCx, stickCy, stickR, fill);
        ring.setColor(Color.argb(210, 255, 150, 60));
        ring.setStrokeWidth(stroke * 2.2f);
        canvas.drawCircle(stickCx, stickCy, stickR, ring);
        ring.setColor(Color.argb(80, 255, 255, 255));
        ring.setStrokeWidth(stroke);
        canvas.drawCircle(stickCx, stickCy, stickR * 0.62f, ring);

        // Four arrows, one path turned a quarter at a time.
        final android.graphics.Path arrow = new android.graphics.Path();
        arrow.moveTo(stickCx, stickCy - stickR * 0.90f);
        arrow.lineTo(stickCx + stickR * 0.11f, stickCy - stickR * 0.74f);
        arrow.lineTo(stickCx - stickR * 0.11f, stickCy - stickR * 0.74f);
        arrow.close();
        fill.setColor(Color.argb(200, 255, 190, 110));
        for (int i = 0; i < 4; i++) {
            canvas.drawPath(arrow, fill);
            canvas.rotate(90f, stickCx, stickCy);
        }

        fill.setColor(Color.WHITE); // full alpha for the shader
        fill.setShader(new android.graphics.RadialGradient(
                knobX - knobR * 0.3f, knobY - knobR * 0.3f, knobR * 1.4f,
                held ? Color.rgb(255, 220, 150) : Color.rgb(255, 180, 90),
                held ? Color.rgb(230, 110, 20) : Color.rgb(150, 70, 20),
                android.graphics.Shader.TileMode.CLAMP));
        canvas.drawCircle(knobX, knobY, knobR, fill);
        fill.setShader(null);

        ring.setColor(Color.argb(230, 255, 255, 255));
        ring.setStrokeWidth(stroke * 1.4f);
        canvas.drawCircle(knobX, knobY, knobR, ring);
        canvas.drawCircle(knobX, knobY, knobR * 0.55f, ring);

        ring.setStrokeWidth(stroke);
        ring.setColor(Color.argb(150, 255, 255, 255));
    }

    /** PlayStation colours for the face buttons, orange for the rest. */
    private static int tint(int bit) {
        switch (bit) {
        case BTN_CROSS:    return Color.rgb(110, 165, 255);
        case BTN_CIRCLE:   return Color.rgb(255, 100, 100);
        case BTN_SQUARE:   return Color.rgb(240, 130, 215);
        case BTN_TRIANGLE: return Color.rgb(80, 220, 160);
        default:           return Color.rgb(255, 150, 60);
        }
    }

    private void drawButton(Canvas canvas, Btn b) {
        final boolean down = b.down();
        final int color = tint(b.bit);
        final boolean face = b.bit == BTN_CROSS || b.bit == BTN_CIRCLE
                || b.bit == BTN_SQUARE || b.bit == BTN_TRIANGLE;
        final boolean small = b.bit == BTN_START || b.bit == BTN_SELECT
                || b.bit == BTN_MENU;

        // Round face buttons; pills for shoulders and START/SELECT.
        final float halfW = face ? b.r : b.r * (small ? 1.45f : 1.15f);
        final float halfH = face ? b.r : b.r * (small ? 0.62f : 0.72f);
        final float corner = halfH;
        final android.graphics.RectF box = new android.graphics.RectF(
                b.cx - halfW, b.cy - halfH, b.cx + halfW, b.cy + halfH);

        fill.setColor(down ? (color & 0x00FFFFFF) | 0xC8000000 : Color.argb(105, 20, 18, 28));
        canvas.drawRoundRect(box, corner, corner, fill);

        final float stroke = ring.getStrokeWidth();
        ring.setColor((color & 0x00FFFFFF) | (down ? 0xFF000000 : 0xC0000000));
        ring.setStrokeWidth(stroke * 1.6f);
        canvas.drawRoundRect(box, corner, corner, ring);

        ring.setColor(down ? Color.WHITE : color);
        ring.setStrokeWidth(stroke * 2.2f);
        ring.setStrokeJoin(Paint.Join.ROUND);
        ring.setStrokeCap(Paint.Cap.ROUND);

        // Symbols are drawn as shapes so they do not depend on the phone's font.
        final float d = b.r * 0.36f;
        if (b.bit == BTN_CROSS) {
            canvas.drawLine(b.cx - d, b.cy - d, b.cx + d, b.cy + d, ring);
            canvas.drawLine(b.cx - d, b.cy + d, b.cx + d, b.cy - d, ring);
        } else if (b.bit == BTN_CIRCLE) {
            canvas.drawCircle(b.cx, b.cy, d * 1.15f, ring);
        } else if (b.bit == BTN_SQUARE) {
            canvas.drawRect(b.cx - d, b.cy - d, b.cx + d, b.cy + d, ring);
        } else if (b.bit == BTN_TRIANGLE) {
            final android.graphics.Path path = new android.graphics.Path();
            path.moveTo(b.cx, b.cy - d * 1.25f);
            path.lineTo(b.cx + d * 1.15f, b.cy + d * 0.8f);
            path.lineTo(b.cx - d * 1.15f, b.cy + d * 0.8f);
            path.close();
            canvas.drawPath(path, ring);
        } else {
            final float size = label.getTextSize();
            label.setTextSize(small ? size * 0.7f : size);
            label.setColor(Color.WHITE);
            label.setFakeBoldText(true);
            final Paint.FontMetrics fm = label.getFontMetrics();
            canvas.drawText(b.caption, b.cx, b.cy - (fm.ascent + fm.descent) * 0.5f, label);
            label.setTextSize(size);
        }

        // Restore the shared paint for the stick.
        ring.setStrokeWidth(stroke);
        ring.setColor(Color.argb(150, 255, 255, 255));
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (editMode) {
            drag(event);
            return true;
        }

        final int action = event.getActionMasked();

        // Leave every other touch alone while only MENU is showing.
        if (menuOnly && action == MotionEvent.ACTION_DOWN) {
            boolean hit = false;
            for (Btn b : buttons) {
                hit |= b.bit == BTN_MENU && b.contains(event.getX(), event.getY());
            }
            if (!hit) {
                return false;
            }
        }

        switch (action) {
        case MotionEvent.ACTION_DOWN:
        case MotionEvent.ACTION_POINTER_DOWN: {
            final int index = event.getActionIndex();
            claim(event.getPointerId(index), event.getX(index), event.getY(index));
            break;
        }

        case MotionEvent.ACTION_MOVE: {
            for (int i = 0; i < event.getPointerCount(); i++) {
                final int id = event.getPointerId(i);
                if (id == stickPointerId) {
                    moveStick(event.getX(i), event.getY(i));
                } else if (!isClaimed(id)) {
                    // A finger that is down but owns nothing. Normally that
                    // cannot happen, because ACTION_DOWN claims it -- but a
                    // cancelled gesture releases every button while the fingers
                    // are still on the glass, and Android will not send another
                    // ACTION_DOWN for a finger that never left. Without this the
                    // held accelerator stays released until the player lifts
                    // their thumb and presses again, which is seconds of a kart
                    // that will not move with the gas held down.
                    claim(id, event.getX(i), event.getY(i));
                }
            }
            updateSlide(event);
            break;
        }

        case MotionEvent.ACTION_UP:
        case MotionEvent.ACTION_POINTER_UP:
        case MotionEvent.ACTION_CANCEL: {
            final int id = (action == MotionEvent.ACTION_CANCEL)
                    ? -1 : event.getPointerId(event.getActionIndex());

            if (action == MotionEvent.ACTION_CANCEL) {
                android.util.Log.i("CTR-DS", "touch gesture cancelled with "
                        + event.getPointerCount() + " pointer(s) still down");
            }

            release(id);
            break;
        }

        default:
            break;
        }

        push();
        invalidate();
        return true;
    }

    private void claim(int pointerId, float x, float y) {
        for (Btn b : buttons) {
            if (isShown(b) && b.pointerId < 0 && b.contains(x, y)) {
                b.pointerId = pointerId;
                buzz(getContext());
                if (b.bit == BTN_MENU) {
                    // Same path as Android's Back, which native turns into the menu.
                    SDLActivity.onNativeKeyDown(android.view.KeyEvent.KEYCODE_BACK);
                    SDLActivity.onNativeKeyUp(android.view.KeyEvent.KEYCODE_BACK);
                }
                return;
            }
        }

        // Anything in the lower-left quadrant that missed a button grabs the
        // stick, so the thumb does not have to find the well exactly.
        if (!menuOnly && stickPointerId < 0 && (Math.hypot(x - stickCx, y - stickCy) <= stickR * 1.2f
                || (x < getWidth() * 0.5f && y > getHeight() * 0.35f))) {
            stickPointerId = pointerId;
            moveStick(x, y);
        }
    }

    /**
     * The thumb holding X can roll or slide onto another face button and press
     * both, so firing does not mean letting go of the gas.
     */
    private void updateSlide(MotionEvent event) {
        int index = -1;
        for (Btn b : buttons) {
            if (b.bit == BTN_CROSS && b.pointerId >= 0) {
                index = event.findPointerIndex(b.pointerId);
            }
        }

        for (Btn b : buttons) {
            final boolean other = b.bit == BTN_CIRCLE || b.bit == BTN_SQUARE
                    || b.bit == BTN_TRIANGLE;
            final boolean was = b.slid;
            b.slid = other && index >= 0 && isShown(b)
                    && b.contains(event.getX(index), event.getY(index));
            if (b.slid && !was) {
                buzz(getContext());
            }
        }
    }

    /** Whether this pointer currently owns a button or the stick. */
    private boolean isClaimed(int pointerId) {
        if (pointerId == stickPointerId) {
            return true;
        }

        for (Btn b : buttons) {
            if (b.pointerId == pointerId) {
                return true;
            }
        }

        return false;
    }

    private void release(int pointerId) {
        for (Btn b : buttons) {
            // Lifting the X thumb drops whatever it had slid onto.
            if (pointerId < 0 || (b.bit == BTN_CROSS && b.pointerId == pointerId)) {
                for (Btn other : buttons) {
                    other.slid = false;
                }
            }
        }

        for (Btn b : buttons) {
            if (pointerId < 0 || b.pointerId == pointerId) {
                b.pointerId = -1;
            }
        }

        if (pointerId < 0 || stickPointerId == pointerId) {
            stickPointerId = -1;
            knobX = stickCx;
            knobY = stickCy;
        }
    }

    private void moveStick(float x, float y) {
        float dx = x - stickCx;
        float dy = y - stickCy;

        final float len = (float) Math.sqrt(dx * dx + dy * dy);
        if (len > stickR) {
            dx = dx / len * stickR;
            dy = dy / len * stickR;
        }

        knobX = stickCx + dx;
        knobY = stickCy + dy;
    }

    /** Current state to native, only when it actually changed. */
    private void push() {
        int mask = ALL_RELEASED;

        for (Btn b : buttons) {
            if (b.down()) {
                mask &= ~b.bit;
            }
        }

        int ax = 0;
        int ay = 0;

        if (stickPointerId >= 0 && stickR > 0f) {
            final float nx = (knobX - stickCx) / stickR;
            final float ny = (knobY - stickCy) / stickR;

            ax = (int) (nx * 32767f);
            ay = (int) (ny * 32767f);

            // Also drive the d-pad: menus read it, and it is the path both
            // steering modes already go through.
            final float dead = 0.45f;
            if (nx < -dead) mask &= ~BTN_LEFT;
            if (nx >  dead) mask &= ~BTN_RIGHT;
            if (ny < -dead) mask &= ~BTN_UP;
            if (ny >  dead) mask &= ~BTN_DOWN;
        }

        if (mask != lastMask || ax != lastX || ay != lastY) {
            lastMask = mask;
            lastX = ax;
            lastY = ay;

            try {
                GameActivity.nativeTouchInput(mask, ax, ay);
            } catch (UnsatisfiedLinkError e) {
                // Native not loaded yet; the next event will carry the state.
            }
        }
    }
}
