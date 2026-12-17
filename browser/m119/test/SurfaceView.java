package android.view;

import android.content.Context;

public class SurfaceView extends View implements SurfaceHolder {
    private final Thread mUiThread = Thread.currentThread();
    public Callback callback;
    public Surface surface;

    public SurfaceView(Context context) {}

    public SurfaceHolder getHolder() { return this; }
    public void addCallback(Callback callback) { this.callback = callback; }
    public Surface getSurface() {
        if (Thread.currentThread() != mUiThread) throw new AssertionError("Off-thread UI read");
        if (surface == null) throw new AssertionError("Read outside surface lifetime");
        return surface;
    }
}
