package com.fluidrenderer.app

import android.content.Context
import android.net.Uri
import org.json.JSONArray
import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.File
import java.io.FileOutputStream
import java.io.InputStream
import java.util.UUID
import java.util.zip.ZipInputStream
import kotlin.math.roundToInt

data class ImportedProject(
    val rootDir: File,
    val name: String,
    val defaultWidth: Int,
    val defaultHeight: Int,
    val defaultFps: Int,
    val durationSeconds: Double,
    val fluidEnabled: Boolean,
    val formatName: String,
    val defaultQualityIndex: Int = 1
) {
    val totalFrames: Int get() = frameCount(defaultFps)
    fun frameCount(fps: Int): Int = (durationSeconds * fps).roundToInt().coerceAtLeast(1)
}

object StreamingZipExtractor {
    private const val BUFFER_SIZE = 64 * 1024
    private const val MAX_FILES = 20_000
    private const val MAX_FILE_BYTES = 2L * 1024 * 1024 * 1024
    private const val MAX_TOTAL_BYTES = 8L * 1024 * 1024 * 1024
    private const val DISK_RESERVE_BYTES = 128L * 1024 * 1024
    private const val MAX_JSON_BYTES = 4L * 1024 * 1024

    /** Stream into a separate directory; a bad ZIP never destroys the active project. */
    fun extractAndValidate(context: Context, zipUri: Uri, targetDir: File): ImportedProject {
        val input = context.contentResolver.openInputStream(zipUri) ?: error("Unable to open ZIP stream")
        return input.use { extractAndValidate(it, targetDir) { projectRoot -> installShaders(context, projectRoot) } }
    }

    internal fun extractAndValidate(input: InputStream, targetDir: File, installRuntime: (File) -> Unit = {}): ImportedProject {
        val parent = targetDir.parentFile ?: error("Project storage is unavailable")
        require(parent.exists() || parent.mkdirs()) { "Cannot create project storage" }
        val staging = File(parent, "import_${UUID.randomUUID()}")
        val backup = File(parent, "previous_${UUID.randomUUID()}")
        require(staging.mkdirs()) { "Cannot create import directory" }
        try {
            val rootPath = staging.canonicalPath + File.separator
            val seen = HashSet<String>()
            var totalBytes = 0L
            var fileCount = 0
            ZipInputStream(BufferedInputStream(input, BUFFER_SIZE)).use { zip ->
                val buffer = ByteArray(BUFFER_SIZE)
                while (true) {
                    val entry = zip.nextEntry ?: break
                    require(++fileCount <= MAX_FILES) { "ZIP has too many entries (limit $MAX_FILES)" }
                    val name = entry.name
                    require(name.isNotBlank() && name.length <= 1024 && !name.startsWith('/') && !name.contains('\\') && !name.contains('\u0000') && !name.contains(':')) { "Unsafe ZIP path: $name" }
                    require(name.split('/').none { it == ".." }) { "ZIP path traversal blocked: $name" }
                    val output = File(staging, name).canonicalFile
                    require(output.path.startsWith(rootPath)) { "ZIP path traversal blocked: $name" }
                    require(seen.add(output.path)) { "Duplicate ZIP entry: $name" }
                    if (entry.isDirectory) {
                        require(output.mkdirs() || output.isDirectory) { "Cannot create ZIP directory: $name" }
                    } else {
                        require(entry.size <= MAX_FILE_BYTES) { "ZIP entry exceeds 2 GiB: $name" }
                        require(output.parentFile?.let { it.mkdirs() || it.isDirectory } == true) { "Cannot create ZIP directory" }
                        require(staging.usableSpace > DISK_RESERVE_BYTES) { "Not enough free space to import this project" }
                        var fileBytes = 0L
                        var sinceSpaceCheck = 0L
                        FileOutputStream(output).use { out ->
                            while (true) {
                                val count = zip.read(buffer)
                                if (count < 0) break
                                if (count == 0) continue
                                fileBytes += count
                                totalBytes += count
                                sinceSpaceCheck += count
                                require(fileBytes <= MAX_FILE_BYTES && totalBytes <= MAX_TOTAL_BYTES) { "Expanded ZIP exceeds the 2 GiB per-file or 8 GiB total limit" }
                                if (sinceSpaceCheck >= 16L * 1024 * 1024) {
                                    require(staging.usableSpace > DISK_RESERVE_BYTES) { "Not enough free space to finish importing" }
                                    sinceSpaceCheck = 0
                                }
                                out.write(buffer, 0, count)
                            }
                        }
                    }
                    zip.closeEntry() // checks the CRC before accepting the file
                }
            }
            require(fileCount > 0) { "The selected ZIP is empty" }
            val projectRoot = findProjectRoot(staging)
            val metadata = readProject(projectRoot)
            installRuntime(projectRoot)
            val relativeRoot = projectRoot.relativeTo(staging).path
            if (targetDir.exists()) require(targetDir.renameTo(backup)) { "Cannot replace the previous project" }
            if (!staging.renameTo(targetDir)) {
                if (backup.exists()) backup.renameTo(targetDir)
                error("Cannot finish importing this project")
            }
            backup.deleteRecursively()
            return metadata.copy(rootDir = if (relativeRoot.isEmpty()) targetDir else File(targetDir, relativeRoot))
        } finally {
            staging.deleteRecursively()
            // If replacement failed, keep the backup until restoration succeeds.
            if (backup.exists() && !targetDir.exists()) backup.renameTo(targetDir)
        }
    }

