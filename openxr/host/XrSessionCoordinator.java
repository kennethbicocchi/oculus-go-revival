package org.chromium.components.webxr;

// Stand-in for the browser process. Only exercise the patched Activity,
// API 25 loader and presentation through the installed runtime.
final class XrSessionCoordinator {
    private static Thread worker;

    static boolean hasActiveSession() { return true; }
    static void endActiveSession() {
        if (worker == null) return;
        // VrApi owns Activity-scoped receivers until xrDestroyInstance.
        // Finish before onStop removes the Activity and Android cleans up.
        stopSession();
        try {
            worker.join(750);
            if (worker.isAlive()) android.util.Log.e("PacificTest", "XR shutdown timed out");
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }
    static native void stopSession();
    static native void prepareSession();
    static native void render(XrHostActivity activity);

    static boolean onXrHostActivityReady(final XrHostActivity activity) {
        if (worker != null) return false;
        System.loadLibrary("hostcheck");
        prepareSession();
        worker = new Thread(new Runnable() {
            public void run() {
                render(activity);
                activity.runOnUiThread(new Runnable() {
                    public void run() {
                        worker = null;
                        if (!activity.isFinishing()) activity.finish();
                    }
                });
            }
        }, "Go XR test");
        worker.start();
        return true;
    }
}
