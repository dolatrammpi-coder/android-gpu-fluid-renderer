package com.fluidrenderer.app

import android.content.Context
import android.net.Uri
import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.File
import java.io.FileOutputStream
import java.util.zip.ZipInputStream

data class ImportedProject(
    val rootDir: File,
    val name: String,
    val defaultWidth: Int,
    val defaultHeight: Int,
    val defaultFps: Int,
    val totalFrames: Int
)

object StreamingZipExtractor {
    private const val BUFFER_SIZE = 64 * 1024 // Streaming 64 KB buffer — supports multi-GB ZIPs with no 96 MB cap

    fun extractAndValidate(context: Context, zipUri: Uri, targetDir: File): ImportedProject {
        if (targetDir.exists()) targetDir.deleteRecursively()
        targetDir.mkdirs()
        val canonicalRoot = targetDir.canonicalPath

        context.contentResolver.openInputStream(zipUri)?.use { rawIn ->
            ZipInputStream(BufferedInputStream(rawIn, BUFFER_SIZE)).use { zis ->
                val buf = ByteArray(BUFFER_SIZE)
                var entry = zis.nextEntry
                while (entry != null) {
                    val outFile = File(targetDir, entry.name)
                    if (!outFile.canonicalPath.startsWith(canonicalRoot)) {
                        throw SecurityException("Zip path traversal blocked: ${entry.name}")
                    }
                    if (entry.isDirectory) {
                        outFile.mkdirs()
                    } else {
                        outFile.parentFile?.mkdirs()
                        FileOutputStream(outFile).use { fos ->
                            var read: Int
                            while (zis.read(buf).also { read = it } != -1) {
                                fos.write(buf, 0, read)
                            }
                        }
                    }
                    zis.closeEntry()
                    entry = zis.nextEntry
                }
            }
        } ?: throw IllegalStateException("Unable to open ZIP stream")

        val manifestFile = File(targetDir, "manifest.json")
        require(manifestFile.exists()) { "Invalid project package: missing manifest.json" }
        val manifest = JSONObject(manifestFile.readText())
        val entryFiles = manifest.getJSONObject("entry_files")
        for (key in entryFiles.keys()) {
            val rel = entryFiles.getString(key)
            require(File(targetDir, rel).exists()) { "Missing project file: $rel" }
        }
        val shaders = manifest.getJSONObject("shaders")
        for (key in shaders.keys()) {
            val rel = shaders.getString(key)
            require(File(targetDir, rel).exists()) { "Missing shader file: $rel" }
        }

        val outDef = manifest.getJSONObject("output_defaults")
        return ImportedProject(
            rootDir = targetDir,
            name = manifest.optString("project_name", "GPU Fluid Project"),
            defaultWidth = outDef.optInt("width", 720),
            defaultHeight = outDef.optInt("height", 1280),
            defaultFps = outDef.optInt("fps", 30),
            totalFrames = outDef.optInt("total_frames", 150)
        )
    }
}
