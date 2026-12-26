// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

package org.sfztools.sfizz.filetest;

import android.database.Cursor;
import android.database.MatrixCursor;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;
import android.util.Base64;
import java.io.File;
import java.io.FileNotFoundException;
import java.nio.charset.StandardCharsets;

/**
 * Stands in for the provider of a folder that the user picked. It serves the
 * "documents" folder of the application. The identifiers of its documents do not
 * show their paths, as with some cloud storage.
 */
public class TestDocumentsProvider extends DocumentsProvider {
    public static final String AUTHORITY = "org.sfztools.sfizz.filetest.documents";
    public static final String ROOT_ID = idOf("");

    private static final String[] ROOT_COLUMNS = {
        Root.COLUMN_ROOT_ID, Root.COLUMN_DOCUMENT_ID, Root.COLUMN_TITLE, Root.COLUMN_FLAGS
    };
    private static final String[] DOCUMENT_COLUMNS = {
        Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE,
        Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED, Document.COLUMN_FLAGS
    };

    private static String idOf(String path) {
        return "id" + Base64.encodeToString(path.getBytes(StandardCharsets.UTF_8),
                Base64.URL_SAFE | Base64.NO_WRAP | Base64.NO_PADDING);
    }

    private static String pathOf(String id) {
        return new String(Base64.decode(id.substring(2), Base64.URL_SAFE), StandardCharsets.UTF_8);
    }

    private File fileOf(String id) throws FileNotFoundException {
        File file = new File(new File(getContext().getFilesDir(), "documents"), pathOf(id));
        if (!file.exists())
            throw new FileNotFoundException(id);

        return file;
    }

    private static void addRow(MatrixCursor cursor, String id, File file) {
        cursor.newRow()
                .add(Document.COLUMN_DOCUMENT_ID, id)
                .add(Document.COLUMN_DISPLAY_NAME, file.getName())
                .add(Document.COLUMN_MIME_TYPE,
                        file.isDirectory() ? Document.MIME_TYPE_DIR : "application/octet-stream")
                .add(Document.COLUMN_SIZE, file.length())
                .add(Document.COLUMN_LAST_MODIFIED, file.lastModified())
                .add(Document.COLUMN_FLAGS, 0);
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Cursor queryRoots(String[] projection) {
        MatrixCursor cursor = new MatrixCursor(projection != null ? projection : ROOT_COLUMNS);
        cursor.newRow()
                .add(Root.COLUMN_ROOT_ID, "root")
                .add(Root.COLUMN_DOCUMENT_ID, ROOT_ID)
                .add(Root.COLUMN_TITLE, "sfizz file test")
                .add(Root.COLUMN_FLAGS, Root.FLAG_SUPPORTS_IS_CHILD);
        return cursor;
    }

    @Override
    public Cursor queryDocument(String id, String[] projection) throws FileNotFoundException {
        MatrixCursor cursor = new MatrixCursor(projection != null ? projection : DOCUMENT_COLUMNS);
        addRow(cursor, id, fileOf(id));
        return cursor;
    }

    @Override
    public Cursor queryChildDocuments(String parentId, String[] projection, String sortOrder)
            throws FileNotFoundException {
        MatrixCursor cursor = new MatrixCursor(projection != null ? projection : DOCUMENT_COLUMNS);
        File[] children = fileOf(parentId).listFiles();
        if (children != null) {
            for (File child : children)
                addRow(cursor, idOf(pathOf(parentId) + "/" + child.getName()), child);
        }
        return cursor;
    }

    @Override
    public boolean isChildDocument(String parentId, String id) {
        return pathOf(id).startsWith(pathOf(parentId) + "/");
    }

    @Override
    public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal signal)
            throws FileNotFoundException {
        return ParcelFileDescriptor.open(fileOf(id), ParcelFileDescriptor.parseMode(mode));
    }
}
