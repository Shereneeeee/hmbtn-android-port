package id.ps1port.hmbtn;

import android.app.NativeActivity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.MediaStore;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

public class MainActivity extends NativeActivity {
    private static final String TAG = "HMBTN_JAVA";

    static {
        try {
            System.loadLibrary("hmbtn_port");
        } catch (Throwable t) {
            Log.e(TAG, "Failed to load hmbtn_port", t);
        }
    }

    private native void nativeInitLogger(String externalDirPath);
    private native void nativeLogLine(String message);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        final File extDir = getExternalFilesDir(null);
        final String extPath = (extDir != null) ? extDir.getAbsolutePath() : "";

        try {
            nativeInitLogger(extPath);
            nativeLogLine("Java MainActivity.onCreate: start (SDK=" + Build.VERSION.SDK_INT + ", ext=" + extPath + ")");
        } catch (Throwable t) {
            Log.e(TAG, "nativeInitLogger failed", t);
        }

        final Thread.UncaughtExceptionHandler defaultHandler = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, throwable) -> {
            final String trace = "=== JAVA UNCAUGHT EXCEPTION ===\n"
                    + "Thread: " + thread.getName() + "\n"
                    + Log.getStackTraceString(throwable)
                    + "=== END JAVA EXCEPTION ===\n";
            Log.e(TAG, trace);
            try {
                nativeLogLine(trace);
            } catch (Throwable ignored) {
            }
            mirrorLogToMediaStoreDownloads(extPath, trace);
            if (defaultHandler != null) {
                defaultHandler.uncaughtException(thread, throwable);
            }
        });

        super.onCreate(savedInstanceState);
        try {
            final File intDir = getFilesDir();
            if (intDir != null) {
                new File(intDir, "system").mkdirs();
                new File(intDir, "saves").mkdirs();
                new File(intDir, "roms").mkdirs();
            }
            if (extDir != null) {
                new File(extDir, "system").mkdirs();
                new File(extDir, "saves").mkdirs();
                new File(extDir, "roms").mkdirs();
            }
            nativeLogLine("Java MainActivity.onCreate: super.onCreate complete (int=" + (intDir != null ? intDir.getAbsolutePath() : "null") + ")");
        } catch (Throwable ignored) {
        }
    }

    @Override
    protected void onPause() {
        super.onPause();
        final File extDir = getExternalFilesDir(null);
        if (extDir != null) {
            mirrorLogToMediaStoreDownloads(extDir.getAbsolutePath(), null);
        }
    }

    private void mirrorLogToMediaStoreDownloads(String extPath, String extraText) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            return;
        }
        try {
            final ContentResolver resolver = getContentResolver();
            final ContentValues values = new ContentValues();
            values.put(MediaStore.Downloads.DISPLAY_NAME, "hmbtn_crash.txt");
            values.put(MediaStore.Downloads.MIME_TYPE, "text/plain");
            values.put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS);

            // Remove previous copy with same name if possible so it stays fresh
            resolver.delete(
                    MediaStore.Downloads.EXTERNAL_CONTENT_URI,
                    MediaStore.Downloads.DISPLAY_NAME + "=?",
                    new String[]{"hmbtn_crash.txt"}
            );

            final Uri uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values);
            if (uri == null) return;

            try (OutputStream os = resolver.openOutputStream(uri)) {
                if (os == null) return;
                if (extPath != null && !extPath.isEmpty()) {
                    final File src = new File(extPath, "hmbtn_crash.txt");
                    if (src.exists()) {
                        try (FileInputStream fis = new FileInputStream(src)) {
                            final byte[] buf = new byte[4096];
                            int r;
                            while ((r = fis.read(buf)) > 0) {
                                os.write(buf, 0, r);
                            }
                        }
                    }
                }
                if (extraText != null) {
                    os.write(extraText.getBytes(StandardCharsets.UTF_8));
                }
                os.flush();
            }
        } catch (Throwable t) {
            Log.w(TAG, "MediaStore.Downloads mirror failed: " + t.getMessage());
        }
    }
}
