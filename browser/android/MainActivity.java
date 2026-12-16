package org.oculusgorevival.webxr;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

public final class MainActivity extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        startService(new Intent(this, ProbeService.class));
        finish();
    }
}
