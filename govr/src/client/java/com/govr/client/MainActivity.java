package com.govr.client;

import java.nio.ByteBuffer;

/** NativeActivity shell: loads VrApi before the native client library. */
public class MainActivity extends android.app.NativeActivity {
  static {
    System.loadLibrary("vrapi");
    System.loadLibrary("govr");
  }

  public static void renderText(String text, int w, int h, ByteBuffer out) {
    PanelText.renderText(text, w, h, out);
  }
}