    private fun findProjectRoot(staging: File): File {
        fun isRoot(dir: File) = File(dir, "project.json").isFile || File(dir, "manifest.json").isFile
        if (isRoot(staging)) return staging
        val matches = staging.walkTopDown().maxDepth(4)
            .onEnter { it.name != "__MACOSX" }
            .filter { it.isDirectory && isRoot(it) }.toList()
        require(matches.size == 1) {
            if (matches.isEmpty()) "Missing project.json or manifest.json (including wrapped ZIP folders)"
            else "ZIP contains multiple projects; import one project at a time"
        }
        return matches.single()
    }

    private fun safeFile(root: File, relative: String): File {
        require(relative.isNotBlank() && !relative.startsWith('/') && !relative.contains('\\') && !relative.contains(':') && !relative.contains('\u0000') && relative.split('/').none { it == ".." || it.isEmpty() }) { "Unsafe project path: $relative" }
        val file = File(root, relative).canonicalFile
        require(file.path.startsWith(root.canonicalPath + File.separator)) { "Asset escapes project directory: $relative" }
        require(file.isFile) { "Missing project file: $relative" }
        return file
    }

    private fun json(file: File): JSONObject {
        require(file.isFile && file.length() in 1..MAX_JSON_BYTES) { "Missing, empty or oversized JSON: ${file.name}" }
        return JSONObject(file.readText(Charsets.UTF_8))
    }

    private fun number(obj: JSONObject, key: String, fallback: Double): Double {
        if (!obj.has(key)) return fallback
        val value = obj.get(key)
        require(value is Number && value.toDouble().isFinite()) { "$key must be a finite number" }
        return value.toDouble()
    }

    private fun integer(obj: JSONObject, key: String, fallback: Int): Int {
        val value = number(obj, key, fallback.toDouble())
        require(value >= Int.MIN_VALUE && value <= Int.MAX_VALUE && value % 1.0 == 0.0) { "$key must be an integer" }
        return value.toInt()
    }

    private fun boolean(obj: JSONObject, key: String, fallback: Boolean): Boolean {
        if (!obj.has(key)) return fallback
        val value = obj.get(key)
        require(value is Boolean) { "$key must be true or false" }
        return value
    }

    private fun text(obj: JSONObject, key: String, fallback: String = ""): String {
        if (!obj.has(key)) return fallback
        val value = obj.get(key)
        require(value is String) { "$key must be text" }
        return value
    }

    private fun objectOrEmpty(obj: JSONObject, key: String): JSONObject {
        if (!obj.has(key)) return JSONObject()
        require(obj.get(key) is JSONObject) { "$key must be an object" }
        return obj.getJSONObject(key)
    }

    private fun validateFileMap(root: File, map: JSONObject) {
        for (key in map.keys()) safeFile(root, text(map, key))
    }

    private fun validateEnvironment(root: File, env: JSONObject) {
        for (key in listOf("hdri", "ibl", "sky")) if (env.has(key)) safeFile(root, text(env, key))
    }

    private fun validateModels(root: File, models: JSONArray) {
        for (i in 0 until models.length()) {
            val model = models.getJSONObject(i)
            safeFile(root, text(model, "path"))
            if (model.has("wet_mud_albedo")) safeFile(root, text(model, "wet_mud_albedo"))
        }
    }

    private fun entry(entries: JSONObject, key: String, fallback: String): String =
        text(entries, key, text(entries, "${key}_json", fallback))

