// Run with app_process. The Oculus classes come from the Go's boot class path.
import java.lang.reflect.Method;
import java.util.Arrays;

public final class GoRemote {
    private static final int SCAN_MS = 500; // Same units and interval as SystemUX.

    static int run(Object controllers, boolean pair) throws Exception {
        Class<?> api = controllers.getClass();
        int[] types = (int[]) api.getMethod("getDeviceTypes").invoke(controllers);
        if (types == null || types.length == 0) {
            System.err.println("No device types from the Oculus remote service. Check Bluetooth and adb root.");
            return 1;
        }
        Method status = api.getMethod("getPairedDeviceStatus", int.class);
        Object state = null;
        for (int type : types) {
            state = status.invoke(controllers, type);
            System.out.println("Type " + type + " status: " + (state == null ? "unavailable" : state));
        }
        if (!pair) return 0;
        if (types.length != 1) {
            System.err.println("Expected one remote type on Go, got " + Arrays.toString(types));
            return 1;
        }
        if ("CONNECTED".equals(String.valueOf(state))) return 0;
        if (state != null && !"SEARCHING".equals(state.toString()) && !"DISABLED".equals(state.toString())) {
            System.err.println("Refusing to pair in this state. Check the remote battery and firmware.");
            return 1;
        }
        Method scan = api.getMethod("scanAndPairDevice", int.class, int.class);
        System.out.println("Hold Back and Oculus together on the Go remote until its LED flashes.");
        long start = System.nanoTime();
        for (int i = 0; i < 60 && System.nanoTime() - start < 30_000_000_000L; i++) {
            long before = System.nanoTime();
            String result = String.valueOf(scan.invoke(controllers, types[0], SCAN_MS));
            if ("SUCCESS".equals(result)) {
                System.out.println("Pairing succeeded. Status: " + status.invoke(controllers, types[0]));
                return 0;
            }
            if (!"TIMED_OUT".equals(result)) {
                System.err.println("Pairing failed: " + result);
                return 1;
            }
            long delay = SCAN_MS - (System.nanoTime() - before) / 1_000_000L;
            if (delay > 0) Thread.sleep(delay);
        }
        System.err.println("No Go remote found in 30 seconds.");
        return 1;
    }

    public static void main(String[] args) throws Exception {
        if (args.length != 1 || !("pair".equals(args[0]) || "status".equals(args[0]))) {
            throw new IllegalArgumentException("Expected status or pair");
        }
        Class.forName("android.os.Looper").getMethod("prepareMainLooper").invoke(null);
        Class<?> api = Class.forName("com.oculus.os.Controllers");
        Class<?> observer = Class.forName(api.getName() + "$ControllerStatusObserver");
        Object controllers = api.getConstructor(observer).newInstance((Object) null);
        // The framework posts its Binder connection to the main looper.
        // Waiting for getDeviceTypes() on that thread deadlocks until its timeout.
        new Thread(() -> {
            try {
                System.exit(run(controllers, "pair".equals(args[0])));
            } catch (Throwable e) {
                e.printStackTrace();
                System.exit(1);
            }
        }).start();
        Class.forName("android.os.Looper").getMethod("loop").invoke(null);
    }
}
