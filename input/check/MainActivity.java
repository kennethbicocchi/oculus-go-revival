package org.gorevival.inputcheck;

import android.app.Activity;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.os.Bundle;
import android.text.InputType;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.FileDescriptor;
import java.io.PrintWriter;

// A local test target for Android 7.1 mouse dispatch. The green ring is drawn
// by this app, independent of the system pointer sprite.
public final class MainActivity extends Activity {
    private static final int ACCENT = 0xff78edbb;
    private LinearLayout layout;
    private TextView status;
    private EditText typing;
    private int x = -1, y, moves, clicks, scroll;
    private boolean down;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        final float density = getResources().getDisplayMetrics().density;
        final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
        ring.setStyle(Paint.Style.STROKE);

        layout = new LinearLayout(this) {
            @Override protected void dispatchDraw(Canvas canvas) {
                super.dispatchDraw(canvas);
                if (x < 0) return;
                ring.setColor(Color.BLACK);
                ring.setStrokeWidth(5 * density);
                canvas.drawCircle(x, y, 10 * density, ring);
                ring.setColor(down ? Color.WHITE : ACCENT);
                ring.setStrokeWidth(3 * density);
                canvas.drawCircle(x, y, 10 * density, ring);
            }
        };
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        layout.setBackgroundColor(0xff101c26);
        int pad = (int)(32 * density);
        layout.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("Go Input Check");
        title.setTextColor(Color.WHITE);
        title.setTextSize(28);
        title.setGravity(Gravity.CENTER);
        layout.addView(title);

        status = new TextView(this);
        status.setTextColor(ACCENT);
        status.setTextSize(18);
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, pad, 0, pad);
        status.setText("Move a mouse, click or scroll to test Android input.");
        layout.addView(status);

        typing = new EditText(this);
        typing.setSingleLine(true);
        typing.setHint("Type here with a hardware keyboard");
        typing.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        typing.setShowSoftInputOnFocus(false);
        typing.setSaveEnabled(false);
        typing.setGravity(Gravity.CENTER);
        layout.addView(typing);
        setContentView(layout);
        typing.requestFocus();
    }

    @Override protected void onPause() {
        typing.setText("");
        super.onPause();
    }

    private void observe(MotionEvent event) {
        if (!event.isFromSource(InputDevice.SOURCE_MOUSE)) return;
        x = Math.round(event.getX());
        y = Math.round(event.getY());
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_MOVE:
            case MotionEvent.ACTION_HOVER_MOVE: moves++; break;
            case MotionEvent.ACTION_DOWN: down = true; clicks++; break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL: down = false; break;
            case MotionEvent.ACTION_SCROLL:
                scroll += Math.round(event.getAxisValue(MotionEvent.AXIS_VSCROLL));
                break;
        }
        status.setText("Mouse " + x + ", " + y + (down ? "  •  pressed" : "")
                + "\nMoves " + moves + "     Clicks " + clicks + "     Scroll " + scroll);
        layout.invalidate();
    }

    @Override public void dump(String prefix, FileDescriptor fd, PrintWriter writer, String[] args) {
        writer.println(prefix + "InputCheck moves=" + moves + " clicks=" + clicks
                + " scroll=" + scroll + " pressed=" + down + " typed=" + typing.length());
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent event) {
        observe(event);
        return super.dispatchGenericMotionEvent(event);
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        observe(event);
        return super.dispatchTouchEvent(event);
    }
}
