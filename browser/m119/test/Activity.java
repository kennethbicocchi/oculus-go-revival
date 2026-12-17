// Host-only stand-in. XrHostActivity itself is compiled against android.jar.
package android.app;

import android.content.Context;
import android.view.View;

public class Activity extends Context {
    public View content;
    public void setContentView(View view) { content = view; }
    public void finish() {}
    public void onCreate(android.os.Bundle state) {}
    public void onAttachedToWindow() {}
    protected void onResume() {}
    protected void onPause() {}
    protected void onDestroy() {}
}