    internal fun readProject(root: File): ImportedProject {
        val glbProject = File(root, "project.json").isFile
        val manifest = json(File(root, if (glbProject) "project.json" else "manifest.json"))
        if (glbProject) require(integer(manifest, "version", 1) == 1) { "Unsupported project.json version (expected 1)" }
        val output = objectOrEmpty(manifest, if (glbProject) "output" else "output_defaults")
        val water = objectOrEmpty(manifest, "water")
        val fluid = if (glbProject) boolean(water, "enabled", false) else boolean(manifest, "fluid_enabled", true)
        val entries = objectOrEmpty(if (glbProject) water else manifest, if (glbProject) "files" else "entry_files")
        if (!glbProject || fluid) validateFileMap(root, entries)
        if (!glbProject) validateFileMap(root, objectOrEmpty(manifest, "shaders"))
        val width = integer(output, "width", 720)
        var portraitHeight = (width * 16.0 / 9).roundToInt()
        if (portraitHeight % 2 != 0) portraitHeight++
        val height = integer(output, "height", if (glbProject) portraitHeight else 1280)
        var fps = integer(output, "fps", 30)
        val durationKey = if (glbProject) "seconds" else "duration_seconds"
        var seconds = number(output, durationKey, if (output.has("total_frames") && fps > 0) integer(output, "total_frames", 150).toDouble() / fps else 5.0)
        var assetName = "GPU Water Project"
        if (glbProject) {
            val asset = safeFile(root, text(manifest, "renderAsset"))
            require(asset.extension.equals("glb", true) || asset.extension.equals("gltf", true)) { "renderAsset must be a GLB or glTF file" }
            assetName = asset.nameWithoutExtension
            validateEnvironment(root, objectOrEmpty(manifest, "environment"))
            if (manifest.has("models")) validateModels(root, manifest.getJSONArray("models"))
            if (manifest.has("timeline")) json(safeFile(root, text(manifest, "timeline")))
        } else {
            val scene = json(safeFile(root, entry(entries, "scene", "scene.json")))
            validateEnvironment(root, objectOrEmpty(scene, "environment"))
            if (scene.has("models")) validateModels(root, scene.getJSONArray("models"))
            val timelineName = entry(entries, "timeline", "timeline.json")
            if (File(root, timelineName).isFile) {
                val timeline = json(safeFile(root, timelineName))
                fps = integer(timeline, "fps", fps)
                seconds = number(timeline, "duration_seconds", if (timeline.has("total_frames") && fps > 0) integer(timeline, "total_frames", 150).toDouble() / fps else seconds)
            }
        }
        if (fluid) {
            val dir = text(water, "config_dir", "fluid")
            json(safeFile(root, entry(entries, "emitter", "$dir/emitter.json")))
            json(safeFile(root, entry(entries, "simulation", "$dir/simulation.json")))
            val collision = json(safeFile(root, entry(entries, "collision", "$dir/collision.json")))
            val terrain = objectOrEmpty(collision, "terrain_heightfield")
            if (terrain.has("texture")) safeFile(root, text(terrain, "texture"))
            if (water.has("timeline")) json(safeFile(root, text(water, "timeline")))
            if (water.has("wet_mud_albedo")) safeFile(root, text(water, "wet_mud_albedo"))
        }
        require(width in 16..8192 && height in 16..8192 && width % 2 == 0 && height % 2 == 0) { "Output dimensions must be even values from 16 to 8192" }
        require(fps in 1..120 && seconds > 0 && seconds <= 7200) { "Invalid frame rate or duration (fps 1–120, duration up to 7200 seconds)" }
        return ImportedProject(
            root, text(manifest, "name", text(manifest, "project_name", assetName)), width, height, fps, seconds,
            fluid, if (glbProject) if (fluid) "Animated GLB + GPU water" else "Animated GLB" else "Real Water",
            if (glbProject) integer(output, "profile", 1).coerceIn(0, 2) else 1
        )
    }

    private fun installShaders(context: Context, root: File) {
        val directory = File(root, "shaders")
        require(directory.mkdirs() || directory.isDirectory) { "Cannot install render shaders" }
        for (name in context.assets.list("shaders").orEmpty()) {
            val target = File(directory, name)
            if (!target.exists()) context.assets.open("shaders/$name").use { input -> target.outputStream().use { input.copyTo(it) } }
            // Animated vertex layout is renderer-owned. Keep the older project
            // PBR pair untouched; all project water/compute overrides remain active.
            if (name == "pbr_scene.vert" || name == "pbr_scene.frag") {
                context.assets.open("shaders/$name").use { input ->
                    File(directory, "_engine_$name").outputStream().use { input.copyTo(it) }
                }
            }
        }
    }
}
