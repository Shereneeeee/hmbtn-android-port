package id.ps1port.hmbtn;

import android.app.Activity;
import android.app.NativeActivity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.MediaStore;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

public class MainActivity extends NativeActivity {
    private static final String TAG = "HMBTN_JAVA";
    private static final int REQ_PICK_SAVE_FILE = 4107;
    private static volatile MainActivity sInstance;

    static {
        try {
            System.loadLibrary("hmbtn_port");
        } catch (Throwable t) {
            Log.e(TAG, "Failed to load hmbtn_port", t);
        }
    }

    private native void nativeInitLogger(String externalDirPath);
    private native void nativeLogLine(String message);
    private native void nativeOnSaveFilePicked(String tempFilePath);

    public static void launchSaveFilePicker() {
        final MainActivity act = sInstance;
        if (act == null) return;
        act.runOnUiThread(() -> {
            try {
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("*/*");
                act.startActivityForResult(intent, REQ_PICK_SAVE_FILE);
            } catch (Throwable t) {
                Log.e(TAG, "launchSaveFilePicker failed: " + t.getMessage());
                try {
                    act.nativeOnSaveFilePicked("ERR:PICKER GAGAL DIBUKA");
                } catch (Throwable ignored) {
                }
            }
        });
    }

    public static void exportFileToDownloads(String sourcePath, String displayName, String mimeType) {
        final MainActivity act = sInstance;
        if (act == null || sourcePath == null || sourcePath.isEmpty()) return;
        new Thread(() -> act.copyFileToMediaStoreDownloads(sourcePath, displayName, mimeType)).start();
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        sInstance = this;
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
            nativeLogLine("Java MainActivity.onCreate: super.onCreate complete");
        } catch (Throwable ignored) {
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_PICK_SAVE_FILE) return;
        if (resultCode != Activity.RESULT_OK || data == null || data.getData() == null) {
            try {
                nativeOnSaveFilePicked("ERR:PILIH FILE DIBATALKAN");
            } catch (Throwable ignored) {
            }
            return;
        }
        final Uri uri = data.getData();

        new Thread(() -> {
            try {
                File outFile = new File(getCacheDir(), "imported_save_payload.bin");
                try (InputStream is = getContentResolver().openInputStream(uri);
                     FileOutputStream fos = new FileOutputStream(outFile, false)) {
                    if (is == null) {
                        nativeOnSaveFilePicked("ERR:STREAM FILE KOSONG");
                        return;
                    }
                    byte[] buf = new byte[8192];
                    int n;
                    while ((n = is.read(buf)) > 0) {
                        fos.write(buf, 0, n);
                    }
                    fos.flush();
                }
                nativeLogLine("Save URI copied to cache: " + outFile.length() + " bytes");
                nativeOnSaveFilePicked(outFile.getAbsolutePath());
            } catch (Throwable t) {
                Log.e(TAG, "Failed importing save URI: " + t.getMessage());
                try {
                    nativeOnSaveFilePicked("ERR:GAGAL SALIN FILE SAVE");
                } catch (Throwable ignored) {
                }
            }
        }).start();
    }

    @Override
    protected void onPause() {
        super.onPause();
        final File extDir = getExternalFilesDir(null);
        if (extDir != null) {
            mirrorLogToMediaStoreDownloads(extDir.getAbsolutePath(), null);
        }
    }

    @Override
    protected void onDestroy() {
        if (sInstance == this) {
            sInstance = null;
        }
        super.onDestroy();
    }

    private void copyFileToMediaStoreDownloads(String sourcePath, String displayName, String mimeType) {
        try {
            File src = new File(sourcePath);
            if (!src.exists()) return;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                ContentResolver resolver = getContentResolver();
                ContentValues values = new ContentValues();
                values.put(MediaStore.Downloads.DISPLAY_NAME, displayName);
                values.put(MediaStore.Downloads.MIME_TYPE, mimeType);
                values.put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS);
                resolver.delete(
                        MediaStore.Downloads.EXTERNAL_CONTENT_URI,
                        MediaStore.Downloads.DISPLAY_NAME + "=?",
                        new String[]{displayName}
                );
                Uri uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values);
                if (uri == null) return;
                try (OutputStream os = resolver.openOutputStream(uri);
                     FileInputStream fis = new FileInputStream(src)) {
                    if (os == null) return;
                    byte[] buf = new byte[8192];
                    int r;
                    while ((r = fis.read(buf)) > 0) {
                        os.write(buf, 0, r);
                    }
                    os.flush();
                }
            }
        } catch (Throwable t) {
            Log.w(TAG, "exportFileToDownloads failed: " + t.getMessage());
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
