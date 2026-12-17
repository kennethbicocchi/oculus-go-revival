package org.chromium.components.webxr;

import android.graphics.SurfaceTexture;
import android.os.Handler;
import android.os.HandlerThread;
import android.view.Surface;
import java.util.concurrent.Semaphore;
import java.util.concurrent.TimeUnit;

// Construct, latch and close on the GL thread. Only a notification crosses
// the UI thread. The producer never queues a second outstanding frame.
final class FramePipe implements SurfaceTexture.OnFrameAvailableListener {
    private final SurfaceTexture texture;
    private final Surface producer;
    private final HandlerThread events = new HandlerThread("Frame arrival");
    private final Semaphore ready = new Semaphore(0);

    FramePipe(int name, int width, int height) {
        texture = new SurfaceTexture(name);
        texture.setDefaultBufferSize(width, height);
        events.start();
        texture.setOnFrameAvailableListener(this, new Handler(events.getLooper()));
        producer = new Surface(texture);
    }

    Surface producer() { return producer; }

    @Override public void onFrameAvailable(SurfaceTexture t) { ready.release(); }

    boolean latch(float[] transform) {
        try {
            if (!ready.tryAcquire(250, TimeUnit.MILLISECONDS)) return false;
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            return false;
        }
        texture.updateTexImage();
        texture.getTransformMatrix(transform);
        return true;
    }

    void close() {
        texture.setOnFrameAvailableListener(null);
        events.quitSafely();
        producer.release();
        texture.release();
    }
}
