package com.shivakashyap.prismrender

import android.content.Context
import org.json.JSONObject
import java.io.File

data class RenderCheckpoint(
    val projectDir: String,
    val width: Int,
    val height: Int,
    val fps: Int,
    val qualityIdx: Int,
    val lastCompletedFrame: Int,
    val totalFrames: Int
)

/** Progress record, not a serialized fluid state or an appendable MP4. */
class RenderCheckpointManager(context: Context) {
    private val file = File(context.filesDir, "render_checkpoint.json")

    fun save(checkpoint: RenderCheckpoint) {
        val value = JSONObject().apply {
            put("version", 2)
            put("restartStrategy", "from_frame_zero")
            put("projectDir", checkpoint.projectDir)
            put("width", checkpoint.width)
            put("height", checkpoint.height)
            put("fps", checkpoint.fps)
            put("qualityIdx", checkpoint.qualityIdx)
            put("lastCompletedFrame", checkpoint.lastCompletedFrame)
            put("totalFrames", checkpoint.totalFrames)
        }
        val temporary = File(file.parentFile, "render_checkpoint.tmp")
        temporary.writeText(value.toString())
        check(temporary.renameTo(file)) { "Cannot save render progress" }
    }

    fun load(): RenderCheckpoint? = runCatching {
        if (!file.isFile || file.length() > 64 * 1024) return@runCatching null
        val value = JSONObject(file.readText())
        RenderCheckpoint(value.getString("projectDir"), value.getInt("width"), value.getInt("height"), value.getInt("fps"),
            value.getInt("qualityIdx"), value.getInt("lastCompletedFrame"), value.getInt("totalFrames"))
    }.getOrNull()

    fun clear() { file.delete() }
}
