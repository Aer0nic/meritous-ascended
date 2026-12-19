// Meritous for Android: the SDL activity, told which native libraries to load,
// with the system Back gesture passed to the game (where it acts as Escape).
// This file is part of Meritous and is distributed under the GNU GPL v3.
package meritous.modern;

import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import org.libsdl.app.SDLActivity;

public class MeritousActivity extends SDLActivity {
    private Object backCallback;

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "SDL2_image", "SDL2_mixer", "main" };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (Build.VERSION.SDK_INT >= 33) {
            // Predictive back (Android 13+, always on for API 36 targets) would
            // otherwise close the activity instead of telling the game.
            OnBackInvokedCallback cb = () -> {
                SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_BACK);
                SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_BACK);
            };
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, cb);
            backCallback = cb;
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        // The C game keeps its state in globals and cannot start twice in one
        // process: when the activity really goes away, so does the process.
        if (isFinishing()) {
            System.exit(0);
        }
    }
}
