// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
package io.github.gminustwo.replumbed;

import android.app.PendingIntent;
import android.content.ActivityNotFoundException;
import android.content.BroadcastReceiver;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInstaller;
import android.database.Cursor;
import android.net.Uri;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.view.Display;
import android.view.WindowManager;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.List;

import org.libsdl.app.SDLActivity;

/** SDL's activity around the program (libmain.so), and what the program asks of Android (pc/frontend/droid.cpp). */
public class ReplumbedActivity extends SDLActivity {
    static final String ARGS = "io.github.gminustwo.replumbed.ARGS";
    private static final String INSTALLED = "io.github.gminustwo.replumbed.INSTALLED";
    private static final int PICK = 1;

    private File pickFolder;
    private final List<String> picked = new ArrayList<>();      // "path" or "!why not", for the program to take
    private volatile float pickProgress = -1;                   // 0 to 1 while files are copied
    private volatile String installOutcome;                     // "" done, else why not
    private BroadcastReceiver installs;
    private WifiManager.MulticastLock multicast;

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL2", "main"};
    }

    @Override
    protected String[] getArguments() {
        final Intent intent = getIntent();
        final String[] args = intent != null ? intent.getStringArrayExtra(ARGS) : null;
        return args != null ? args : new String[0];
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        final WindowManager.LayoutParams window = getWindow().getAttributes();
        window.flags |= WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON;
        // The display's fastest mode of its size now: Android gives apps 60 Hz on many phones unless they ask.
        final Display display = getWindowManager().getDefaultDisplay();
        final Display.Mode now = display.getMode();
        Display.Mode best = now;
        for (Display.Mode m : display.getSupportedModes())
            if (m.getPhysicalWidth() == now.getPhysicalWidth() && m.getPhysicalHeight() == now.getPhysicalHeight() && m.getRefreshRate() > best.getRefreshRate()) best = m;
        window.preferredDisplayModeId = best.getModeId();
        getWindow().setAttributes(window);
        // (others in the local network are found by messages to all)
        final WifiManager wifi = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
        if (wifi != null) {
            multicast = wifi.createMulticastLock("replumbed");
            multicast.setReferenceCounted(false);
            multicast.acquire();
        }
    }

    @Override
    protected void onDestroy() {
        if (multicast != null && multicast.isHeld()) multicast.release();
        if (installs != null) unregisterReceiver(installs);
        final boolean ends = isFinishing();
        super.onDestroy();
        // (the program starts in a fresh process each time, as on a PC)
        if (ends) android.os.Process.killProcess(android.os.Process.myPid());
    }

    /** The program again, in a new process, with these arguments; this one ends. */
    public void relaunch(String[] args) {
        final Intent intent = new Intent(this, RelaunchActivity.class);
        intent.putExtra(ARGS, args);
        intent.putExtra(RelaunchActivity.PID, android.os.Process.myPid());
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        startActivity(intent);
    }

    // ---------------------------------------------------------------- files the player chooses

    /** Android's own file picker; what is chosen is copied into this folder (an app gets no path to a file from elsewhere). */
    public void pick(String folder, boolean several) {
        runOnUiThread(() -> {
            pickFolder = new File(folder);
            final Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, several);
            try {
                startActivityForResult(intent, PICK);
            } catch (ActivityNotFoundException e) {
                add("!There is no app to choose files with.");
            }
        });
    }

    private void add(String one) {
        synchronized (picked) {
            picked.add(one);
        }
    }

    /** What has come since the last time. */
    public String[] takePicked() {
        synchronized (picked) {
            final String[] all = picked.toArray(new String[0]);
            picked.clear();
            return all;
        }
    }

    public float pickProgress() {
        return pickProgress;
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != PICK) {
            super.onActivityResult(request, result, data);
            return;
        }
        if (result != RESULT_OK || data == null) return;
        final List<Uri> files = new ArrayList<>();
        final ClipData clip = data.getClipData();
        if (clip != null) for (int i = 0; i < clip.getItemCount(); i++) files.add(clip.getItemAt(i).getUri());
        else if (data.getData() != null) files.add(data.getData());
        pickProgress = 0;
        new Thread(() -> {
            for (Uri file : files) add(copy(file, pickFolder));
            pickProgress = -1;
        }, "copying").start();
    }

    private String copy(Uri uri, File folder) {
        String name = null;
        long size = -1;
        try (Cursor c = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE}, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                if (!c.isNull(0)) name = c.getString(0);
                if (!c.isNull(1)) size = c.getLong(1);
            }
        } catch (RuntimeException e) {
            System.err.println("files: the name of the one chosen: " + e);
        }
        if (name == null || name.isEmpty()) name = "file";
        name = name.replace('/', '_').replace('\\', '_');
        if (name.startsWith(".")) name = "_" + name;
        if (!folder.isDirectory() && !folder.mkdirs()) return "!The folder could not be made.";
        if (size > 0 && folder.getUsableSpace() < size + (32L << 20)) return "!" + name + ": there is not enough room.";
        final File to = new File(folder, name);
        try (InputStream in = getContentResolver().openInputStream(uri); OutputStream out = new FileOutputStream(to)) {
            if (in == null) throw new IOException("it can't be opened");
            final byte[] part = new byte[1 << 20];
            long done = 0;
            for (int n; (n = in.read(part)) > 0;) {
                out.write(part, 0, n);
                done += n;
                pickProgress = size > 0 ? Math.min(1f, (float) done / size) : 0;
            }
        } catch (IOException | RuntimeException e) {
            to.delete();
            System.err.println("files: " + name + ": " + e);
            return "!" + name + ": it could not be copied.";
        }
        return to.getPath();
    }

    /** The program's folder in the phone's own file manager ({@link FolderProvider}). false: it can't show it. */
    public boolean openFolder() {
        final Uri root = DocumentsContract.buildRootUri(FolderProvider.AUTHORITY, FolderProvider.ROOT);
        for (String manager : new String[] {"com.google.android.documentsui", "com.android.documentsui", null}) {
            final Intent intent = new Intent(Intent.ACTION_VIEW);
            intent.setDataAndType(root, DocumentsContract.Root.MIME_TYPE_ITEM);
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
            if (manager != null) intent.setPackage(manager);
            try {
                startActivity(intent);
                return true;
            } catch (ActivityNotFoundException | SecurityException e) {
                System.err.println("files: " + manager + ": " + e);
            }
        }
        return false;
    }

    // ---------------------------------------------------------------- the network

    /** An answer (droid.cpp): its status first, as the size without data, then its bytes as they come. false: that's enough. */
    private static native boolean taken(long to, byte[] data, int size);

    /** body null: GET. The answer's status, or 0 when there was none. */
    public int http(String url, byte[] body, String type, String agent, long to) {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(url).openConnection();
            c.setConnectTimeout(10000);
            c.setReadTimeout(30000);
            c.setRequestProperty("User-Agent", agent);
            if (body != null) {
                c.setRequestMethod("POST");
                c.setDoOutput(true);
                c.setRequestProperty("Content-Type", type);
                c.setFixedLengthStreamingMode(body.length);
                try (OutputStream out = c.getOutputStream()) {
                    out.write(body);
                }
            }
            final int status = c.getResponseCode();
            taken(to, null, status);
            try (InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream()) {
                final byte[] part = new byte[65536];
                for (int n; in != null && (n = in.read(part)) > 0;)
                    if (!taken(to, part, n)) return 0;
            }
            return status;
        } catch (IOException | RuntimeException e) {
            System.err.println("net: " + e.getClass().getSimpleName());
            return 0;
        } finally {
            if (c != null) c.disconnect();
        }
    }

    // ---------------------------------------------------------------- a newer version

    /** The new APK in this app's place: Android asks the player, unless this app has installed itself before. */
    public void install(String apk) {
        installOutcome = null;
        if (installs == null) {
            installs = new BroadcastReceiver() {
                @Override
                public void onReceive(Context context, Intent intent) {
                    final int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
                    if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                        final Intent ask = intent.getParcelableExtra(Intent.EXTRA_INTENT);
                        if (ask != null) startActivity(ask);
                    } else if (status != PackageInstaller.STATUS_SUCCESS) {
                        System.err.println("update: status " + status + ": " + intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
                        installOutcome = status == PackageInstaller.STATUS_FAILURE_ABORTED ? "It was not installed." : "Android did not install it (" + status + ").";
                    } else installOutcome = "";
                }
            };
            final IntentFilter filter = new IntentFilter(INSTALLED);
            if (Build.VERSION.SDK_INT >= 33) registerReceiver(installs, filter, Context.RECEIVER_NOT_EXPORTED);
            else registerReceiver(installs, filter);
        }
        final PackageInstaller installer = getPackageManager().getPackageInstaller();
        final PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        params.setAppPackageName(getPackageName());
        if (Build.VERSION.SDK_INT >= 31) params.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED);
        final File file = new File(apk);
        try (PackageInstaller.Session session = installer.openSession(installer.createSession(params))) {
            try (InputStream in = new FileInputStream(file); OutputStream out = session.openWrite("replumbed", 0, file.length())) {
                final byte[] part = new byte[1 << 20];
                for (int n; (n = in.read(part)) > 0;) out.write(part, 0, n);
                session.fsync(out);
            }
            final int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
            session.commit(PendingIntent.getBroadcast(this, 0, new Intent(INSTALLED).setPackage(getPackageName()), flags).getIntentSender());
        } catch (IOException | RuntimeException e) {
            System.err.println("update: " + e);
            installOutcome = "Android did not install it.";
        }
    }

    /** null: not yet; "": it is; else why not. */
    public String installOutcome() {
        return installOutcome;
    }

    // ---------------------------------------------------------------- for the log

    public String device() {
        final String chip = Build.VERSION.SDK_INT >= 31 ? Build.SOC_MANUFACTURER + " " + Build.SOC_MODEL : Build.HARDWARE;
        final String from = getInstaller();
        return "Android " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + "), " + Build.MANUFACTURER + " " + Build.MODEL + ", " + chip
            + ", installed by " + (from == null ? "the player" : from);
    }

    private String getInstaller() {
        try {
            return Build.VERSION.SDK_INT >= 30 ? getPackageManager().getInstallSourceInfo(getPackageName()).getInstallingPackageName()
                : getPackageManager().getInstallerPackageName(getPackageName());
        } catch (Exception e) {
            return null;
        }
    }
}
