// The game's activity: SDL's (SDLActivity, Java sources from the SDL3 checkout, see
// android/README.md) with the native side in libmain.so, plus the MPQ import the native side asks
// for on the first run (Source/StormMac/Win32Posix/Android.cpp, Win32Posix_AndroidImportGameData).
package org.redivivus.diablo2;

import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.util.Log;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

public class DiabloActivity extends SDLActivity {
    private static final String TAG = "Diablo II";
    private static final int REQUEST_IMPORT = 0x4432;  // "D2"

    // The picker's answer, from the UI thread to the thread waiting in importGameData.
    private final Object mImportLock = new Object();
    private boolean mImportAnswered;
    private boolean mImportFailed;
    private List<Uri> mImportChosen;

    // SDL3 is libSDL3.so, the game libmain.so (cmake/linux-modern.cmake).
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        hideSystemBars();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            hideSystemBars();
        }
    }

    // Full screen: the status and navigation bars come back for a moment on a swipe from the edge.
    private void hideSystemBars() {
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.systemBars());
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
        }
    }

    /**
     * Called from native code (Win32Posix_AndroidImportGameData) on SDL's thread, before the game
     * has a window: the system's file picker opens for the player to choose the .mpq files of
     * their own Diablo II install, and each one chosen is copied into destDir, over a file of the
     * same name, while a dialog shows the progress. Returns the number of archives copied, -1 when
     * the player cancelled, -2 when the picker could not be shown.
     */
    public int importGameData(String destDir) {
        synchronized (mImportLock) {
            mImportAnswered = false;
            mImportFailed = false;
            mImportChosen = null;
        }
        runOnUiThread(() -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            try {
                startActivityForResult(intent, REQUEST_IMPORT);
            } catch (ActivityNotFoundException e) {
                answerImport(null, true);
            }
        });
        List<Uri> chosen;
        synchronized (mImportLock) {
            while (!mImportAnswered) {
                try {
                    mImportLock.wait();
                } catch (InterruptedException e) {
                    return -1;
                }
            }
            if (mImportFailed) {
                return -2;
            }
            chosen = mImportChosen;
        }
        if (chosen == null || chosen.isEmpty()) {
            return -1;
        }
        return copyArchives(chosen, new File(destDir));
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode != REQUEST_IMPORT) {
            super.onActivityResult(requestCode, resultCode, data);
            return;
        }
        List<Uri> chosen = new ArrayList<>();
        if (resultCode == RESULT_OK && data != null) {
            ClipData clip = data.getClipData();
            if (clip != null) {
                for (int i = 0; i < clip.getItemCount(); i++) {
                    chosen.add(clip.getItemAt(i).getUri());
                }
            } else if (data.getData() != null) {
                chosen.add(data.getData());
            }
        }
        answerImport(chosen, false);
    }

    private void answerImport(List<Uri> chosen, boolean failed) {
        synchronized (mImportLock) {
            mImportChosen = chosen;
            mImportFailed = failed;
            mImportAnswered = true;
            mImportLock.notifyAll();
        }
    }

    private String displayName(ContentResolver resolver, Uri uri) {
        try (Cursor cursor = resolver.query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) {
                return cursor.getString(0);
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "no name for " + uri, e);
        }
        return uri.getLastPathSegment();
    }

    // Copies every chosen .mpq into destDir (through a .part file, so an interrupted copy leaves
    // no truncated archive behind). Returns the number copied.
    private int copyArchives(List<Uri> chosen, File destDir) {
        ContentResolver resolver = getContentResolver();
        List<Uri> archives = new ArrayList<>();
        List<String> names = new ArrayList<>();
        for (Uri uri : chosen) {
            String name = displayName(resolver, uri);
            if (name == null) {
                continue;
            }
            name = new File(name).getName();
            if (name.toLowerCase(Locale.ROOT).endsWith(".mpq")) {
                archives.add(uri);
                names.add(name);
            } else {
                Log.i(TAG, "not an archive, skipped: " + name);
            }
        }
        if (archives.isEmpty()) {
            return 0;
        }
        destDir.mkdirs();
        final AlertDialog[] dialog = new AlertDialog[1];
        runOnUiThread(() -> {
            dialog[0] = new AlertDialog.Builder(this)
                .setTitle("Diablo II")
                .setMessage("Copying the game files…")
                .setCancelable(false)
                .create();
            dialog[0].show();
        });
        int copied = 0;
        byte[] buffer = new byte[1 << 20];
        for (int i = 0; i < archives.size(); i++) {
            String name = names.get(i);
            File target = new File(destDir, name);
            File partial = new File(destDir, name + ".part");
            long done = 0;
            long lastShown = -1;
            try (InputStream in = resolver.openInputStream(archives.get(i));
                 OutputStream out = new FileOutputStream(partial)) {
                if (in == null) {
                    throw new IOException("no stream");
                }
                int read;
                while ((read = in.read(buffer)) > 0) {
                    out.write(buffer, 0, read);
                    done += read;
                    long mb = done >> 20;
                    if (mb / 16 != lastShown) {
                        lastShown = mb / 16;
                        final String text = String.format(Locale.ROOT, "Copying %s (%d of %d): %d MB",
                                                          name, i + 1, archives.size(), mb);
                        runOnUiThread(() -> {
                            if (dialog[0] != null) {
                                dialog[0].setMessage(text);
                            }
                        });
                    }
                }
            } catch (IOException | SecurityException e) {
                Log.e(TAG, "could not copy " + name, e);
                partial.delete();
                continue;
            }
            if (target.exists() && !target.delete()) {
                Log.e(TAG, "could not replace " + target);
                partial.delete();
                continue;
            }
            if (!partial.renameTo(target)) {
                Log.e(TAG, "could not rename " + partial);
                partial.delete();
                continue;
            }
            Log.i(TAG, "imported " + name + " (" + done + " bytes)");
            copied++;
        }
        runOnUiThread(() -> {
            if (dialog[0] != null) {
                dialog[0].dismiss();
            }
        });
        return copied;
    }
}
