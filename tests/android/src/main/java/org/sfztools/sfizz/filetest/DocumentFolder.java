// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

package org.sfztools.sfizz.filetest;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import java.io.FileNotFoundException;
import java.util.HashMap;
import java.util.Map;

/** Finds and opens the documents of a folder, for the native code. */
public class DocumentFolder {
    private final ContentResolver resolver;
    private final Uri tree;
    // The names and identifiers in each folder, since each query calls the provider
    private final Map<String, Map<String, String>> children = new HashMap<>();

    /** @param tree What the system gives when the user picks a folder. */
    public DocumentFolder(ContentResolver resolver, Uri tree) {
        this.resolver = resolver;
        this.tree = tree;
    }

    /** Returns the URI of the document with this path, or null. Used by one thread at a time. */
    public String find(String path) {
        String id = DocumentsContract.getTreeDocumentId(tree);
        for (String name : path.split("/")) {
            id = list(id).get(name);
            if (id == null)
                return null;
        }
        return DocumentsContract.buildDocumentUriUsingTree(tree, id).toString();
    }

    /** Returns a file descriptor that the caller has to close, or -1. Used by any thread. */
    public int open(String uri) {
        try {
            ParcelFileDescriptor descriptor = resolver.openFileDescriptor(Uri.parse(uri), "r");
            return descriptor != null ? descriptor.detachFd() : -1;
        } catch (FileNotFoundException | RuntimeException e) {
            return -1;
        }
    }

    private Map<String, String> list(String folderId) {
        Map<String, String> ids = children.get(folderId);
        if (ids != null)
            return ids;

        ids = new HashMap<>();
        String[] columns = { Document.COLUMN_DISPLAY_NAME, Document.COLUMN_DOCUMENT_ID };
        Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, folderId);
        try (Cursor cursor = resolver.query(uri, columns, null, null, null)) {
            while (cursor != null && cursor.moveToNext())
                ids.put(cursor.getString(0), cursor.getString(1));
        }
        children.put(folderId, ids);
        return ids;
    }
}
