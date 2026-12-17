package org.oculusgorevival.webxr;

import android.app.IntentService;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.widget.Toast;
import java.io.IOException;

// IntentService keeps the short transfer alive when the browser takes focus.
// Android stops it when onHandleIntent returns, even if the page failed to load.
public final class ProbeService extends IntentService {
    public ProbeService() { super("GoWebXR"); }

    @Override protected void onHandleIntent(Intent ignored) {
        try (ProbeServer server = new ProbeServer()) {
            // On a cold boot VrShell can drop the first deep link while Home
            // waits for an account. Start the panel first, without a URL.
            startActivity(new Intent(Intent.ACTION_MAIN)
                    .setClassName("com.oculus.browser", "com.oculus.browser.WebVRActivity")
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            android.os.SystemClock.sleep(3500);  // worker thread only
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(server.url()))
                    .setClassName("com.oculus.os.vrbrowserlauncher", "com.oculus.os.vrbrowserlauncher.MainActivity")
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            if (!server.serve(name -> getAssets().open(name), 30000))
                message("Go WebXR timed out. Reopen the check to try again.");
        } catch (ActivityNotFoundException | SecurityException error) {
            message("Cannot open Oculus Browser on this headset.");
        } catch (IOException error) {
            message("Go WebXR could not serve the local page.");
        }
    }

    private void message(String text) {
        new Handler(Looper.getMainLooper()).post(() ->
                Toast.makeText(getApplicationContext(), text, Toast.LENGTH_LONG).show());
    }
}
