package org.gorevival.marlin;
import android.app.Activity;
import android.os.Bundle;
import android.widget.TextView;
public class Main extends Activity {
    static { System.loadLibrary("check"); }
    public static native int verify();
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        final TextView test=new TextView(this);
        setContentView(test);
        test.setText("Checking private Vulkan + GL interop");
        new Thread(() -> {
            final int r=verify();
            runOnUiThread(() -> test.setText("Interop status: "+r));
        }).start();
    }
}
