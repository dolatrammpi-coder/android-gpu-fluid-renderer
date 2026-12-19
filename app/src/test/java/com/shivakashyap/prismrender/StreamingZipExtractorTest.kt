package com.shivakashyap.prismrender

import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

class StreamingZipExtractorTest {
    @get:Rule val temporary = TemporaryFolder()
    private val projectJson = """{"version":1,"renderAsset":"assets/scene.glb","output":{"width":720,"fps":30,"seconds":60}}"""

    private fun zip(vararg files: Pair<String, String>): ByteArray {
        val bytes = ByteArrayOutputStream()
        ZipOutputStream(bytes).use { output ->
            files.forEach { (name, content) ->
                output.putNextEntry(ZipEntry(name))
                output.write(content.toByteArray())
                output.closeEntry()
            }
        }
        return bytes.toByteArray()
    }
    private fun extract(bytes: ByteArray, target: File = File(temporary.root, "active")): ImportedProject =
        StreamingZipExtractor.extractAndValidate(ByteArrayInputStream(bytes), target)

    @Test fun animatedProjectKeepsDurationAtBothFrameRates() {
        val project = extract(zip("project.json" to projectJson, "assets/scene.glb" to "glTF"))
        assertFalse(project.fluidEnabled)
        assertEquals("Animated GLB", project.formatName)
        assertEquals(1280, project.defaultHeight)
        assertEquals(1800, project.totalFrames)
        assertEquals(1440, project.frameCount(24))
        assertEquals(60.0, project.durationSeconds, 0.0)
        assertTrue(File(project.rootDir, "assets/scene.glb").isFile)
    }

    @Test fun wrappedProjectFolderIsResolvedAfterTransactionalRename() {
        val project = extract(zip("export/scene/project.json" to projectJson, "export/scene/assets/scene.glb" to "glTF", "README.txt" to "Read me"))
        assertEquals(File(temporary.root, "active/export/scene").canonicalFile, project.rootDir.canonicalFile)
        assertTrue(File(project.rootDir, "project.json").isFile)
    }

    @Test fun existingWaterManifestAndTimelineAreAccepted() {
        val project = extract(zip(
            "manifest.json" to """{"project_name":"V7 Water","output_defaults":{"width":720,"height":1280,"fps":30,"duration_seconds":5},"entry_files":{"scene":"scene.json","timeline":"timeline.json"}}""",
            "scene.json" to """{"models":[]}""",
            "timeline.json" to """{"duration_seconds":11,"fps":24,"total_frames":264}""",
            "fluid/emitter.json" to "{}", "fluid/simulation.json" to "{}", "fluid/collision.json" to "{}"
        ))
        assertTrue(project.fluidEnabled)
        assertEquals("V7 Water", project.name)
        assertEquals(264, project.totalFrames)
        assertEquals(330, project.frameCount(30))
    }

    @Test fun explicitWaterProjectRequiresItsSimulationFiles() {
        val combined = """{"renderAsset":"assets/scene.glb","output":{"seconds":60},"water":{"enabled":true,"start_seconds":42,"end_seconds":60}}"""
        assertThrows(IllegalArgumentException::class.java) { extract(zip("project.json" to combined, "assets/scene.glb" to "glTF")) }
        val project = extract(zip("project.json" to combined, "assets/scene.glb" to "glTF",
            "fluid/emitter.json" to "{}", "fluid/simulation.json" to "{}", "fluid/collision.json" to "{}"))
        assertTrue(project.fluidEnabled)
        assertEquals("Animated GLB + GPU water", project.formatName)
    }

    @Test fun failedImportPreservesExistingProjectAndCleansStaging() {
        val target = File(temporary.root, "active").apply { mkdirs() }
        File(target, "keep.txt").writeText("original")
        assertThrows(IllegalArgumentException::class.java) { extract(zip("project.json" to projectJson), target) }
        assertEquals("original", File(target, "keep.txt").readText())
        assertEquals(listOf("active"), temporary.root.list()?.sorted())
    }

    @Test fun pathTraversalAndPrefixSiblingEscapeAreRejected() {
        assertThrows(IllegalArgumentException::class.java) {
            extract(zip("../active_escape/payload.txt" to "bad", "project.json" to projectJson, "assets/scene.glb" to "glTF"))
        }
        assertFalse(File(temporary.root, "active_escape").exists())
        val invalidAsset = """{"renderAsset":"../outside.glb"}"""
        File(temporary.root, "outside.glb").writeText("keep")
        assertThrows(IllegalArgumentException::class.java) { extract(zip("project.json" to invalidAsset)) }
        assertEquals("keep", File(temporary.root, "outside.glb").readText())
    }

    @Test fun duplicateCanonicalPathsAreRejected() {
        assertThrows(IllegalArgumentException::class.java) {
            extract(zip("project.json" to projectJson, "assets/scene.glb" to "first", "assets/./scene.glb" to "second"))
        }
    }

    @Test fun malformedTypedMetadataFailsBeforeReplacingProject() {
        assertThrows(IllegalArgumentException::class.java) {
            extract(zip("project.json" to """{"renderAsset":"assets/scene.glb","output":{"width":"720"}}""", "assets/scene.glb" to "glTF"))
        }
        assertThrows(IllegalArgumentException::class.java) {
            extract(zip("project.json" to """{"renderAsset":"assets/scene.glb","water":{"enabled":"true"}}""", "assets/scene.glb" to "glTF"))
        }
    }

    @Test fun ambiguousMultipleProjectsAreRejected() {
        assertThrows(IllegalArgumentException::class.java) {
            extract(zip("a/project.json" to projectJson, "a/assets/scene.glb" to "glTF", "b/project.json" to projectJson, "b/assets/scene.glb" to "glTF"))
        }
    }
}
