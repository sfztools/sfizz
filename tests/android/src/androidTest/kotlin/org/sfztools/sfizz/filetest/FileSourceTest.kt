// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

package org.sfztools.sfizz.filetest

import android.content.Context
import android.provider.DocumentsContract
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import java.io.File
import kotlin.math.abs
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith

private const val INSTRUMENT = "Instruments/main.sfz"
private val FILES = listOf(INSTRUMENT, "Instruments/regions.sfzh", "looped_flute.wav", "kick.flac")
private const val WAV_NOTE = 60
private const val FLAC_NOTE = 62

@RunWith(AndroidJUnit4::class)
class FileSourceTest {
    private val context: Context = InstrumentationRegistry.getInstrumentation().targetContext
    private val documents = File(context.filesDir, "documents")

    @Before
    fun copyFiles() {
        for (name in FILES) {
            val file = File(documents, name)
            file.parentFile!!.mkdirs()
            context.assets.open(name).use { asset ->
                file.outputStream().use { asset.copyTo(it) }
            }
        }
    }

    // What sfizz renders when it opens the files by path
    private fun renderExpected(note: Int): FloatArray {
        val expected = Renderer.renderFile(File(documents, INSTRUMENT).path, note)
        val peak = expected.maxOf { abs(it) }
        assertTrue("Peak level: $peak", peak > 0.01f)
        return expected
    }

    private fun openFolder(): DocumentFolder {
        val tree = DocumentsContract.buildTreeDocumentUri(
            TestDocumentsProvider.AUTHORITY, TestDocumentsProvider.ROOT_ID
        )
        return DocumentFolder(context.contentResolver, tree)
    }

    @Test
    fun playsFromAssets() {
        for (note in listOf(WAV_NOTE, FLAC_NOTE)) {
            val rendered = Renderer.renderAsset(context.assets, INSTRUMENT, note)
            assertArrayEquals(renderExpected(note), rendered, 0.0f)
        }
    }

    @Test
    fun playsFromDocuments() {
        for (note in listOf(WAV_NOTE, FLAC_NOTE)) {
            val rendered = Renderer.renderDocument(openFolder(), INSTRUMENT, note)
            assertArrayEquals(renderExpected(note), rendered, 0.0f)
        }
    }

    @Test
    fun reportsMissingFiles() {
        assertTrue(File(documents, "kick.flac").delete())
        val missingSample = assertThrows(IllegalStateException::class.java) {
            Renderer.renderDocument(openFolder(), INSTRUMENT, WAV_NOTE)
        }
        assertTrue("Message: ${missingSample.message}", missingSample.message!!.contains("kick.flac"))
        val missingInstrument = assertThrows(IllegalStateException::class.java) {
            Renderer.renderAsset(context.assets, "missing.sfz", WAV_NOTE)
        }
        assertTrue("Message: ${missingInstrument.message}", missingInstrument.message!!.contains("missing.sfz"))
    }
}
