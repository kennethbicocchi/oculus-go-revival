package org.gorevival.openxr;

import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

/** Broker discovery only. The Khronos loader opens the runtime in the client process. */
public final class RuntimeService extends Service {
    @Override public IBinder onBind(Intent intent) { return null; }
}
