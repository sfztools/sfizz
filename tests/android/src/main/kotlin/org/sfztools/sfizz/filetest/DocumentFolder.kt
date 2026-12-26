// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

package org.sfztools.sfizz.filetest

import android.content.ContentResolver
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import java.io.FileNotFoundException

/**
 * Finds and opens the documents of a folder, for the native code.
 *
 * @param tree What the system gives when the user picks a folder.
 */
class DocumentFolder(private val resolver: ContentResolver, private val tree: Uri) {
    // The identifiers by name in each folder, since each query calls the provider
    private val children = mutableMapOf<String, Map<String, String>>()

    /** Returns the URI of the document with this path, or null. Used by one thread at a time. */
    fun find(path: String): String? {
        var id = DocumentsContract.getTreeDocumentId(tree)
        for (name in path.split('/'))
            id = children.getOrPut(id) { list(id) }[name] ?: return null

        return DocumentsContract.buildDocumentUriUsingTree(tree, id).toString()
    }

    /** Returns a file descriptor that the caller has to close, or -1. Used by any thread. */
    fun open(uri: String): Int =
        try {
            resolver.openFileDescriptor(Uri.parse(uri), "r")?.detachFd() ?: -1
        } catch (e: FileNotFoundException) {
            -1
        } catch (e: RuntimeException) {
            -1
        }

    private fun list(folderId: String): Map<String, String> {
        val uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, folderId)
        val columns = arrayOf(Document.COLUMN_DISPLAY_NAME, Document.COLUMN_DOCUMENT_ID)
        val ids = mutableMapOf<String, String>()
        resolver.query(uri, columns, null, null, null)?.use { cursor ->
            while (cursor.moveToNext())
                ids[cursor.getString(0)] = cursor.getString(1)
        }
        return ids
    }
}
