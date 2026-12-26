// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

package org.sfztools.sfizz.filetest;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import android.content.Context;
import android.net.Uri;
import android.provider.DocumentsContract;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

@RunWith(AndroidJUnit4.class)
public class FileSourceTest {
    private static final String INSTRUMENT = "Instruments/main.sfz";
    private static final String[] FILES = {
        INSTRUMENT, "Instruments/regions.sfzh", "looped_flute.wav", "kick.flac"
    };
    private static final int WAV_NOTE = 60;
    private static final int FLAC_NOTE = 62;

    private Context context;
    private File documents;

    @Before
    public void copyFiles() throws IOException {
        context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        documents = new File(context.getFilesDir(), "documents");
        for (String name : FILES) {
            File file = new File(documents, name);
            file.getParentFile().mkdirs();
            try (InputStream asset = context.getAssets().open(name)) {
                Files.copy(asset, file.toPath(), StandardCopyOption.REPLACE_EXISTING);
            }
        }
    }

    // What sfizz renders when it opens the files by path
    private float[] renderExpected(int note) {
        float[] expected = Renderer.renderFile(new File(documents, INSTRUMENT).getPath(), note);
        float peak = 0.0f;
        for (float sample : expected)
            peak = Math.max(peak, Math.abs(sample));

        assertTrue("Peak level: " + peak, peak > 0.01f);
        return expected;
    }

    private DocumentFolder openFolder() {
        Uri tree = DocumentsContract.buildTreeDocumentUri(
                TestDocumentsProvider.AUTHORITY, TestDocumentsProvider.ROOT_ID);
        return new DocumentFolder(context.getContentResolver(), tree);
    }

    @Test
    public void playsFromAssets() {
        for (int note : new int[] { WAV_NOTE, FLAC_NOTE }) {
            float[] rendered = Renderer.renderAsset(context.getAssets(), INSTRUMENT, note);
            assertArrayEquals(renderExpected(note), rendered, 0.0f);
        }
    }

    @Test
    public void playsFromDocuments() {
        for (int note : new int[] { WAV_NOTE, FLAC_NOTE }) {
            float[] rendered = Renderer.renderDocument(openFolder(), INSTRUMENT, note);
            assertArrayEquals(renderExpected(note), rendered, 0.0f);
        }
    }

    @Test
    public void reportsMissingFiles() {
        assertTrue(new File(documents, "kick.flac").delete());
        assertThrows(IllegalStateException.class,
                () -> Renderer.renderDocument(openFolder(), INSTRUMENT, WAV_NOTE));
        assertThrows(IllegalStateException.class,
                () -> Renderer.renderAsset(context.getAssets(), "missing.sfz", WAV_NOTE));
    }
}
