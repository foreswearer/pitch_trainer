package io.github.foreswearer.pitchtrainer;

import android.Manifest;
import android.app.Activity;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.view.WindowManager;
import org.bloodlang.ui.BloodView;

/** Hosts the Blood screen and tells it about the microphone permission and the lifecycle. */
public final class MainActivity extends Activity {
    // Codes shared with android/main.blood.
    private static final int MIC = 1, PAUSE = 2, RESUME = 3;

    static {
        System.loadLibrary("pitch");
    }

    private BloodView view;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        // Singing takes no touches, so keep the screen from sleeping mid-exercise.
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= 30) getWindow().setDecorFitsSystemWindows(false);
        view = new BloodView(this);
        view.setId(R.id.blood);
        view.setDarkStatusBarIcons(false);
        setContentView(view);
        if (!canRecord()) requestPermissions(new String[] { Manifest.permission.RECORD_AUDIO }, 0);
    }

    private boolean canRecord() {
        return checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED;
    }

    private void report() {
        view.postEvent(MIC, new byte[] { (byte) (canRecord() ? 1 : 0) });
        view.postEvent(RESUME, null);
    }

    // The permission dialog and the system settings both return focus, so this sees every change.
    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) report();
    }

    @Override public void onRequestPermissionsResult(int code, String[] names, int[] results) {
        report();
    }

    @Override protected void onPause() {
        view.postEvent(PAUSE, null);
        super.onPause();
    }
}
