package org.labelqt.mobile;

import android.app.Activity;
import android.content.pm.ApplicationInfo;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.util.Log;
import android.view.Display;
import android.view.Window;
import android.view.WindowManager;

import java.io.File;

/** Activity-scoped window hint. All callbacks run on the Android UI thread. */
final class DisplayRefreshController implements DisplayManager.DisplayListener {
    private static final String TAG = "LabelQtRefresh";
    private static final float MAX_HZ = 120f;
    private final Activity activity;
    private final DisplayManager displays;
    private final boolean debuggable;
    private boolean active;
    private boolean systemDefault;
    private float requestedHz;

    DisplayRefreshController(Activity activity) {
        this.activity = activity;
        displays = activity.getSystemService(DisplayManager.class);
        debuggable = (activity.getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
    }

    void start() {
        if (active || displays == null)
            return;
        active = true;
        // ADB-only comparison on the same APK. Never read project data or incoming intents.
        systemDefault = debuggable && new File(activity.getCacheDir(), "labelqt-system-refresh").isFile();
        displays.registerDisplayListener(this, null);
        update();
    }

    void stop() {
        if (!active)
            return;
        active = false;
        displays.unregisterDisplayListener(this);
        request(0f);
    }

    @SuppressWarnings("deprecation")
    private void update() {
        if (!active)
            return;
        Display display = Build.VERSION.SDK_INT >= Build.VERSION_CODES.R
                ? activity.getDisplay() : activity.getWindowManager().getDefaultDisplay();
        if (display == null || !display.isValid()) {
            request(0f);
            return;
        }
        request(systemDefault ? 0f : preferredRate(display));
        if (debuggable)
            Log.i(TAG, "policy=" + (systemDefault ? "system" : "auto")
                    + " requestedHz=" + requestedHz + " reportedHz=" + display.getRefreshRate());
    }

    private static float preferredRate(Display display) {
        Display.Mode current = display.getMode();
        float best = 0f;
        for (Display.Mode mode : display.getSupportedModes()) {
            if (mode.getPhysicalWidth() != current.getPhysicalWidth()
                    || mode.getPhysicalHeight() != current.getPhysicalHeight())
                continue;
            float hz = mode.getRefreshRate();
            // Before Android 14 a window must request an advertised rate, not an arbitrary cap.
            if (Build.VERSION.SDK_INT >= 34)
                hz = Math.min(hz, MAX_HZ);
            if (hz > 60.5f && hz <= MAX_HZ + 0.01f)
                best = Math.max(best, hz);
        }
        return best;
    }

    private void request(float hz) {
        Window window = activity.getWindow();
        WindowManager.LayoutParams attrs = window.getAttributes();
        // Leave explicit modes and hints from other window owners alone.
        if (attrs.preferredRefreshRate != requestedHz) {
            requestedHz = 0f;
            return;
        }
        if (attrs.preferredDisplayModeId != 0)
            hz = 0f;
        if (hz == requestedHz)
            return;
        requestedHz = hz;
        attrs.preferredRefreshRate = hz;
        window.setAttributes(attrs);
    }

    @Override public void onDisplayChanged(int displayId) { update(); }
    @Override public void onDisplayAdded(int displayId) { update(); }
    @Override public void onDisplayRemoved(int displayId) { update(); }
}
