// Exercise the API 25 Activity bytecode on a host JVM with UI test doubles.
package org.chromium.components.webxr;

import android.view.Surface;
import android.view.SurfaceView;
import java.util.concurrent.FutureTask;

public class SurfaceCycle {
    private static void expect(XrHostActivity activity, Surface expected) throws Exception {
        FutureTask<Surface> task = new FutureTask<>(activity::goXrSurface);
        new Thread(task, "XR").start();
        if (task.get() != expected) throw new AssertionError("Wrong surface published");
    }

    public static void main(String[] args) throws Exception {
        XrHostActivity activity = new XrHostActivity();
        activity.onCreate(null);
        SurfaceView view = (SurfaceView) activity.content;
        expect(activity, null);
        view.surface = new Surface();
        view.callback.surfaceCreated(view);
        expect(activity, null);
        activity.onResume();
        expect(activity, view.surface);
        activity.onPause();
        expect(activity, null);
        view.surface = new Surface();
        view.callback.surfaceChanged(view, 1, 640, 480);
        expect(activity, null);
        activity.onResume();
        expect(activity, view.surface);
        view.callback.surfaceDestroyed(view);
        view.surface = null;
        expect(activity, null);
        activity.onPause();
        activity.onResume();
        expect(activity, null);
        view.surface = new Surface();
        view.callback.surfaceCreated(view);
        expect(activity, view.surface);
        view.surface = new Surface();
        view.callback.surfaceChanged(view, 1, 480, 640);
        expect(activity, view.surface);
        activity.onDestroy();
        expect(activity, null);
        System.out.println("Java surface handoff lifecycle passed.");
    }
}
