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
    private static final int PICK = 1, PICK_GAME = 2;

    private File pickFolder;
    private final List<String> picked = new ArrayList<>();      // "path" or "!why not", for the program to take
    private volatile float pickProgress = -1;                   // 0 to 1 while files are copied
    private String gameWanted, gameFolder;                      // the game that is being chosen, and where its files go
    private final List<String[]> brought = new ArrayList<>();   // what came of it, for the program to take
    private volatile float bringProgress = -1;                  // 0 to 1 while a game's files are copied
    private volatile boolean stopBringing;
    private volatile String installOutcome;                     // "" done, else why not
    private BroadcastReceiver installs;
    private WifiManager.MulticastLock multicast;
    private BottomDisplay bottom;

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
        if (!mBrokenLibraries) bottom = new BottomDisplay(this);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (bottom != null) bottom.onResume();
    }

    @Override
    protected void onPause() {
        if (bottom != null) bottom.onPause();
        super.onPause();
    }

    /** For the program: the DS's lower screen is to be on the second display. */
    void bottomDisplay(boolean on) {
        runOnUiThread(() -> { if (bottom != null) bottom.want(on); });
    }

    @Override
    protected void onDestroy() {
        if (bottom != null) bottom.onDestroy();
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
        if (request == PICK_GAME) {
            if (result == RESULT_OK && data != null && data.getData() != null) {
                try {
                    // (for when the packs are made again, by a newer version)
                    getContentResolver().takePersistableUriPermission(data.getData(), Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (SecurityException e) {
                    System.err.println("games: this one can't be remembered: " + e);
                }
                bringGame(gameWanted, gameFolder, data.getData().toString());
            }
            return;
        }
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
            for (Uri file : files) add(copy(file, pickFolder, false));
            pickProgress = -1;
        }, "copying").start();
    }

    /** Its path, or "!why not". game: it is one that the HD graphics are made from (bringGame). */
    private String copy(Uri uri, File folder, boolean game) {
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
                final float far = size > 0 ? Math.min(1f, (float) done / size) : 0;
                if (game) bringProgress = far;
                else pickProgress = far;
                if (game && stopBringing) {
                    to.delete();
                    return "!";
                }
            }
        } catch (IOException | RuntimeException e) {
            to.delete();
            System.err.println("files: " + name + ": " + e);
            return "!" + name + ": it could not be copied.";
        }
        return to.getPath();
    }

    // ---------------------------------------------------------------- the games that the HD graphics are made from

    /** A game's folder, or the file it is in (the Wii U's), from Android's own picker; what the HD maker needs of it is copied into this folder. */
    public void pickGame(String game, String folder) {
        runOnUiThread(() -> {
            gameWanted = game;
            gameFolder = folder;
            final Intent intent = new Intent(game.equals("wiiu") ? Intent.ACTION_OPEN_DOCUMENT : Intent.ACTION_OPEN_DOCUMENT_TREE);
            if (game.equals("wiiu")) {
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("*/*");
            }
            try {
                startActivityForResult(intent, PICK_GAME);
            } catch (ActivityNotFoundException e) {
                giveGame(game, "!There is no app to choose files with.", "");
            }
        });
    }

    /** The same from where it was the last time. */
    public void bringGame(String game, String folder, String from) {
        stopBringing = false;
        bringProgress = 0;
        working(true);                                          // (until the program has taken the files: droid::TakeGame)
        new Thread(() -> {
            String outcome;
            try {
                outcome = new Bringing(game, Uri.parse(from)).into(new File(folder));
            } catch (IOException | RuntimeException e) {
                System.err.println("games: " + game + ": " + e);
                outcome = "!The game's files could not be copied.";
            }
            bringProgress = -1;
            giveGame(game, outcome, from);
        }, "copying a game").start();
    }

    /** A game's files are copied or the HD maker runs, or not any more. */
    public void working(boolean on) {
        try {
            if (on) WorkService.start(this);
            else WorkService.stop(this);
        } catch (RuntimeException e) {
            System.err.println("hd: no service for it: " + e);          // (begun while the app is not in front: it goes on without)
        }
    }

    public void stopBringing() {
        stopBringing = true;
    }

    public float bringProgress() {
        return bringProgress;
    }

    private void giveGame(String game, String outcome, String from) {
        synchronized (brought) {
            brought.add(new String[] {game, outcome, from});
        }
    }

    /** The next one that has come: the game, its folder or file here ("!why not"; "!": stopped) and where it is from. null: none. */
    public String[] takeGame() {
        synchronized (brought) {
            return brought.isEmpty() ? null : brought.remove(0);
        }
    }

    /** What the HD maker needs of a game, copied out of the folder that the player chose. The lists of it are the assets games/*.txt (tools/hd/android). */
    private final class Bringing {
        private static final int DEEP = 5, FOLDERS = 600;       // how far down in the folder, and how many of them, are looked into
        private final String game;
        private final Uri from;
        private final List<String> list = new ArrayList<>();
        private final java.util.Map<String, java.util.Map<String, Entry>> known = new java.util.HashMap<>();
        private final List<Entry> files = new ArrayList<>();
        private long all;

        private final class Entry {
            String id, name, to;
            boolean folder;
            long size;
        }

        Bringing(String game, Uri from) {
            this.game = game;
            this.from = from;
        }

        String into(File folder) throws IOException {
            remove(folder);
            final File part = new File(folder.getPath() + ".part");
            remove(part);
            if (!part.mkdirs()) return "!The folder could not be made.";
            if (game.equals("wiiu")) {
                final String copied = copy(from, part, true);
                if (copied.startsWith("!")) return copied;
                return part.renameTo(folder) ? new File(folder, new File(copied).getName()).getPath() : "!The folder could not be made.";
            }
            try (java.io.BufferedReader in = new java.io.BufferedReader(new java.io.InputStreamReader(getAssets().open("games/" + game + ".txt"), "UTF-8"))) {
                for (String line; (line = in.readLine()) != null;) if (!line.isEmpty() && !line.startsWith("#")) list.add(line);
            }
            final String root = DocumentsContract.getTreeDocumentId(from), first = list.get(0);
            if (first.endsWith("*")) every(root, "", first.substring(0, first.length() - 1), java.util.Collections.emptySet(), DEEP);
            else {
                final String top = find(root, first.split("/"));
                if (top == null) return "!The game's files are not in that folder.";
                if (list.get(1).startsWith("*")) every(top, "", "", new java.util.HashSet<>(java.util.Arrays.asList(list.get(1).split(" "))), DEEP);
                else for (String name : list) needed(top, name);
            }
            if (files.isEmpty()) return "!The game's files are not in that folder.";
            // (the packs that are made from them, and the old ones until then)
            if (folder.getParentFile().getUsableSpace() < all + (600L << 20)) return "!There is not enough room: " + ((all >> 20) + 600) + " MB are needed.";
            System.err.println("games: " + game + ": " + files.size() + " files, " + (all >> 20) + " MB");
            final byte[] some = new byte[1 << 20];
            final long each = 300 << 10, whole = all + each * files.size();     // (opening one takes as long as copying that much)
            long done = 0;
            for (Entry e : files) {
                done += each;
                final File to = new File(part, e.to);
                if (!to.getCanonicalPath().startsWith(part.getCanonicalPath() + File.separator)) throw new IOException("a name that leads elsewhere");
                to.getParentFile().mkdirs();
                try (InputStream in = getContentResolver().openInputStream(DocumentsContract.buildDocumentUriUsingTree(from, e.id)); OutputStream out = new FileOutputStream(to)) {
                    if (in == null) throw new IOException(e.to + " can't be opened");
                    for (int n; (n = in.read(some)) > 0;) {
                        if (stopBringing) {
                            remove(part);
                            return "!";
                        }
                        out.write(some, 0, n);
                        done += n;
                        bringProgress = Math.min(1f, (float) done / whole);
                    }
                }
            }
            return part.renameTo(folder) ? folder.getPath() : "!The folder could not be made.";
        }

        private java.util.Map<String, Entry> inside(String folder) {
            java.util.Map<String, Entry> all = known.get(folder);
            if (all != null) return all;
            all = new java.util.LinkedHashMap<>();
            known.put(folder, all);
            try (Cursor c = getContentResolver().query(DocumentsContract.buildChildDocumentsUriUsingTree(from, folder),
                    new String[] {DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE,
                                  DocumentsContract.Document.COLUMN_SIZE}, null, null, null)) {
                while (c != null && c.moveToNext()) {
                    final Entry e = new Entry();
                    e.id = c.getString(0);
                    e.name = c.getString(1);
                    e.folder = DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2));
                    e.size = c.isNull(3) ? 0 : c.getLong(3);
                    if (e.id != null && e.name != null) all.put(e.name.toLowerCase(java.util.Locale.ROOT), e);
                }
            }
            return all;
        }

        /** What this path leads to from this folder; null: nothing. */
        private Entry at(String folder, String[] path) {
            Entry e = null;
            for (String name : path) {
                if (e != null && !e.folder) return null;
                e = inside(e == null ? folder : e.id).get(name.toLowerCase(java.util.Locale.ROOT));
                if (e == null) return null;
            }
            return e;
        }

        /** The folder that has this file, from this one down: the nearest. */
        private String find(String root, String[] path) {
            List<String> level = new ArrayList<>();
            level.add(root);
            for (int deep = 0, looked = 0; deep < DEEP; deep++) {
                final List<String> next = new ArrayList<>();
                for (String folder : level) {
                    if (stopBringing || ++looked > FOLDERS) return null;
                    final Entry e = at(folder, path);
                    if (e != null && !e.folder) return folder;
                    for (Entry one : inside(folder).values()) if (one.folder) next.add(one.id);
                }
                level = next;
            }
            return null;
        }

        private void take(Entry e, String to) {
            e.to = to;
            files.add(e);
            all += e.size;
        }

        private void needed(String top, String name) {
            final Entry e = at(top, name.split("/"));
            if (e == null || e.folder) System.err.println("games: " + game + " has no " + name);
            else if (e.to == null) take(e, name);
        }

        private void every(String folder, String to, String start, java.util.Set<String> without, int deep) {
            for (Entry e : inside(folder).values()) {
                if (stopBringing) return;
                if (e.folder && deep > 0 && !(to.isEmpty() && without.contains(e.name))) every(e.id, to + e.name + "/", start, without, deep - 1);
                else if (!e.folder && e.name.startsWith(start)) take(e, to + e.name);
            }
        }

        private void remove(File f) {
            final File[] inside = f.listFiles();
            if (inside != null) for (File one : inside) remove(one);
            f.delete();
        }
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
