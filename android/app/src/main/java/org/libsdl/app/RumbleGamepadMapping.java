package org.libsdl.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.widget.Toast;

/** Remaps gamepad buttons that Android reports as key events. */
final class RumbleGamepadMapping {
    private static final String PREFS = "RumblePadMap";
    private static final int[] TARGETS = {
        KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B,
        KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_BUTTON_Y,
        KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1,
        KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2,
        KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_BUTTON_SELECT,
    };
    private static final String[] NAMES = {
        "A", "B", "X", "Y", "L1", "R1", "L2", "R2", "START", "SELECT"
    };

    private static boolean fromPad(KeyEvent e) {
        return (e.getSource() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || KeyEvent.isGamepadButton(e.getKeyCode());
    }

    static KeyEvent remap(Context context, KeyEvent e) {
        if (!fromPad(e)) {
            return e;
        }
        int code = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                .getInt("k" + e.getKeyCode(), e.getKeyCode());
        if (code == e.getKeyCode()) {
            return e;
        }
        return new KeyEvent(e.getDownTime(), e.getEventTime(), e.getAction(), code,
                e.getRepeatCount(), e.getMetaState(), e.getDeviceId(), e.getScanCode(),
                e.getFlags(), e.getSource());
    }

    static void show(Activity activity) {
        ask(activity, 0, new java.util.HashMap<Integer, Integer>());
    }

    private static void ask(Activity activity, int step,
                            java.util.HashMap<Integer, Integer> map) {
        if (step >= TARGETS.length) {
            SharedPreferences.Editor ed =
                    activity.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().clear();
            for (java.util.Map.Entry<Integer, Integer> m : map.entrySet()) {
                ed.putInt("k" + m.getKey(), m.getValue());
            }
            ed.apply();
            Toast.makeText(activity, RumbleUi.t(activity, "Mapping saved", "Mapping disimpan"), Toast.LENGTH_SHORT).show();
            return;
        }

        AlertDialog dialog = new AlertDialog.Builder(activity)
                .setTitle(RumbleUi.t(activity, "Press the button for: ", "Tekan tombol untuk: ") + NAMES[step])
                .setMessage(RumbleUi.t(activity, "Press a button on the gamepad.", "Tekan tombol di gamepad."))
                .setPositiveButton(RumbleUi.t(activity, "Skip", "Lewati"), (d, w) -> ask(activity, step + 1, map))
                .setNegativeButton(RumbleUi.t(activity, "Cancel", "Batal"), null)
                .setNeutralButton("Reset", (d, w) -> activity
                        .getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                        .edit().clear().apply())
                .create();
        dialog.setOnKeyListener((d, keyCode, event) -> {
            if (!KeyEvent.isGamepadButton(keyCode)) {
                return false;
            }
            if (event.getAction() == KeyEvent.ACTION_UP && !map.containsKey(keyCode)) {
                map.put(keyCode, TARGETS[step]);
                d.dismiss();
                ask(activity, step + 1, map);
            }
            return true;
        });
        dialog.show();
    }
}
