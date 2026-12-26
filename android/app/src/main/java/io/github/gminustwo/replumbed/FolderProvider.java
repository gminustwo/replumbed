// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
package io.github.gminustwo.replumbed;

import android.database.Cursor;
import android.database.MatrixCursor;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;
import android.webkit.MimeTypeMap;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;

/** The program's folder (saves, settings, packs, logs) in the phone's own file manager. A document's id is its path in the folder. */
public class FolderProvider extends DocumentsProvider {
    static final String AUTHORITY = "io.github.gminustwo.replumbed.folder";
    static final String ROOT = "folder";
    private static final String TOP = "/";
    private static final String[] ROOT_COLUMNS = {Root.COLUMN_ROOT_ID, Root.COLUMN_FLAGS, Root.COLUMN_ICON, Root.COLUMN_TITLE, Root.COLUMN_DOCUMENT_ID,
        Root.COLUMN_AVAILABLE_BYTES};
    private static final String[] COLUMNS = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_MIME_TYPE, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_LAST_MODIFIED,
        Document.COLUMN_FLAGS, Document.COLUMN_SIZE};

    // (as place.cpp has it)
    private File top() {
        final File folder = getContext().getExternalFilesDir(null);
        return folder != null ? folder : getContext().getFilesDir();
    }

    private File file(String id) throws FileNotFoundException {
        final File f = TOP.equals(id) ? top() : new File(top(), id);
        try {
            final String path = f.getCanonicalPath(), all = top().getCanonicalPath();
            if (!path.equals(all) && !path.startsWith(all + "/")) throw new FileNotFoundException(id);
        } catch (IOException e) {
            throw new FileNotFoundException(id);
        }
        return f;
    }

    private String id(File f) {
        final String path = f.getPath(), all = top().getPath();
        return path.equals(all) ? TOP : path.substring(all.length() + 1);
    }

    private static String type(File f) {
        if (f.isDirectory()) return Document.MIME_TYPE_DIR;
        final int dot = f.getName().lastIndexOf('.');
        final String kind = dot < 0 ? "" : f.getName().substring(dot + 1).toLowerCase(java.util.Locale.ROOT);
        if (kind.equals("log") || kind.equals("ini") || kind.equals("txt")) return "text/plain";
        final String known = MimeTypeMap.getSingleton().getMimeTypeFromExtension(kind);
        return known != null ? known : "application/octet-stream";
    }

    private void row(MatrixCursor to, File f) {
        final boolean own = !f.equals(top());
        int flags = own ? Document.FLAG_SUPPORTS_DELETE | Document.FLAG_SUPPORTS_RENAME : 0;
        if (f.isDirectory()) flags |= Document.FLAG_DIR_SUPPORTS_CREATE;
        else flags |= Document.FLAG_SUPPORTS_WRITE;
        to.newRow().add(Document.COLUMN_DOCUMENT_ID, id(f)).add(Document.COLUMN_MIME_TYPE, type(f)).add(Document.COLUMN_DISPLAY_NAME, own ? f.getName() : "Replumbed")
            .add(Document.COLUMN_LAST_MODIFIED, f.lastModified()).add(Document.COLUMN_FLAGS, flags).add(Document.COLUMN_SIZE, f.length());
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Cursor queryRoots(String[] columns) {
        final MatrixCursor c = new MatrixCursor(columns != null ? columns : ROOT_COLUMNS);
        c.newRow().add(Root.COLUMN_ROOT_ID, ROOT).add(Root.COLUMN_FLAGS, Root.FLAG_SUPPORTS_CREATE | Root.FLAG_SUPPORTS_IS_CHILD | Root.FLAG_LOCAL_ONLY)
            .add(Root.COLUMN_ICON, R.mipmap.ic_launcher).add(Root.COLUMN_TITLE, "Replumbed").add(Root.COLUMN_DOCUMENT_ID, TOP)
            .add(Root.COLUMN_AVAILABLE_BYTES, top().getUsableSpace());
        return c;
    }

    @Override
    public Cursor queryDocument(String id, String[] columns) throws FileNotFoundException {
        final MatrixCursor c = new MatrixCursor(columns != null ? columns : COLUMNS);
        row(c, file(id));
        return c;
    }

    @Override
    public Cursor queryChildDocuments(String parent, String[] columns, String order) throws FileNotFoundException {
        final MatrixCursor c = new MatrixCursor(columns != null ? columns : COLUMNS);
        final File[] all = file(parent).listFiles();
        if (all != null) for (File f : all) if (!f.getName().startsWith(".")) row(c, f);
        return c;
    }

    @Override
    public boolean isChildDocument(String parent, String id) {
        return TOP.equals(parent) || id.equals(parent) || id.startsWith(parent + "/");
    }

    @Override
    public String getDocumentType(String id) throws FileNotFoundException {
        return type(file(id));
    }

    @Override
    public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal signal) throws FileNotFoundException {
        return ParcelFileDescriptor.open(file(id), ParcelFileDescriptor.parseMode(mode));
    }

    @Override
    public String createDocument(String parent, String type, String name) throws FileNotFoundException {
        final File folder = file(parent);
        final int dot = name.lastIndexOf('.');
        File f = new File(folder, name);
        for (int n = 2; f.exists(); n++) f = new File(folder, dot > 0 ? name.substring(0, dot) + " " + n + name.substring(dot) : name + " " + n);
        file(id(f));        // (inside the folder)
        try {
            if (Document.MIME_TYPE_DIR.equals(type) ? !f.mkdir() : !f.createNewFile()) throw new FileNotFoundException(name);
        } catch (IOException e) {
            throw new FileNotFoundException(name);
        }
        return id(f);
    }

    @Override
    public String renameDocument(String id, String name) throws FileNotFoundException {
        final File f = file(id), to = new File(f.getParentFile(), name);
        file(id(to));
        if (to.exists() || !f.renameTo(to)) throw new FileNotFoundException(name);
        return id(to);
    }

    @Override
    public void deleteDocument(String id) throws FileNotFoundException {
        if (TOP.equals(id) || !delete(file(id))) throw new FileNotFoundException(id);
    }

    private static boolean delete(File f) {
        final File[] all = f.listFiles();
        if (all != null) for (File inside : all) delete(inside);
        return f.delete();
    }
}
