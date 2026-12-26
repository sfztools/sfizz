// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

package org.sfztools.sfizz.filetest;

import android.content.res.AssetManager;

/**
 * Loads an SFZ file and renders one note. These functions throw an
 * IllegalStateException if a file is missing.
 */
public class Renderer {
    static {
        System.loadLibrary("sfizz_file_test");
    }

    public static native float[] renderFile(String path, int note);
    public static native float[] renderAsset(AssetManager assets, String path, int note);
    public static native float[] renderDocument(DocumentFolder folder, String path, int note);
}
