package com.fluidrenderer.app

import android.net.Uri
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.view.WindowManager
import android.widget.*
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.*
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

class MainActivity : AppCompatActivity() {
    private lateinit var glView: GLSurfaceView
    private lateinit var statusText: TextView
    private lateinit var telemetryText: TextView
    private lateinit var progressBar: ProgressBar
    private lateinit var resSpinner: Spinner
    private lateinit var fpsSpinner: Spinner
    private lateinit var presetSpinner: Spinner

    private var currentProject: ImportedProject? = null
    private var outputUri: Uri? = null
    private val previewPlaying = AtomicBoolean(false)
    private val renderPaused = AtomicBoolean(false)
    private val renderCancelled = AtomicBoolean(false)
    private val isExporting = AtomicBoolean(false)
    private val exportExecutor = Executors.newSingleThreadExecutor()
    private var previewFrame = 0

    private lateinit var telemetryMonitor: TelemetryMonitor
    private lateinit var checkpointManager: RenderCheckpointManager

    private val pickZip = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) importProjectZip(uri)
    }

    private val pickOutputMp4 = registerForActivityResult(ActivityResultContracts.CreateDocument("video/mp4")) { uri ->
        if (uri != null) {
            outputUri = uri
            startOfflineRender()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        telemetryMonitor = TelemetryMonitor(this)
        checkpointManager = RenderCheckpointManager(this)

        val crashFile = File(filesDir, "last_crash.txt")
        val prevCrash = if (crashFile.exists()) crashFile.readText().take(240) else null

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(24, 36, 24, 24)
        }

        statusText = TextView(this).apply {
            text = prevCrash?.let { "Prev error: $it" } ?: "Import a Project ZIP to begin (no hardcoded scene)"
            textSize = 14f
        }
        telemetryText = TextView(this).apply { text = "GPU: -- | Sim: -- | RAM: -- | Thermal: --"; textSize = 12f }
        progressBar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply { max = 150 }

        glView = GLSurfaceView(this).apply {
            setEGLContextClientVersion(3)
            setRenderer(object : GLSurfaceView.Renderer {
                override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {}
                override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
                    if (!isExporting.get()) {
                        currentProject?.let {
                            NativeFluidRenderer.nativeLoadPreview(it.rootDir.absolutePath, width, height, presetSpinner.selectedItemPosition)
                        }
                    }
                }
                override fun onDrawFrame(gl: GL10?) {
                    if (isExporting.get()) return
                    val proj = currentProject ?: return
                    if (previewPlaying.get()) {
                        NativeFluidRenderer.nativeStepPreviewFrame(previewFrame, selectedFps().toFloat())
                        previewFrame = (previewFrame + 1) % proj.totalFrames
                    }
                }
            })
            renderMode = GLSurfaceView.RENDERMODE_WHEN_DIRTY
        }

        resSpinner = Spinner(this).apply {
            adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, listOf("720 x 1280 (Test)", "1080 x 1920 (Full HD)"))
        }
        fpsSpinner = Spinner(this).apply {
            adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, listOf("30 FPS", "24 FPS"))
        }
        presetSpinner = Spinner(this).apply {
            adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, listOf("LOW (4k fluid / 1k splash)", "MEDIUM (12k / 3k)", "HIGH (20k / 5k)"))
            setSelection(1)
        }

        val btnImport = Button(this).apply { text = "Import Project ZIP"; setOnClickListener { pickZip.launch(arrayOf("application/zip", "*/*")) } }
        val btnPlayPause = Button(this).apply {
            text = "Play / Pause Preview"
            setOnClickListener {
                val next = !previewPlaying.get()
                previewPlaying.set(next)
                glView.renderMode = if (next) GLSurfaceView.RENDERMODE_CONTINUOUSLY else GLSurfaceView.RENDERMODE_WHEN_DIRTY
                if (next) glView.requestRender()
            }
        }
        val btnStartRender = Button(this).apply {
            text = "Start GPU Render (MP4)"
            setOnClickListener {
                if (currentProject == null) {
                    Toast.makeText(context, "Import a project ZIP first", Toast.LENGTH_SHORT).show()
                } else if (!isExporting.get()) {
                    pickOutputMp4.launch("Realistic_Water_Render.mp4")
                }
            }
        }
        val btnPauseResume = Button(this).apply {
            text = "Pause / Resume Render"
            setOnClickListener { renderPaused.set(!renderPaused.get()) }
        }
        val btnCancel = Button(this).apply {
            text = "Cancel Render"
            setOnClickListener { renderCancelled.set(true) }
        }

        root.addView(statusText)
        root.addView(telemetryText)
        root.addView(glView, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f))
        root.addView(resSpinner)
        root.addView(fpsSpinner)
        root.addView(presetSpinner)
        root.addView(progressBar)
        root.addView(btnImport)
        root.addView(btnPlayPause)
        root.addView(btnStartRender)
        root.addView(btnPauseResume)
        root.addView(btnCancel)
        setContentView(root)
    }

    private fun selectedResolution(): Pair<Int, Int> =
        if (resSpinner.selectedItemPosition == 1) 1080 to 1920 else 720 to 1280

    private fun selectedFps(): Int = if (fpsSpinner.selectedItemPosition == 1) 24 else 30

    private fun importProjectZip(uri: Uri) {
        statusText.text = "Streaming ZIP extraction & validation..."
        lifecycleScope.launch(Dispatchers.IO) {
            runCatching {
                val targetDir = File(filesDir, "active_project")
                StreamingZipExtractor.extractAndValidate(this@MainActivity, uri, targetDir)
            }.onSuccess { proj ->
                currentProject = proj
                previewFrame = 0
                withContext(Dispatchers.Main) {
                    progressBar.max = proj.totalFrames
                    statusText.text = "Loaded: ${proj.name} (${proj.totalFrames} frames)"
                    glView.queueEvent {
                        NativeFluidRenderer.nativeLoadPreview(
                            proj.rootDir.absolutePath, glView.width.coerceAtLeast(360),
                            glView.height.coerceAtLeast(640), presetSpinner.selectedItemPosition
                        )
                        glView.requestRender()
                    }
                }
            }.onFailure { err ->
                withContext(Dispatchers.Main) {
                    statusText.text = "Import failed: ${err.message}"
                }
            }
        }
    }

    private fun startOfflineRender() {
        val proj = currentProject ?: return
        val outUri = outputUri ?: return
        val (w, h) = selectedResolution()
        val fps = selectedFps()
        val quality = presetSpinner.selectedItemPosition

        previewPlaying.set(false)
        glView.renderMode = GLSurfaceView.RENDERMODE_WHEN_DIRTY
        renderPaused.set(false)
        renderCancelled.set(false)
        isExporting.set(true)

        // Release preview GPU assets first on GLThread so export has full Adreno VRAM/RAM headroom
        glView.queueEvent {
            NativeFluidRenderer.nativeReleasePreview()
        }

        // Run entire EGL + OpenGL ES + MediaCodec loop on ONE dedicated OS thread (never Dispatchers.Default!)
        exportExecutor.execute {
            var encoder: VideoEncoder? = null
            try {
                Thread.sleep(150) // allow GLThread to finish nativeReleasePreview()
                val pfd = contentResolver.openFileDescriptor(outUri, "w")
                    ?: throw IllegalStateException("Cannot open output MP4 file descriptor")
                val bitrate = if (w >= 1080) 14_000_000 else 8_000_000
                encoder = VideoEncoder(w, h, fps, bitrate, pfd)

                val started = NativeFluidRenderer.nativeStartExport(
                    encoder.inputSurface, proj.rootDir.absolutePath, w, h, quality
                )
                if (!started) {
                    throw IllegalStateException("GPU Export init failed (check shaders / EGL / GLES 3.2)")
                }

                for (f in 0 until proj.totalFrames) {
                    if (renderCancelled.get()) break
                    while (renderPaused.get() && !renderCancelled.get()) Thread.sleep(150)

                    val tel = telemetryMonitor.sample()
                    if (tel.thermalSevere) Thread.sleep(400)

                    val ptsNs = f.toLong() * 1_000_000_000L / fps.toLong()
                    val okFrame = NativeFluidRenderer.nativeRenderExportFrame(f, fps.toFloat(), ptsNs)
                    if (!okFrame) {
                        throw IllegalStateException("eglSwapBuffers failed at frame $f")
                    }
                    encoder.drain(endOfStream = false)

                    val timings = NativeFluidRenderer.nativeGetTimings(true)
                    checkpointManager.save(RenderCheckpoint(proj.rootDir.absolutePath, w, h, fps, quality, f, proj.totalFrames))

                    runOnUiThread {
                        progressBar.progress = f + 1
                        statusText.text = "Rendering Frame ${f + 1} / ${proj.totalFrames}"
                        telemetryText.text = "Sim: %.1f ms | GPU: %.1f ms | RAM: %d/%d MB | Thermal: %s".format(
                            timings[0], timings[1], tel.usedRamMb, tel.totalRamMb, tel.thermalLabel
                        )
                    }
                }
                File(filesDir, "last_crash.txt").delete()
                runOnUiThread {
                    statusText.text = if (renderCancelled.get()) "Render cancelled." else "Render complete! MP4 finalized."
                }
            } catch (t: Throwable) {
                File(filesDir, "last_crash.txt").writeText("${t::class.java.simpleName}: ${t.message}")
                runOnUiThread {
                    statusText.text = "Render error: ${t::class.java.simpleName}: ${t.message}"
                }
            } finally {
                try { encoder?.finish() } catch (_: Throwable) {}
                try { NativeFluidRenderer.nativeStopExport() } catch (_: Throwable) {}
                if (!renderCancelled.get()) checkpointManager.clear()
                isExporting.set(false)
            }
        }
    }

    override fun onDestroy() {
        renderCancelled.set(true)
        exportExecutor.shutdownNow()
        NativeFluidRenderer.nativeReleasePreview()
        super.onDestroy()
    }
}
