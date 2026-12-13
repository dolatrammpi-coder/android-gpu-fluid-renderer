package com.fluidrenderer.app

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

class RenderCheckpointManager(context: Context) {
    private val file = File(context.filesDir, "render_checkpoint.json")

    fun save(cp: RenderCheckpoint) {
        val j = JSONObject().apply {
            put("projectDir", cp.projectDir)
            put("width", cp.width)
            put("height", cp.height)
            put("fps", cp.fps)
            put("qualityIdx", cp.qualityIdx)
            put("lastCompletedFrame", cp.lastCompletedFrame)
            put("totalFrames", cp.totalFrames)
        }
        file.writeText(j.toString(2))
    }

    fun load(): RenderCheckpoint? {
        if (!file.exists()) return null
        return runCatching {
            val j = JSONObject(file.readText())
            RenderCheckpoint(
                j.getString("projectDir"), j.getInt("width"), j.getInt("height"),
                j.getInt("fps"), j.getInt("qualityIdx"),
                j.getInt("lastCompletedFrame"), j.getInt("totalFrames")
            )
        }.getOrNull()
    }

    fun clear() {
        if (file.exists()) file.delete()
    }
}
