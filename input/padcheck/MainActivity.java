package org.gorevival.padcheck;

import android.app.Activity;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.os.Bundle;
import android.os.Vibrator;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import java.io.FileDescriptor;
import java.io.PrintWriter;
import java.util.Locale;

// Only handles this bridge's named gamepads. Vibration uses InputDevice,
// never the default vibrator. A synthetic device has no physical motors.
public final class MainActivity extends Activity {
    private String device = "Waiting for Go Sony gamepad", key = "";
    private int frames, pulses;
    private boolean fixture, haptics;
    private float x, y, z, w = 1;
    private View display;
    private final Paint pen = new Paint(Paint.ANTI_ALIAS_FLAG);

    private String status() {
        return String.format(Locale.US,
            "%s   q=(%.3f, %.3f, %.3f, %.3f)   %s", device, x, y, z, w, key);
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        display = new View(this) {
            @Override protected void onDraw(Canvas c) {
                c.drawColor(Color.rgb(16, 28, 38));
                float width = getWidth(), height = getHeight();
                float radius = 0.29f * Math.min(width, height);
                float cx = width / 2, cy = height / 2;
                pen.setTextSize(Math.min(0.024f * width, 0.05f * height));
                pen.setTextAlign(Paint.Align.CENTER);
                pen.setStyle(Paint.Style.FILL);
                pen.setColor(Color.WHITE);
                c.drawText(status(), cx, height * 0.1f, pen);
                c.drawText("Click touchpad to center. Press Cross to check button A.", cx, height * 0.94f, pen);
                pen.setStyle(Paint.Style.STROKE);
                pen.setStrokeWidth(3);
                pen.setColor(Color.rgb(81, 111, 124));
                c.drawCircle(cx, cy, radius, pen);
                c.drawLine(cx - radius, cy, cx + radius, cy, pen);
                c.drawLine(cx, cy - radius, cx, cy + radius, pen);
                // Orthographic projection of the rotated forward (-Z) ray.
                float px = cx - 2 * radius * (x*z + y*w);
                float py = cy - 2 * radius * (y*z - x*w);
                pen.setColor(2 * (x*x + y*y) <= 1 ? 0xff78edbb : 0xffffbd66);
                pen.setStyle(Paint.Style.FILL);
                c.drawCircle(px, py, radius * 0.06f, pen);
            }
        };
        setContentView(display);
    }

    private boolean accept(InputDevice d) {
        if (d == null || !d.supportsSource(InputDevice.SOURCE_JOYSTICK)) return false;
        String name = d.getName();
        if (!name.equals("Go Sony test") && !name.equals("Go Sony DS4")
                && !name.equals("Go Sony DualSense")) return false;
        device = name;
        haptics = d.getVibrator().hasVibrator();
        return true;
    }

    private void pulse(InputDevice d) {
        if (!haptics) return;
        Vibrator v = d.getVibrator();
        v.vibrate(90);
        pulses++;
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        InputDevice d = e.getDevice();
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK) || !accept(d))
            return super.dispatchGenericMotionEvent(e);
        frames++;
        x = e.getAxisValue(MotionEvent.AXIS_RX);
        y = e.getAxisValue(MotionEvent.AXIS_RY);
        z = e.getAxisValue(MotionEvent.AXIS_RUDDER);
        w = e.getAxisValue(MotionEvent.AXIS_WHEEL);
        if (device.equals("Go Sony test") && !fixture && Math.abs(x - .5f) < .001f
                && Math.abs(y + .5f) < .001f && Math.abs(z - .5f) < .001f && Math.abs(w - .5f) < .001f) {
            fixture = true;
            pulse(d);
        }
        display.invalidate();
        return true;
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (!accept(e.getDevice())) return super.dispatchKeyEvent(e);
        key = KeyEvent.keyCodeToString(e.getKeyCode()).replace("KEYCODE_BUTTON_", "");
        if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0
                && e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_A) pulse(e.getDevice());
        display.invalidate();
        return true;
    }

    @Override public void dump(String prefix, FileDescriptor fd, PrintWriter writer, String[] args) {
        writer.println(prefix + "PadCheck frames=" + frames + " fixture=" + fixture
                + " vibrator=" + haptics + " requests=" + pulses + " " + status());
    }
}
