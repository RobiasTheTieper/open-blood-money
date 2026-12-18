package org.openbloodmoney.openbloodmoney;

import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import org.libsdl.app.SDLActivity;

public class OpenBloodActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL3", "openbloodmoney" };
    }

    @Override
    public void finish() {
        // SDL calls finish after the native main loop has returned.
        if (mSDLMainFinished && isTaskRoot()) {
            finishAndRemoveTask();
        } else {
            super.finish();
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        try {
            installShippedMods("builtin_mods");
            installShippedMods("bundled_mods");
        } catch (IOException e) {
            Log.e("Open Blood Money", "Could not install bundled mods", e);
        }
        super.onCreate(state);
        getWindow().setDecorFitsSystemWindows(false);
        getWindow().getDecorView().post(this::hideSystemBars);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            hideSystemBars();
        }
    }

    private void hideSystemBars() {
        WindowInsetsController controller = getWindow().getInsetsController();
        if (controller != null) {
            controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            controller.hide(WindowInsets.Type.systemBars());
        }
    }

    // Lightweight tactile feedback for the touch screen overlay.
    public void performTouchHaptic(final int strength) {
        runOnUiThread(() -> {
            View decor = getWindow() != null ? getWindow().getDecorView() : null;
            if (decor == null) {
                return;
            }
            int constant = HapticFeedbackConstants.KEYBOARD_TAP;
            if (strength <= 0) {
                constant = HapticFeedbackConstants.CLOCK_TICK;
            } else if (strength >= 2) {
                constant = HapticFeedbackConstants.VIRTUAL_KEY;
            }
            decor.performHapticFeedback(constant);
        });
    }

    // SDL's Android backend receives keyboard and mouse events but does not
    // enumerate those devices. Return the capabilities for launcher settings.
    public int getExternalInputTypes() {
        final int keyboard = 1;
        final int mouse = 2;
        int types = 0;
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice device = InputDevice.getDevice(id);
            if (device == null || device.isVirtual()) {
                continue;
            }
            if (device.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC) {
                types |= keyboard;
            }
            if (device.supportsSource(InputDevice.SOURCE_MOUSE) || device.supportsSource(InputDevice.SOURCE_TOUCHPAD)) {
                types |= mouse;
            }
        }
        return types;
    }

    // Only private copies of APK assets are replaced. User mods live elsewhere.
    private void installShippedMods(String name) throws IOException {
        File live = new File(getFilesDir(), name);
        File stage = new File(getFilesDir(), name + ".new");
        File old = new File(getFilesDir(), name + ".old");
        if (!live.exists() && old.exists() && !old.renameTo(live)) {
            throw new IOException("Cannot restore " + name);
        }
        removeTree(old);
        String apk = getApplicationInfo().sourceDir;
        String revision = new File(apk).lastModified() + ":" + apk;
        android.content.SharedPreferences prefs = getSharedPreferences("shippedMods", MODE_PRIVATE);
        if (live.isDirectory() && revision.equals(prefs.getString(name, ""))) {
            return;
        }
        removeTree(stage);
        copyAssets(name, stage);
        if (live.exists() && !live.renameTo(old)) {
            throw new IOException("Cannot stage previous " + name);
        }
        if (!stage.renameTo(live)) {
            if (old.exists() && !old.renameTo(live)) {
                throw new IOException("Cannot restore previous " + name);
            }
            throw new IOException("Cannot install " + name);
        }
        prefs.edit().putString(name, revision).apply();
        removeTree(old);
    }

    private void removeTree(File path) throws IOException {
        if (!path.exists()) {
            return;
        }
        File[] children = path.listFiles();
        if (children != null) {
            for (File child : children) {
                removeTree(child);
            }
        }
        if (!path.delete()) {
            throw new IOException("Cannot remove " + path);
        }
    }

    private void copyAssets(String path, File destination) throws IOException {
        String[] children = getAssets().list(path);
        if (children != null && children.length > 0) {
            if (!destination.isDirectory() && !destination.mkdirs()) {
                throw new IOException("Cannot create " + destination);
            }
            for (String child : children) {
                copyAssets(path + "/" + child, new File(destination, child));
            }
        } else {
            try (InputStream input = getAssets().open(path); FileOutputStream output = new FileOutputStream(destination)) {
                byte[] buffer = new byte[16384];
                int read;
                while ((read = input.read(buffer)) != -1) {
                    output.write(buffer, 0, read);
                }
            }
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (resultCode == RESULT_OK && data != null) {
            Uri uri = data.getData();
            if (uri != null && (data.getFlags() & Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION) != 0) {
                try {
                    getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (SecurityException e) {
                    Log.w("Open Blood Money", "File provider did not grant persistent read access", e);
                }
            }
        }
        super.onActivityResult(requestCode, resultCode, data);
    }
}
