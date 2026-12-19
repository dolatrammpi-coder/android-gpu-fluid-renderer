package com.shivakashyap.prismrender

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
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
    val defaultQualityIndex: Int = 1,
    val materialReport: String = ""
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

    /** Import an unzipped project folder directly from phone storage via SAF (e.g. /sdcard/CodedShorts3D/...). */
    fun importFromFolder(context: Context, treeUri: Uri, targetDir: File): ImportedProject {
        val tree = DocumentFile.fromTreeUri(context, treeUri) ?: error("Unable to open selected folder")
        require(tree.isDirectory && tree.canRead()) { "Selected folder is not readable" }
        val parent = targetDir.parentFile ?: error("Project storage is unavailable")
        require(parent.exists() || parent.mkdirs()) { "Cannot create project storage" }
        val staging = File(parent, "folder_import_${UUID.randomUUID()}")
        val backup = File(parent, "previous_${UUID.randomUUID()}")
        require(staging.mkdirs()) { "Cannot create folder import staging directory" }
        try {
            val rootPath = staging.canonicalPath + File.separator
            val buffer = ByteArray(BUFFER_SIZE)
            var fileCount = 0
            var totalBytes = 0L

            fun copyNode(node: DocumentFile, relDir: String) {
                for (child in node.listFiles()) {
                    val rawName = child.name ?: continue
                    if (rawName == "__MACOSX" || rawName == ".DS_Store") continue
                    require(rawName.isNotBlank() && rawName != "." && rawName != ".." && !rawName.contains('/') && !rawName.contains('\\') && !rawName.contains('\u0000')) {
                        "Unsafe folder entry name: $rawName"
                    }
                    val relPath = if (relDir.isEmpty()) rawName else "$relDir/$rawName"
                    val outFile = File(staging, relPath).canonicalFile
                    require(outFile.path.startsWith(rootPath)) { "Folder path traversal blocked: $relPath" }
                    if (child.isDirectory) {
                        require(outFile.mkdirs() || outFile.isDirectory) { "Cannot create directory: $relPath" }
                        copyNode(child, relPath)
                    } else if (child.isFile) {
                        require(++fileCount <= MAX_FILES) { "Folder has too many files (limit $MAX_FILES)" }
                        require(outFile.parentFile?.let { it.mkdirs() || it.isDirectory } == true) { "Cannot create parent directory" }
                        require(staging.usableSpace > DISK_RESERVE_BYTES) { "Not enough free space to import this folder" }
                        val input = context.contentResolver.openInputStream(child.uri) ?: error("Unable to read $relPath")
                        var fileBytes = 0L
                        var sinceSpaceCheck = 0L
                        input.use { src ->
                            FileOutputStream(outFile).use { dst ->
                                while (true) {
                                    val count = src.read(buffer)
                                    if (count < 0) break
                                    if (count == 0) continue
                                    fileBytes += count
                                    totalBytes += count
                                    sinceSpaceCheck += count
                                    require(fileBytes <= MAX_FILE_BYTES && totalBytes <= MAX_TOTAL_BYTES) { "Project folder exceeds size limit" }
                                    if (sinceSpaceCheck >= 16L * 1024 * 1024) {
                                        require(staging.usableSpace > DISK_RESERVE_BYTES) { "Not enough free space to finish importing" }
                                        sinceSpaceCheck = 0
                                    }
                                    dst.write(buffer, 0, count)
                                }
                            }
                        }
                    }
                }
            }

            copyNode(tree, "")
            require(fileCount > 0) { "The selected folder is empty" }
            val projectRoot = findProjectRoot(staging)
            val metadata = readProject(projectRoot)
            installShaders(context, projectRoot)
            val relativeRoot = projectRoot.relativeTo(staging).path
            if (targetDir.exists()) require(targetDir.renameTo(backup)) { "Cannot replace the previous project" }
            if (!staging.renameTo(targetDir)) {
                if (backup.exists()) backup.renameTo(targetDir)
                error("Cannot finish importing this project folder")
            }
            backup.deleteRecursively()
            return metadata.copy(rootDir = if (relativeRoot.isEmpty()) targetDir else File(targetDir, relativeRoot))
        } finally {
            staging.deleteRecursively()
            if (backup.exists() && !targetDir.exists()) backup.renameTo(targetDir)
        }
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
            else "Project contains multiple project.json/manifest.json roots; select one project folder at a time"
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

    private fun describeMaterials(file: File): String = runCatching {
        val doc = if (file.extension.equals("glb",true)) {
            java.io.DataInputStream(file.inputStream().buffered()).use { stream ->
                fun word() = Integer.reverseBytes(stream.readInt())
                require(word()==0x46546c67 && word()==2)
                word()
                val length=word()
                require(length in 1..8388608 && word()==0x4e4f534a)
                val bytes=ByteArray(length)
                stream.readFully(bytes)
                JSONObject(String(bytes, Charsets.UTF_8))
            }
        } else {
            require(file.length() <= 8388608)
            JSONObject(file.readText())
        }
        val materials=doc.optJSONArray("materials") ?: JSONArray()
        val images=doc.optJSONArray("images") ?: JSONArray()
        val textures=doc.optJSONArray("textures") ?: JSONArray()
        val features=linkedSetOf<String>()
        val details=StringBuilder()
        fun number(value: Double) = value.toString().removeSuffix(".0")
        fun vector(obj: JSONObject?, key: String, size: Int, fallback: Double): String {
            val values = obj?.optJSONArray(key)
            return (0 until size).joinToString(", ") { number(values?.optDouble(it, fallback) ?: fallback) }
        }
        fun layer(obj: JSONObject?, key: String): String {
            if (obj == null) return "absent"
            val value = obj.optDouble(key, 0.0)
            return if (value == 0.0) "0 (off)" else number(value)
        }
        val issues=linkedSetOf<String>()
        val supported=setOf("KHR_materials_clearcoat","KHR_materials_sheen","KHR_materials_transmission",
            "KHR_materials_unlit","KHR_materials_emissive_strength","KHR_texture_transform","KHR_mesh_quantization")
        for (list in listOf("extensionsUsed","extensionsRequired")) {
            val ext=doc.optJSONArray(list) ?: continue
            for (i in 0 until ext.length()) {
                val key=ext.getString(i)
                if (key !in supported) issues.add(if(list=="extensionsRequired") "Unsupported required extension: $key" else "Unsupported: $key")
            }
        }
        for (i in 0 until materials.length()) {
            val mat=materials.getJSONObject(i)
            val ext=mat.optJSONObject("extensions")
            val label = mat.optString("name", "").trim().ifBlank { "Material ${i+1}" }.take(96)
            val maps = mutableListOf<String>()
            val groups=mutableListOf(mat)
            mat.optJSONObject("pbrMetallicRoughness")?.let { groups.add(it) }
            for (key in supported) ext?.optJSONObject(key)?.let {
                features.add(key.removePrefix("KHR_materials_"))
                groups.add(it)
            }
            for (group in groups) for (key in group.keys()) {
                if(!key.endsWith("Texture")) continue
                val index=group.optJSONObject(key)?.optInt("index",-1) ?: -1
                val source=textures.optJSONObject(index)?.optInt("source",-1) ?: -1
                maps.add(key.removeSuffix("Texture") + if (source in 0 until images.length()) " → image ${source+1}" else " (missing)")
                if(source !in 0 until images.length()) issues.add("$label • missing $key")
            }
            if (i >= 200) continue
            val pbr = mat.optJSONObject("pbrMetallicRoughness")
            val coat = ext?.optJSONObject("KHR_materials_clearcoat")
            val sheen = ext?.optJSONObject("KHR_materials_sheen")
            val glass = ext?.optJSONObject("KHR_materials_transmission")
            details.apply {
                append("\n\n#${i+1}  $label")
                if (ext?.has("KHR_materials_unlit") == true) append(" • unlit")
                append("\nBase RGBA ${vector(pbr, "baseColorFactor", 4, 1.0)}")
                append("\nMetallic ${number(pbr?.optDouble("metallicFactor", 1.0) ?: 1.0)}")
                append(" • Roughness ${number(pbr?.optDouble("roughnessFactor", 1.0) ?: 1.0)}")
                append("\nAlpha ${mat.optString("alphaMode", "OPAQUE")}")
                append(" • Emission RGB ${vector(mat, "emissiveFactor", 3, 0.0)}")
                append("\nClearcoat ${layer(coat, "clearcoatFactor")}")
                if (coat != null) append(" • Roughness ${number(coat.optDouble("clearcoatRoughnessFactor", 0.0))}")
                append("\nSheen ")
                if (sheen == null) append("absent") else {
                    val color = vector(sheen, "sheenColorFactor", 3, 0.0)
                    append(if (color == "0, 0, 0") "0 (off)" else "RGB $color")
                    append(" • Roughness ${number(sheen.optDouble("sheenRoughnessFactor", 0.0))}")
                }
                append("\nThin glass (transmission) ${layer(glass, "transmissionFactor")}")
                append("\nMaps: ${maps.joinToString().ifEmpty { "none" }}")
            }
        }
        for(i in 0 until images.length()) {
            val uri=images.getJSONObject(i).optString("uri","")
            if(uri.isNotEmpty() && !uri.startsWith("data:") && !File(file.parentFile,Uri.decode(uri)).isFile)
                issues.add("Missing image ${i+1}")
        }
        buildString {
            append("${file.name} • ${materials.length()} materials • ${images.length()} images")
            append("\nGLB settings (includes defaults, before shader overrides)")
            if(features.isNotEmpty()) append("\n"+features.joinToString())
            else append("\nNo clearcoat, sheen or transmission declared.")
            if(issues.isNotEmpty()) append("\n"+issues.take(8).joinToString("\n"))
            append(details)
            if (materials.length() > 200) append("\nShowing first 200 materials.")
        }
    }.getOrElse { "${file.name} • metadata unavailable" }

    private fun validateModels(root: File, models: JSONArray, files: MutableSet<File>) {
        for (i in 0 until models.length()) {
            val model = models.getJSONObject(i)
            files.add(safeFile(root, text(model, "path")))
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
        val files=linkedSetOf<File>()
        if (glbProject) {
            val asset = safeFile(root, text(manifest, "renderAsset"))
            require(asset.extension.equals("glb", true) || asset.extension.equals("gltf", true)) { "renderAsset must be a GLB or glTF file" }
            files.add(asset)
            assetName = asset.nameWithoutExtension
            validateEnvironment(root, objectOrEmpty(manifest, "environment"))
            if (manifest.has("models")) validateModels(root, manifest.getJSONArray("models"), files)
            if (manifest.has("timeline")) json(safeFile(root, text(manifest, "timeline")))
        } else {
            val scene = json(safeFile(root, entry(entries, "scene", "scene.json")))
            validateEnvironment(root, objectOrEmpty(scene, "environment"))
            if (scene.has("models")) validateModels(root, scene.getJSONArray("models"), files)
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
            if (glbProject) integer(output, "profile", 1).coerceIn(0, 2) else 1,
            files.joinToString("\n\n") { describeMaterials(it) }
        )
    }

    private fun installShaders(context: Context, root: File) {
        val directory = File(root, "shaders")
        require(directory.mkdirs() || directory.isDirectory) { "Cannot install render shaders" }
        for (name in context.assets.list("shaders").orEmpty()) {
            val target = File(directory, name)
            if (!target.exists()) context.assets.open("shaders/$name").use { input -> target.outputStream().use { input.copyTo(it) } }
            // Animated vertex layout and cinema post-processing are renderer-owned.
            // Keep older project PBR/post shaders untouched; water/compute overrides remain active.
            if (name == "pbr_scene.vert" || name == "pbr_scene.frag" || name == "post_aa.frag") {
                context.assets.open("shaders/$name").use { input ->
                    File(directory, "_engine_$name").outputStream().use { input.copyTo(it) }
                }
            }
        }
    }
}
