package org.gothic3.android;

import android.app.NativeActivity;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

/** The engine (NativeActivity) over the whole screen: no status bar, no navigation buttons (a swipe from the
 *  edge shows them for a moment), drawn under the cut-out of the camera too. */
public class GameActivity extends NativeActivity {
  @Override
  protected void onCreate(Bundle state) {
    super.onCreate(state);
    fullScreen(getWindow());
    }

  @Override
  public void onWindowFocusChanged(boolean focus) {
    super.onWindowFocusChanged(focus);
    if(focus)
      hideBars(getWindow());
    }

  /** Over the whole screen, also under the cut-out of the camera (the launcher uses it too) */
  static void fullScreen(Window w) {
    if(Build.VERSION.SDK_INT >= 28) {
      WindowManager.LayoutParams lp = w.getAttributes();
      lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
      w.setAttributes(lp);
      }
    hideBars(w);
    }

  @SuppressWarnings("deprecation")
  static void hideBars(Window w) {
    View decor = w.getDecorView();
    if(Build.VERSION.SDK_INT >= 30) {
      w.setDecorFitsSystemWindows(false);
      WindowInsetsController c = decor.getWindowInsetsController();
      if(c != null) {
        c.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
      } else {
      decor.setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN |
                                  View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE |
                                  View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
      }
    }
  }
