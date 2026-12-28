package com.shivakashyap.prismrender

import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.net.Uri
import android.opengl.GLES30
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.*
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicReference
import org.json.JSONObject
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

class MainActivity : AppCompatActivity() {
    private lateinit var screenRoot: LinearLayout
    private lateinit var screenHost: FrameLayout
    private lateinit var previewArea: FrameLayout
    private lateinit var fullscreenExit: Button
    private var fullscreenPreview=false
    private var controlDialog: AlertDialog? = null
    private val hiddenForFullscreen=linkedMapOf<View,Int>()
    private fun setFullscreenPreview(enabled: Boolean) {
        if(enabled==fullscreenPreview)return
        val insetsController = WindowCompat.getInsetsController(window, screenHost)
        if(enabled) {
            check(currentProject!=null && !isImporting.get() && !isExporting.get()) {"Open a project first"}
            controlDialog?.dismiss()
            hiddenForFullscreen.clear()
            for(i in 0 until screenRoot.childCount) {
                val child=screenRoot.getChildAt(i)
                if(child!==previewArea) {hiddenForFullscreen[child]=child.visibility;child.visibility=View.GONE}
            }
            insetsController.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            insetsController.hide(WindowInsetsCompat.Type.systemBars())
        } else {
            hiddenForFullscreen.forEach {(view,visibility)->view.visibility=visibility}
            hiddenForFullscreen.clear()
            insetsController.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_DEFAULT
            insetsController.show(WindowInsetsCompat.Type.systemBars())
        }
        fullscreenPreview=enabled
        fullscreenExit.visibility=if(enabled)View.VISIBLE else View.GONE
        ViewCompat.requestApplyInsets(screenHost)
        glView.requestLayout();glView.requestRender()
    }
    @Deprecated("Uses Activity back handling")
    override fun onBackPressed() {
        if(fullscreenPreview)setFullscreenPreview(false) else super.onBackPressed()
    }
    private lateinit var glView: ProjectSurfaceView
    private lateinit var statusText: TextView
    private lateinit var telemetryText: TextView
    private lateinit var progressBar: ProgressBar
    private lateinit var resSpinner: Spinner
    private lateinit var fpsSpinner: Spinner
    private lateinit var lookSpinner: Spinner
    private lateinit var presetSpinner: Spinner
    private lateinit var importButton: Button
    private lateinit var folderButton: Button
    private lateinit var reloadFolderButton: Button
    private lateinit var renderButton: Button
    private lateinit var previewButton: Button
    private lateinit var editorButton: Button
    private lateinit var mainControls: View
    private lateinit var editorContainer: FrameLayout
    private var editorSession: SceneEditorSession? = null
    private data class PngRequest(val id: String,val project: ImportedProject,val revision: Int,val epoch: Long,val maxWidth: Int,val maxHeight: Int,val captureWidth: Int,val captureHeight: Int,val complete: (JSONObject)->Unit)
    private val pngBusy=AtomicBoolean(false)
    private val pendingPng=AtomicReference<PngRequest?>(null)
    private val pngExecutor=Executors.newSingleThreadExecutor()
    private var pendingPngSave: ByteArray?=null
    @Volatile private var resumedForCapture=false
    private val pickPng=registerForActivityResult(ActivityResultContracts.CreateDocument("image/png")) {uri->
        val bytes=pendingPngSave;pendingPngSave=null
        if(uri!=null && bytes!=null)lifecycleScope.launch {
            try {withContext(Dispatchers.IO){contentResolver.openOutputStream(uri,"w")?.use {it.write(bytes)} ?: error("Cannot write PNG")};statusText.text="PNG screenshot saved"}
            catch(e: Exception){statusText.text="PNG save failed: ${e.message}"}
        }
    }
    private var controlServer: PrismControlServer?=null
    private var controlDocument=""
    private var controlProject=""
    private var controlRevision=java.util.UUID.randomUUID().toString()
    private val controlLog=java.util.ArrayDeque<JSONObject>()
    private lateinit var controlButton: Button
    private var activeEditorPanel: SceneEditorPanel? = null
    private lateinit var editorHandles: EditorHandlesView
    private val editorDraft=AtomicReference<String?>(null)
    private val snapshotPending=AtomicBoolean(false)
    @Volatile private var editorNode=-1
    @Volatile private var latestEditorSnapshot="{}"
    @Volatile private var draftActive=false
    @Volatile private var editorPickEpoch=0L
    private fun cancelEditorDraft() {
        if(draftActive || editorDraft.get()!=null)editorPickEpoch++
        editorDraft.set(null)
        if(draftActive){draftActive=false;previewRevision++;previewReloadRequested=true;glView.requestRender()}
    }
    private var pendingEditorSave: Pair<ImportedProject,String>? = null
    @Volatile private var editorSelection = -1
    @Volatile private var editorActive=false
    @Volatile private var editorPreviewFrame=0
    @Volatile private var previewRevision = 0
    @Volatile private var currentProject: ImportedProject? = null
    @Volatile private var lastFolderUri: Uri? = null
    @Volatile private var previewFrame = 0
    @Volatile private var previewWidth = 360
    @Volatile private var previewHeight = 640
    @Volatile private var previewFps = 30
    @Volatile private var previewLook = 0
    @Volatile private var previewQuality = 1
    @Volatile private var previewReady = false
    @Volatile private var previewReloadRequested = true
    @Volatile private var announcePreviewReady = false
    private val previewEnabled = AtomicBoolean(true)
    private val previewPlaying = AtomicBoolean(false)
    private val renderPaused = AtomicBoolean(false)
    private val renderCancelled = AtomicBoolean(false)
    private val checkingEncoder = AtomicBoolean(false)
    private val isExporting = AtomicBoolean(false)
    private val isImporting = AtomicBoolean(false)
    private val destroyed = AtomicBoolean(false)
    private val exportExecutor = Executors.newSingleThreadExecutor()
    private val handler = Handler(Looper.getMainLooper())
    private lateinit var telemetryMonitor: TelemetryMonitor
    private lateinit var checkpointManager: RenderCheckpointManager

    private var nextPreviewTickNs = 0L
    private val previewTick = object : Runnable {
        override fun run() {
            if (previewPlaying.get() && !isExporting.get() && !isImporting.get() && !destroyed.get()) {
                glView.requestRender()
                val now = System.nanoTime()
                val periodNs = 1_000_000_000L / previewFps.coerceAtLeast(1)
                nextPreviewTickNs = if (nextPreviewTickNs == 0L) now + periodNs
                    else maxOf(nextPreviewTickNs + periodNs, now + 1_000_000L)
                val delayMs = ((nextPreviewTickNs - now + 999_999L) / 1_000_000L).coerceAtLeast(1)
                handler.postDelayed(this, delayMs)
            }
        }
    }
    private val pickZip = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null && !isExporting.get() && !isImporting.get()) importProjectZip(uri)
    }
    private val pickFolder = registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
        if (uri != null && !isExporting.get() && !isImporting.get()) {
            runCatching {
                contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
            }
            lastFolderUri = uri
            getSharedPreferences("cinema_renderer_prefs", Context.MODE_PRIVATE)
                .edit().putString("last_folder_uri", uri.toString()).apply()
            reloadFolderButton.visibility = View.VISIBLE
            importProjectFolder(uri)
        }
    }
    private val pickOutputMp4 = registerForActivityResult(ActivityResultContracts.CreateDocument("video/mp4")) { uri ->
        if (uri != null && !isImporting.get()) startOfflineRender(uri)
    }

    private val pickEditedCopy = registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
        val request=pendingEditorSave
        pendingEditorSave=null
        if(uri!=null && request!=null && currentProject===request.first && !isExporting.get() && !isImporting.get())
            saveEditorCopy(uri,request.first,request.second)
    }

    private fun dp(value: Int): Int = (value * resources.displayMetrics.density + .5f).toInt()

    private fun showControlMenu(items: View) {
        if (controlDialog?.isShowing == true) return
        (items.parent as? ViewGroup)?.removeView(items)
        val scroll = ScrollView(this).apply {
            addView(items)
        }
        val dialog = AlertDialog.Builder(this)
            .setTitle("Control")
            .setView(scroll)
            .setPositiveButton("Close", null)
            .create()
        controlDialog = dialog
        dialog.setOnDismissListener {
            scroll.removeView(items)
            if (controlDialog === dialog) controlDialog = null
        }
        dialog.show()
    }

    private fun toolbarButton(label: String, action: () -> Unit) = Button(this).apply {
        text = label
        isAllCaps = false
        maxLines = 1
        minWidth = 0
        minimumWidth = 0
        textSize = 13f
        setPadding(dp(4), 0, dp(4), 0)
        setOnClickListener { action() }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        telemetryMonitor = TelemetryMonitor(this)
        checkpointManager = RenderCheckpointManager(this)
        val checkpoint = checkpointManager.load()
        val savedFolder = getSharedPreferences("cinema_renderer_prefs", Context.MODE_PRIVATE).getString("last_folder_uri", null)
        if (!savedFolder.isNullOrBlank()) lastFolderUri = Uri.parse(savedFolder)

        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        screenRoot=root
        statusText = TextView(this).apply {
            text = if (checkpoint == null) "Open a phone project folder (/CodedShorts3D/...) or import a project ZIP"
            else "Previous render stopped near frame ${checkpoint.lastCompletedFrame + 1}. Restart from frame 0 to rebuild water state."
            textSize = 14f
            maxLines = 2
            ellipsize = android.text.TextUtils.TruncateAt.END
            setOnClickListener {
                AlertDialog.Builder(this@MainActivity).setMessage(text).setPositiveButton("OK", null).show()
            }
        }
        telemetryText = TextView(this).apply {
            text = "Prism Render Studio  •  ${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})"
            textSize = 12f
            maxLines = 2
        }
        progressBar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply {
            max = 150
            visibility = View.GONE
        }
        resSpinner = Spinner(this)
        fpsSpinner = Spinner(this)
        lookSpinner = Spinner(this).apply {
            adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, listOf("Natural", "Natural Pro", "Stylized"))
            contentDescription = "Render style"
        }
        presetSpinner = Spinner(this).apply {
            adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, listOf("LOW water", "MEDIUM water", "HIGH water"))
            setSelection(1)
        }
        updateOutputChoices(null)
        glView = ProjectSurfaceView(this).apply {
            setEGLContextClientVersion(3)
            setRenderer(object : GLSurfaceView.Renderer {
                override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
                    previewReady = false
                    previewReloadRequested = true
                    previewFrame = 0
                }
                override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
                    previewWidth = width.coerceAtLeast(1)
                    previewHeight = height.coerceAtLeast(1)
                    previewReloadRequested = true
                }
                override fun onDrawFrame(gl: GL10?) {
                    if (isExporting.get() || isImporting.get() || !previewEnabled.get()) return
                    val project = currentProject
                    if (project == null) {
                        GLES30.glClearColor(.07f, .08f, .1f, 1f)
                        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT)
                        return
                    }
                    if (previewReloadRequested) {
                        val revision=previewRevision
                        previewReady = NativeFluidRenderer.nativeLoadPreview(project.rootDir.absolutePath, previewWidth, previewHeight, previewQuality, previewLook)
                        previewReloadRequested = revision!=previewRevision
                        if(previewReloadRequested)glView.requestRender()
                        previewFrame = if(editorActive)editorPreviewFrame else 0
                        if (!previewReady) {
                            pendingPng.getAndSet(null)?.complete?.invoke(JSONObject().put("ok",false).put("error","Preview load failed"))
                            showPreviewError(NativeFluidRenderer.nativeLastError(false))
                            return
                        }
                        if (announcePreviewReady) runOnUiThread {
                            if (!isExporting.get() && !isImporting.get()) statusText.text = "Ready: ${project.name} • ${project.durationSeconds}s • ${project.formatName}"
                        }
                        announcePreviewReady = false
                    }
                    if (!previewReady) {pendingPng.getAndSet(null)?.complete?.invoke(JSONObject().put("ok",false).put("error","Preview unavailable"));return}
                    editorDraft.getAndSet(null)?.let {layer ->
                        if(NativeFluidRenderer.nativePreviewLayer(layer))draftActive=true
                        else runOnUiThread {statusText.text="Draft rejected: ${NativeFluidRenderer.nativeLastError(false)}"}
                    }
                    NativeFluidRenderer.nativeSelectPreviewModel(editorSelection,editorNode,editorActive)
                    val renderedPickRevision=previewRevision
                    val renderedPickEpoch=editorPickEpoch
                    val frameToRender=previewFrame;val renderedFps=previewFps
                    if (!NativeFluidRenderer.nativeStepPreviewFrame(frameToRender, renderedFps.toFloat())) {
                        previewReady = false
                        pendingPng.getAndSet(null)?.complete?.invoke(JSONObject().put("ok",false).put("error","Preview render failed"))
                        showPreviewError(NativeFluidRenderer.nativeLastError(false))
                        return
                    }
                    if(editorActive && currentProject===project) {
                        editorPreviewFrame=frameToRender
                        val renderedSnapshot=NativeFluidRenderer.nativeEditorSnapshot()
                        if(previewRevision==renderedPickRevision && editorPickEpoch==renderedPickEpoch)
                            latestEditorSnapshot=JSONObject(renderedSnapshot).put("_revision",renderedPickRevision).put("_pick_epoch",renderedPickEpoch).put("_draft",draftActive).toString()
                        if(snapshotPending.compareAndSet(false,true))runOnUiThread {
                            snapshotPending.set(false)
                            if(editorActive && currentProject===project)runCatching {
                                if(previewRevision==renderedPickRevision && editorPickEpoch==renderedPickEpoch) {
                                    val snapshot=JSONObject(renderedSnapshot).put("_revision",renderedPickRevision).put("_pick_epoch",renderedPickEpoch)
                                    activeEditorPanel?.updateScene(snapshot);editorHandles.update(snapshot)
                                } else glView.requestRender()
                            }
                        }
                    }
                    pendingPng.getAndSet(null)?.let {capture->readPngFrame(capture,project,frameToRender,renderedFps)}
                    if (previewPlaying.get()) previewFrame = (frameToRender + 1) % project.frameCount(previewFps)
                }
            })
            renderMode = GLSurfaceView.RENDERMODE_WHEN_DIRTY
        }
        previewArea = FrameLayout(this).apply {setBackgroundColor(android.graphics.Color.BLACK)}
        previewArea.addView(glView, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT, Gravity.CENTER))
        editorHandles=EditorHandlesView(this,
            selected={if(activeEditorPanel?.handlesEnabled()==true)Pair(editorSession?.selected ?: -1,editorSession?.selectedNode ?: -1)else Pair(-1,-1)},
            moveLight={i,point->activeEditorPanel?.moveLight(i,point)},
            mode={activeEditorPanel?.previewMode() ?: "Disabled"},
            pick={activeEditorPanel?.pick(it)},start={stopPreview();activeEditorPanel?.handleSpatialStart() ?: emptyList()},
            drag={values,commit,axis,amount ->activeEditorPanel?.handleDrag(values,commit,axis,amount)},cancel={cancelEditorDraft();activeEditorPanel?.refresh()},
            cameraStart={activeEditorPanel?.cameraGestureStart() ?: error("Camera editor is closed")},
            cameraDrag={camera,finished ->activeEditorPanel?.cameraGesture(camera,finished)},
            spatialFrame={activeEditorPanel?.spatialFrame()},groupKeys={activeEditorPanel?.groupKeys() ?: emptySet()},
            pickPolicy={activeEditorPanel?.surfacePickPolicy() ?: 0},surfacePick={x,y,excluded,alpha,opaque,reply->requestSurfacePick(x,y,excluded,alpha,opaque,reply)})
        editorHandles.visibility=View.GONE
        previewArea.addView(editorHandles,FrameLayout.LayoutParams(1,1))
        glView.addOnLayoutChangeListener {_,left,top,right,bottom,_,_,_,_ ->
            editorHandles.layoutParams=FrameLayout.LayoutParams(right-left,bottom-top).apply {leftMargin=left;topMargin=top}
        }


        folderButton = Button(this).apply {
            text = "Open Folder"
            setOnClickListener {
                if (!isExporting.get() && !isImporting.get()) {
                    controlDialog?.dismiss()
                    pickFolder.launch(lastFolderUri)
                }
            }
        }
        importButton = Button(this).apply {
            text = "Import ZIP"
            setOnClickListener {
                if (!isExporting.get() && !isImporting.get()) {
                    controlDialog?.dismiss()
                    pickZip.launch(arrayOf("application/zip", "application/octet-stream", "*/*"))
                }
            }
        }
        reloadFolderButton = Button(this).apply {
            text = "Reload Last Folder"
            visibility = if (lastFolderUri != null) View.VISIBLE else View.GONE
            setOnClickListener {
                val uri = lastFolderUri
                if (uri != null && !isExporting.get() && !isImporting.get()) {
                    controlDialog?.dismiss()
                    importProjectFolder(uri)
                }
            }
        }
        previewButton = Button(this).apply {
            text = "Play / Pause Preview"
            setOnClickListener {
                if (currentProject != null && !isExporting.get() && !isImporting.get()) {
                    controlDialog?.dismiss()
                    previewEnabled.set(true)
                    val play = !previewPlaying.get()
                    previewPlaying.set(play)
                    handler.removeCallbacks(previewTick)
                    nextPreviewTickNs = 0L
                    if (play) handler.post(previewTick)
                }
            }
        }
        renderButton = Button(this).apply {
            text = "Render MP4 on Phone GPU"
            setOnClickListener {
                val project = currentProject
                if (project == null) Toast.makeText(context, "Open a folder or import a ZIP first", Toast.LENGTH_SHORT).show()
                else if (!isExporting.get() && !isImporting.get()) {
                    controlDialog?.dismiss()
                    chooseSupportedOutput(project)
                }
            }
        }
        val pauseResume = Button(this).apply {
            text = "Pause / Resume Render"
            setOnClickListener {
                if (isExporting.get()) {
                    controlDialog?.dismiss()
                    val pause = !renderPaused.get()
                    renderPaused.set(pause)
                    statusText.text = if (pause) "Render paused; GPU simulation state is retained." else "Resuming render…"
                }
            }
        }
        val cancel = Button(this).apply {
            text = "Cancel Render"
            setOnClickListener {
                if (isExporting.get()) {
                    controlDialog?.dismiss()
                    renderCancelled.set(true)
                    renderPaused.set(false)
                }
            }
        }
        val reportButton = toolbarButton("Maps") {
            val report = currentProject?.materialReport.orEmpty().ifBlank { "Open a project with GLB models first." }
            AlertDialog.Builder(this)
                .setTitle("Materials and textures • Prism ${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})")
                .setMessage("Natural and Natural Pro read clearcoat, sheen and thin glass. Custom shaders may override them.\n\n"+report)
                .setPositiveButton("OK", null).show()
        }.apply { contentDescription = "Maps, material and texture report" }
        val menuItems = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), dp(4), dp(16), dp(8))
        }
        val menuButton = toolbarButton("Control") { showControlMenu(menuItems) }
        val fullscreenButton = toolbarButton("⛶ Fullscreen") {
            runCatching { setFullscreenPreview(true) }.onFailure {
                Toast.makeText(this, it.message, Toast.LENGTH_LONG).show()
            }
        }.apply {
            contentDescription = "Fullscreen preview"
            backgroundTintList = null
            setTextColor(Color.rgb(4, 25, 36))
            setTypeface(typeface, android.graphics.Typeface.BOLD)
            val glow = GradientDrawable(
                GradientDrawable.Orientation.TL_BR,
                intArrayOf(Color.rgb(179, 251, 255), Color.rgb(57, 202, 246))
            ).apply {
                cornerRadius = dp(14).toFloat()
                setStroke(dp(1), Color.rgb(222, 253, 255))
            }
            background = RippleDrawable(ColorStateList.valueOf(0x32041824), glow, null)
            elevation = dp(3).toFloat()
        }
        root.addView(LinearLayout(this).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(reportButton, LinearLayout.LayoutParams(0, dp(48), 1f))
            addView(menuButton, LinearLayout.LayoutParams(0, dp(48), 1f))
            addView(fullscreenButton, LinearLayout.LayoutParams(0, dp(44), 1.35f).apply {
                marginStart = dp(4)
            })
        })
        root.addView(statusText)
        root.addView(telemetryText)
        root.addView(progressBar)
        root.addView(previewArea, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f))
        val controls=LinearLayout(this).apply {orientation=LinearLayout.VERTICAL}
        mainControls=controls
        editorContainer=FrameLayout(this).apply {visibility=View.GONE}
        controlButton=Button(this).apply {text="Control API / MCP • OFF • 8085";setOnClickListener {
            if(controlServer!=null){controlServer?.close();controlServer=null;text="Control API / MCP • OFF • 8085"}
            else try {controlServer=PrismControlServer {name,args->controlCall(name,args)};text="Control API / MCP • ON • 127.0.0.1:8085"}
            catch(e: Exception){statusText.text="Control server: ${e.message}"}
        }}
        val savePreviewButton = Button(this).apply {text="Save preview PNG / फोटो सहेजें";setOnClickListener {
            controlDialog?.dismiss()
            if(pendingPngSave!=null){statusText.text="Finish the existing PNG save first";return@setOnClickListener}
            requestPng(JSONObject()) {result->handler.post {
                if(destroyed.get() || !resumedForCapture)return@post
                if(result.optBoolean("ok")) {
                    pendingPngSave=android.util.Base64.decode(result.getString("png_base64"),android.util.Base64.DEFAULT)
                    pickPng.launch("Prism_preview_${System.currentTimeMillis()}.png")
                }else statusText.text="PNG: ${result.optString("error")}"
            }}
        }}
        val save1080Button = Button(this).apply {
            text="Save 1080p PNG"
            setOnClickListener {
                controlDialog?.dismiss()
                if(pendingPngSave!=null)return@setOnClickListener
                requestPng(JSONObject().put("resolution","1080p")) {result->handler.post {
                    if(result.optBoolean("ok") && resumedForCapture && !destroyed.get()) {
                        pendingPngSave=android.util.Base64.decode(result.getString("png_base64"),android.util.Base64.DEFAULT)
                        pickPng.launch("Prism_1080p_${System.currentTimeMillis()}.png")
                    }else statusText.text="PNG: ${result.optString("error")}"
                }}
            }
        }
        root.addView(editorContainer)
        editorButton=Button(this).apply {
            text="Scene Editor / बदलाव करें"
            setOnClickListener {controlDialog?.dismiss();openSceneEditor()}
        }
        controls.addView(editorButton)
        controls.addView(resSpinner)
        controls.addView(fpsSpinner)
        controls.addView(LinearLayout(this).apply {
            addView(lookSpinner, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
            addView(presetSpinner, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
        })
        val sourceControls = LinearLayout(this)
        sourceControls.addView(folderButton, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
        sourceControls.addView(importButton, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
        controls.addView(sourceControls)
        controls.addView(reloadFolderButton)
        controls.addView(previewButton)
        controls.addView(renderButton)
        val renderControls = LinearLayout(this)
        renderControls.addView(pauseResume, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
        renderControls.addView(cancel, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
        controls.addView(renderControls)
        menuItems.addView(controls)
        menuItems.addView(savePreviewButton)
        menuItems.addView(save1080Button)
        menuItems.addView(controlButton)
        screenHost=FrameLayout(this)
        screenHost.addView(root,FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT,FrameLayout.LayoutParams.MATCH_PARENT))
        fullscreenExit=Button(this).apply {
            text="✕ Back / वापस";visibility=View.GONE;alpha=.8f
            setOnClickListener {setFullscreenPreview(false)}
        }
        screenHost.addView(fullscreenExit, FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.TOP or Gravity.END
        ))
        ViewCompat.setOnApplyWindowInsetsListener(screenHost) { _, insets ->
            val bars = insets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
            if (fullscreenPreview) root.setPadding(0, 0, 0, 0)
            else root.setPadding(bars.left + dp(6), bars.top + dp(4), bars.right + dp(6), bars.bottom + dp(4))
            val safeArea = insets.getInsetsIgnoringVisibility(WindowInsetsCompat.Type.displayCutout())
            fullscreenExit.layoutParams = (fullscreenExit.layoutParams as FrameLayout.LayoutParams).apply {
                topMargin = safeArea.top + dp(8)
                leftMargin = safeArea.left + dp(8)
                rightMargin = safeArea.right + dp(8)
            }
            WindowInsetsCompat.CONSUMED
        }
        setContentView(screenHost)
        val listener = object : AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(parent: AdapterView<*>?) = Unit
            override fun onItemSelected(parent: AdapterView<*>?, view: View?, position: Int, id: Long) {
                previewFps = selectedFps()
                previewLook = lookSpinner.selectedItemPosition.coerceIn(0, 2)
                previewQuality = presetSpinner.selectedItemPosition.coerceIn(0, 2)
                val (width, height) = selectedResolution()
                glView.setAspect(width, height)
                if (!isExporting.get() && !isImporting.get()) {
                    previewReloadRequested = true
                    glView.requestRender()
                }
            }
        }
        resSpinner.onItemSelectedListener = listener
        fpsSpinner.onItemSelectedListener = listener
        lookSpinner.onItemSelectedListener = listener
        presetSpinner.onItemSelectedListener = listener
    }

    private fun openSceneEditor() {
        val project=currentProject ?: return
        if(isExporting.get() || isImporting.get() || checkingEncoder.get())return
        try {
            stopPreview()
            if(!editorActive)editorPreviewFrame=previewFrame
            editorActive=true
            val session=editorSession ?: SceneEditorSession(project.rootDir).also {editorSession=it}
            // The first session may have created scene_edits.json with linked defaults.
            // Reload even if the old preview was already marked ready.
            previewRevision++;previewReloadRequested=true;latestEditorSnapshot="{}"
            val panel=SceneEditorPanel(this,session,
                changed={
                    editorDraft.set(null);draftActive=false;stopPreview()
                    previewRevision++
                    previewFrame=editorPreviewFrame
                    previewEnabled.set(true)
                    previewReloadRequested=true
                    statusText.text="Applying scene edits to preview…"
                    glView.requestRender()
                },
                selection={ index -> editorSelection=index;editorNode=if(index<0)-1 else session.selectedNode;editorHandles.invalidate();glView.requestRender() },
                save={chooseEditorCopyName()},
                done={closeSceneEditor()},
                previewSeconds=editorPreviewFrame.toDouble()/previewFps,
                duration=project.durationSeconds.toDouble(),fps=previewFps,now={editorPreviewFrame.toDouble()/previewFps},
                play={
                    cancelEditorDraft();val playing=!previewPlaying.get();previewPlaying.set(playing)
                    handler.removeCallbacks(previewTick);nextPreviewTickNs=0L;if(playing)handler.post(previewTick)else previewFrame=editorPreviewFrame
                },
                isPlaying={previewPlaying.get()},
                playDraft={
                    val playing=!previewPlaying.get();previewPlaying.set(playing)
                    handler.removeCallbacks(previewTick);nextPreviewTickNs=0L;if(playing)handler.post(previewTick)else previewFrame=editorPreviewFrame
                },
                live={layer ->
                    stopPreview();editorPickEpoch++;editorDraft.set(layer);glView.requestRender()
                    statusText.text="Live draft • Apply to save • physics replays on Apply"
                },cancelDraft={cancelEditorDraft()},
                seek={seconds ->
                    cancelEditorDraft();stopPreview()
                    require(seconds.isFinite() && seconds>=0 && seconds<project.durationSeconds) {"Time must be inside the project duration"}
                    editorPreviewFrame=EditorFrameTime(project.durationSeconds,previewFps).frame(seconds)
                    previewFrame=editorPreviewFrame
                    glView.requestRender()
                })
            activeEditorPanel=panel;panel.updateScene(JSONObject(latestEditorSnapshot))
            editorHandles.visibility=View.VISIBLE
            editorContainer.removeAllViews()
            editorContainer.addView(panel)
            mainControls.visibility=View.GONE
            editorContainer.visibility=if(fullscreenPreview)View.GONE else View.VISIBLE
            if(fullscreenPreview)hiddenForFullscreen[editorContainer]=View.VISIBLE
            previewEnabled.set(true)
            previewFrame=editorPreviewFrame
            statusText.text="Editor • source files stay unchanged • Save Copy creates a new folder"
            glView.requestRender()
        } catch(error:Exception) {
            statusText.text="Cannot open editor: ${error.message}"
        }
    }

    private fun requestSurfacePick(x: Double,y: Double,excluded: String,alpha: Float,opaqueOnly: Boolean,reply: (String)->Unit) {
        val project=currentProject;val panel=activeEditorPanel
        if(project==null || panel==null || !editorActive || !previewReady) {reply("{\"error\":\"Wait for editor preview\"}");return}
        stopPreview()
        val revision=previewRevision;val epoch=editorPickEpoch;val frame=editorPreviewFrame
        glView.queueEvent {
            val result=if(!editorActive || currentProject!==project || previewReloadRequested || previewRevision!=revision ||
                editorPickEpoch!=epoch || editorDraft.get()!=null || !previewReady) "{\"error\":\"Preview changed; wait for reload and tap again\"}"
                else NativeFluidRenderer.nativePickPreview(x.toFloat(),y.toFloat(),excluded,alpha,opaqueOnly)
            runOnUiThread {
                if(editorActive && currentProject===project && activeEditorPanel===panel && previewRevision==revision && editorPickEpoch==epoch && editorPreviewFrame==frame)
                    reply(result)
                else reply("{\"error\":\"Preview changed; tap again\"}")
            }
        }
        glView.requestRender()
    }

    private fun requestPng(args: JSONObject,id: String=java.util.UUID.randomUUID().toString(),complete: (JSONObject)->Unit) {
        try {
            PrismControl.checkArguments("preview.screenshot",args)
            check(resumedForCapture && !destroyed.get() && !isImporting.get() && !isExporting.get()) {"Resume Prism preview; import/export must be idle"}
            val project=currentProject ?: error("Import a project first")
            check(editorActive && previewReady && !previewReloadRequested) {"Open Scene Editor and wait for ready preview"}
            check(activeEditorPanel?.hasControlDraft()!=true && !draftActive && editorDraft.get()==null) {"Apply/cancel draft before capture"}
            val full=args.optString("resolution","preview")=="1080p"
            val landscape=previewWidth>previewHeight
            val cw=if(full) {if(landscape)1920 else 1080} else 0
            val ch=if(full) {if(landscape)1080 else 1920} else 0
            val width=args.optInt("max_width",if(full)cw else 1024);val height=args.optInt("max_height",if(full)ch else 1024)
            require(width in 64..2048 && height in 64..2048 && width.toLong()*height<=4194304) {"PNG bounds: 64–2048 pixels per side"}
            check(pngBusy.compareAndSet(false,true)) {"A PNG capture is already in progress"}
            stopPreview();previewFrame=editorPreviewFrame
            val request=PngRequest(id,project,previewRevision,editorPickEpoch,width,height,cw,ch) {result->
                pngBusy.set(false)
                handler.post {controlLog.addLast(JSONObject().put("time_ms",System.currentTimeMillis()).put("command","preview.screenshot").put("ok",result.optBoolean("ok")));while(controlLog.size>100)controlLog.removeFirst()}
                complete(result)
            }
            check(pendingPng.compareAndSet(null,request)) {"A screenshot is already pending"}
            glView.requestRender()
        }catch(e: Exception){complete(JSONObject().put("ok",false).put("error",e.message ?: "Screenshot failed"))}
    }
    private fun readPngFrame(request: PngRequest,project: ImportedProject,frame: Int,fps: Int) {
        try {
            check(editorActive && currentProject===request.project && project===request.project && previewRevision==request.revision && editorPickEpoch==request.epoch && !previewReloadRequested && !draftActive && resumedForCapture) {"Scene changed before capture; retry"}
            val full=request.captureWidth>0
            val width=if(full)request.captureWidth else previewWidth
            val height=if(full)request.captureHeight else previewHeight
            require(width>0 && height>0 && width.toLong()*height<=4194304) {"Preview surface exceeds 4 megapixels"}
            val rgba=if(full)java.nio.ByteBuffer.wrap(NativeFluidRenderer.nativeCaptureFrame(width,height,frame,fps.toFloat())
                ?: error(NativeFluidRenderer.nativeLastError(false))) else java.nio.ByteBuffer.allocateDirect(width*height*4)
            val old=IntArray(1);GLES30.glGetIntegerv(GLES30.GL_READ_FRAMEBUFFER_BINDING,old,0)
            try {
                if(!full) {
                GLES30.glBindFramebuffer(GLES30.GL_READ_FRAMEBUFFER,0)
                GLES30.glReadPixels(0,0,width,height,GLES30.GL_RGBA,GLES30.GL_UNSIGNED_BYTE,rgba)
                check(GLES30.glGetError()==GLES30.GL_NO_ERROR) {"GPU readback failed"}
                }
            }finally {GLES30.glBindFramebuffer(GLES30.GL_READ_FRAMEBUFFER,old[0])}
            val snapshot=if(full)NativeFluidRenderer.nativeCaptureSnapshot() else latestEditorSnapshot
            pngExecutor.execute {
                var bitmap: android.graphics.Bitmap?=null
                try {
                    val pixels=IntArray(width*height)
                    for(y in 0 until height)for(x in 0 until width) {
                        val i=((height-1-y)*width+x)*4
                        pixels[y*width+x]=((rgba.get(i+3).toInt() and 255) shl 24) or ((rgba.get(i).toInt() and 255) shl 16) or ((rgba.get(i+1).toInt() and 255) shl 8) or (rgba.get(i+2).toInt() and 255)
                    }
                    bitmap=android.graphics.Bitmap.createBitmap(pixels,width,height,android.graphics.Bitmap.Config.ARGB_8888)
                    val scale=minOf(1.0,request.maxWidth.toDouble()/width,request.maxHeight.toDouble()/height)
                    val w=maxOf(1,(width*scale).toInt());val h=maxOf(1,(height*scale).toInt())
                    if(w!=width || h!=height){val original=bitmap;bitmap=android.graphics.Bitmap.createScaledBitmap(original,w,h,true);if(bitmap!==original)original.recycle()}
                    val out=java.io.ByteArrayOutputStream();check(bitmap.compress(android.graphics.Bitmap.CompressFormat.PNG,100,out))
                    check(out.size()<=8*1024*1024) {"PNG exceeds 8 MiB; lower output bounds"}
                    request.complete(JSONObject().put("ok",true).put("mime_type","image/png").put("width",w).put("height",h).put("source_width",width).put("source_height",height)
                        .put("frame",frame).put("seconds",frame.toDouble()/fps).put("project",project.name).put("render_revision",request.revision)
                        .put("snapshot",JSONObject(snapshot)).put("png_base64",android.util.Base64.encodeToString(out.toByteArray(),android.util.Base64.NO_WRAP)))
                }catch(e: Exception){request.complete(JSONObject().put("ok",false).put("error",e.message ?: "PNG encode failed"))}
                finally {bitmap?.recycle()}
            }
        }catch(e: Exception){request.complete(JSONObject().put("ok",false).put("error",e.message ?: "PNG capture failed"))}
    }

    private fun controlCall(name: String,args: JSONObject): JSONObject {
        if(name=="preview.screenshot") {
            val result=java.util.concurrent.atomic.AtomicReference(JSONObject().put("ok",false).put("error","Screenshot timed out; resume Prism and retry"))
            val latch=CountDownLatch(1);val cancelled=AtomicBoolean(false);val id=java.util.UUID.randomUUID().toString()
            handler.post {if(!cancelled.get())requestPng(args,id) {value->if(!cancelled.get()){result.set(value);latch.countDown()}}}
            if(!latch.await(30,TimeUnit.SECONDS)){cancelled.set(true);val pending=pendingPng.get();if(pending?.id==id && pendingPng.compareAndSet(pending,null))pending.complete(result.get());return result.get()}
            return result.get()
        }
        val latch=java.util.concurrent.CountDownLatch(1);val state=java.util.concurrent.atomic.AtomicInteger(0)
        var answer=JSONObject().put("ok",false).put("error","Command cancelled before execution")
        handler.post {
            if(state.compareAndSet(0,1))try {
                PrismControl.checkArguments(name,args)
                answer=controlExecute(name,args).put("ok",true)
            }catch(e: Exception){answer=JSONObject().put("ok",false).put("error",e.message ?: "Control command failed")}
            finally {
                controlLog.addLast(JSONObject().put("time_ms",System.currentTimeMillis()).put("command",name).put("ok",answer.optBoolean("ok")).put("error",answer.optString("error")))
                while(controlLog.size>100)controlLog.removeFirst();latch.countDown()
            }else latch.countDown()
        }
        if(!latch.await(15,java.util.concurrent.TimeUnit.SECONDS)) {
            if(state.compareAndSet(0,2))return answer.put("error","UI busy; command cancelled before execution")
            latch.await() // Once executing, return the actual outcome instead of reporting a false timeout.
        }
        return answer
    }
    private fun controlExecute(name: String,args: JSONObject): JSONObject {
        check(!destroyed.get()) {"Activity closed"}
        if(name=="server.log")return JSONObject().put("entries",org.json.JSONArray(controlLog.toList()))
        check(!isImporting.get() && !isExporting.get()) {"Import/export busy"}
        val project=currentProject ?: error("Import a project first")
        if((name=="scene.get" || name=="preview.fullscreen") && !editorActive)openSceneEditor()
        val session=editorSession ?: error("Open Scene Editor on the phone first")
        fun revision(): String {
            val text=session.serialize();val id=project.rootDir.absolutePath
            if(text!=controlDocument || id!=controlProject){controlDocument=text;controlProject=id;controlRevision=java.util.UUID.randomUUID().toString()}
            return controlRevision
        }
        fun clean(){check(activeEditorPanel?.hasControlDraft()!=true && !draftActive && editorDraft.get()==null) {"Apply/cancel the phone editor draft first"}}
        fun lease(){require(args.getString("revision")==revision()) {"Stale revision; read scene.get again"}}
        fun reload(){cancelEditorDraft();stopPreview();previewRevision++;previewReloadRequested=true;previewFrame=editorPreviewFrame;activeEditorPanel?.refresh();glView.requestRender()}
        when(name) {
            "preview.fullscreen"->{
                clean();setFullscreenPreview(args.getBoolean("enabled"))
                return JSONObject().put("fullscreen",fullscreenPreview).put("width",glView.width).put("height",glView.height).put("layout_pending",true)
            }
            "scene.get"->{
                val sources=JSONObject();var budget=4194304L
                for(file in listOf("project.json","manifest.json","scene.json","timeline.json","environment.json","simulation.json","collision.json","water_material.json")) {
                    val f=java.io.File(project.rootDir,file);if(f.isFile && f.length()<=budget){budget-=f.length();runCatching {sources.put(file,JSONObject(f.readText()))}}
                }
                val snapshot=JSONObject(latestEditorSnapshot)
                val fresh=previewReady && !previewReloadRequested && snapshot.optInt("_revision",-1)==previewRevision && !snapshot.optBoolean("_draft")
                val expectedLinked=session.extra.optBoolean("physics_linked",false)
                val renderedLinked=snapshot.optJSONObject("physics")?.optBoolean("linked")
                return JSONObject().put("snapshot_current",fresh).put("physics_linked_expected",expectedLinked)
                    .put("physics_linked_rendered",renderedLinked ?: JSONObject.NULL).put("physics_linked_consistent",if(fresh && renderedLinked!=null)expectedLinked==renderedLinked else JSONObject.NULL)
                    .put("revision",revision()).put("project",project.name).put("duration",project.durationSeconds).put("fps",previewFps)
                    .put("layer",JSONObject(session.serialize())).put("snapshot",JSONObject(latestEditorSnapshot)).put("source_configs",sources)
                    .put("fullscreen",fullscreenPreview).put("preview_width",glView.width).put("preview_height",glView.height).put("preview_ready",fresh).put("preview_status",statusText.text.toString()).put("playing",previewPlaying.get())
                    .put("seconds",editorPreviewFrame.toDouble()/previewFps).put("draft",activeEditorPanel?.hasControlDraft()==true || draftActive || editorDraft.get()!=null)
            }
            "scene.patch","scene.validate"->{
                clean();lease();val text=PrismControl.patch(session.serialize(),args.getJSONArray("ops"));session.validateControl(text)
                val catalog=JSONObject(latestEditorSnapshot)
                if(!previewReloadRequested && catalog.optInt("_revision",-1)==previewRevision && !catalog.optBoolean("_draft"))
                    StudioEdits.validateLoaded(JSONObject(text),catalog)
                val error=NativeFluidRenderer.nativeValidateControl(project.rootDir.absolutePath,text,previewLook);require(error.isEmpty()){error}
                if(name=="scene.patch"){session.applyControl(text);controlRevision=java.util.UUID.randomUUID().toString();reload()}
                return JSONObject().put("revision",revision()).put("validated",true).put("saved",name=="scene.patch").put("gpu_reload_pending",name=="scene.patch")
            }
            "scene.select"->{clean();val key=args.getString("model_key");val index=session.entries.indices.firstOrNull {session.modelKey(it)==key} ?: error("Unknown model key")
                val node=args.optInt("node",-1);require(node>= -1)
                if(node>=0){val rows=JSONObject(latestEditorSnapshot).optJSONArray("nodes") ?: error("Wait for preview");require((0 until rows.length()).any {val r=rows.getJSONObject(it);r.getInt("model")==index && r.getInt("node")==node && r.optString("name")==args.optString("name")}) {"Node identity absent from current catalog"}}
                session.selected=index;session.selectedNode=node;session.selectedNodeName=args.optString("name","");editorSelection=index;editorNode=node;activeEditorPanel?.refresh();glView.requestRender()
            }
            "preview.seek"->{clean();val seconds=args.getDouble("seconds");require(seconds>=0 && seconds<project.durationSeconds);stopPreview();editorPreviewFrame=EditorFrameTime(project.durationSeconds,previewFps).frame(seconds);previewFrame=editorPreviewFrame;glView.requestRender()}
            "preview.play"->{clean();check(editorActive) {"Open editor first"};previewPlaying.set(args.getBoolean("playing"));handler.removeCallbacks(previewTick);nextPreviewTickNs=0L;if(previewPlaying.get())handler.post(previewTick)}
            "history.undo","history.redo"->{clean();lease();if(name=="history.undo")session.undo()else session.redo();controlRevision=java.util.UUID.randomUUID().toString();reload()}
            "project.save_copy"->{clean();chooseEditorCopyName();return JSONObject().put("requires_user_action",true).put("message","Choose copy name and destination on the phone")}
            else->error("Unknown command")
        }
        return JSONObject().put("revision",revision()).put("accepted",true)
    }

    private fun closeSceneEditor() {
        cancelEditorDraft();stopPreview();activeEditorPanel=null
        if(::editorHandles.isInitialized)editorHandles.visibility=View.GONE
        editorActive=false
        editorSelection=-1;editorNode=-1
        if(::editorContainer.isInitialized) {
            editorContainer.visibility=View.GONE
            editorContainer.removeAllViews()
            mainControls.visibility=View.VISIBLE
            glView.requestRender()
        }
    }

    private fun chooseEditorCopyName() {
        val project=currentProject ?: return
        val input=EditText(this).apply {
            setSingleLine(true)
            setText(project.name.replace(Regex("[^\\p{L}\\p{N}_ -]+"),"_").take(60)+"_Edited")
            contentDescription="New project folder name"
        }
        android.app.AlertDialog.Builder(this)
            .setTitle("Save a new project copy")
            .setMessage("Choose a new folder name, then select its parent folder.")
            .setView(input)
            .setNegativeButton("Cancel",null)
            .setPositiveButton("Choose parent") { _,_ ->
                pendingEditorSave=project to input.text.toString().trim()
                pickEditedCopy.launch(null)
            }.show()
    }

    private fun saveEditorCopy(uri:Uri,project:ImportedProject,name:String) {
        if(!isImporting.compareAndSet(false,true))return
        stopPreview()
        setBusy(true)
        editorContainer.visibility=View.GONE
        statusText.text="Saving project copy…"
        lifecycleScope.launch {
            try {
                val saved=withContext(Dispatchers.IO) {
                    SceneEditorStorage.saveCopy(this@MainActivity,uri,name,project.rootDir)
                }
                statusText.text="Saved new project folder: $name"
                Toast.makeText(this@MainActivity,"Project copy saved: $saved",Toast.LENGTH_LONG).show()
            } catch(error:CancellationException) {throw error}
            catch(error:Exception) {statusText.text="Save failed: ${error.message}"}
            finally {
                isImporting.set(false)
                setBusy(false)
                val message=statusText.text
                if(editorSession!=null)openSceneEditor()
                statusText.text=message
            }
        }
    }

    private fun updateOutputChoices(project: ImportedProject?) {
        val width = project?.defaultWidth ?: 720
        val height = project?.defaultHeight ?: 1280
        val fps = project?.defaultFps ?: 30
        resSpinner.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, listOf("Project: $width × $height", "720 × 1280", "1080 × 1920"))
        fpsSpinner.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, listOf("Project: $fps FPS", "30 FPS", "24 FPS", "60 FPS", "120 FPS"))
        resSpinner.setSelection(0)
        fpsSpinner.setSelection(0)
    }

    private fun selectedResolution(): Pair<Int, Int> = when (resSpinner.selectedItemPosition) {
        1 -> 720 to 1280
        2 -> 1080 to 1920
        else -> (currentProject?.defaultWidth ?: 720) to (currentProject?.defaultHeight ?: 1280)
    }
    private fun selectedFps(): Int = when (fpsSpinner.selectedItemPosition) {
        1 -> 30
        2 -> 24
        3 -> 60
        4 -> 120
        else -> currentProject?.defaultFps ?: 30
    }
    private fun stopPreview() {
        previewPlaying.set(false)
        if(editorActive)previewFrame=editorPreviewFrame
        nextPreviewTickNs = 0L
        handler.removeCallbacks(previewTick)
    }
    private fun setBusy(busy: Boolean) {
        progressBar.visibility = if (isExporting.get()) View.VISIBLE else View.GONE
        editorButton.isEnabled = !busy
        importButton.isEnabled = !busy
        folderButton.isEnabled = !busy
        reloadFolderButton.isEnabled = !busy
        renderButton.isEnabled = !busy
        previewButton.isEnabled = !busy
        resSpinner.isEnabled = !busy
        fpsSpinner.isEnabled = !busy
        lookSpinner.isEnabled = !busy
        presetSpinner.isEnabled = !busy
    }
    private fun showPreviewError(message: String) {
        previewPlaying.set(false)
        runOnUiThread {
            handler.removeCallbacks(previewTick)
            if (!isExporting.get()) statusText.text = "Preview error: ${message.ifBlank { "GPU initialization or rendering failed" }}"
        }
    }
    private fun releasePreview(): CountDownLatch {
        val released = CountDownLatch(1)
        glView.queueEvent {
            try {
                NativeFluidRenderer.nativeReleasePreview()
                previewReady = false
                previewReloadRequested = true
            } finally { released.countDown() }
        }
        return released
    }

    private fun onProjectLoaded(project: ImportedProject) {
        closeSceneEditor()
        editorSession=null;latestEditorSnapshot="{}"
        previewRevision++
        currentProject = project
        previewEnabled.set(true)
        announcePreviewReady = true
        previewFrame = 0
        previewFps = project.defaultFps
        previewQuality = project.defaultQualityIndex
        updateOutputChoices(project)
        presetSpinner.setSelection(project.defaultQualityIndex)
        glView.setAspect(project.defaultWidth, project.defaultHeight)
        progressBar.max = project.totalFrames
        progressBar.progress = 0
        statusText.text = "Loaded ${project.name}; preparing GPU preview…"
    }

    private fun importProjectZip(uri: Uri) {
        if (isExporting.get() || !isImporting.compareAndSet(false, true)) return
        stopPreview()
        setBusy(true)
        statusText.text = "Importing and validating ZIP project…"
        val released = releasePreview()
        lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    check(released.await(30, TimeUnit.SECONDS)) { "Preview did not release its GPU assets; reopen the app and retry" }
                    StreamingZipExtractor.extractAndValidate(this@MainActivity, uri, File(filesDir, "active_project"))
                }
            }
            result.onSuccess { onProjectLoaded(it) }
                .onFailure { statusText.text = "Import failed: ${it.message}" }
            isImporting.set(false)
            setBusy(false)
            previewReloadRequested = true
            glView.requestRender()
        }
    }

    private fun importProjectFolder(treeUri: Uri) {
        if (isExporting.get() || !isImporting.compareAndSet(false, true)) return
        stopPreview()
        setBusy(true)
        statusText.text = "Syncing project folder from phone storage…"
        val released = releasePreview()
        lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    check(released.await(30, TimeUnit.SECONDS)) { "Preview did not release its GPU assets; reopen the app and retry" }
                    StreamingZipExtractor.importFromFolder(this@MainActivity, treeUri, File(filesDir, "active_project"))
                }
            }
            result.onSuccess { onProjectLoaded(it) }
                .onFailure { statusText.text = "Folder load failed: ${it.message}" }
            isImporting.set(false)
            setBusy(false)
            previewReloadRequested = true
            glView.requestRender()
        }
    }

    private fun chooseSupportedOutput(project: ImportedProject) {
        if (!checkingEncoder.compareAndSet(false, true)) return
        val (width, height) = selectedResolution()
        val fps = selectedFps()
        val previousStatus = statusText.text
        setBusy(true)
        statusText.text = "Checking hardware encoder for $width × $height at $fps FPS…"
        lifecycleScope.launch {
            try {
                val unsupportedMessage = withContext(Dispatchers.IO) {
                    val ratesToCheck = listOf(24, 30, 60, 120, fps)
                    val supported = VideoEncoder.supportedFrameRates(width, height, ratesToCheck)
                    if (fps in supported) null else buildString {
                        append("The phone reports no hardware H.264 support for $width × $height at $fps FPS.")
                        append("\n\nReported frame rates")
                        val resolutions = listOf(width to height, 720 to 1280, 1080 to 1920).distinct()
                        for ((w, h) in resolutions) {
                            val rates = if (w == width && h == height) supported
                                else VideoEncoder.supportedFrameRates(w, h, ratesToCheck)
                            val label = if (rates.isEmpty()) "none" else rates.joinToString() + " FPS"
                            append("\n$w × $h — $label")
                        }
                        append("\n\nChoose a supported resolution and frame rate.")
                    }
                }
                if (!destroyed.get() && currentProject === project) {
                    statusText.text = previousStatus
                    if (unsupportedMessage == null) {
                        val name = project.name.replace(Regex("[^\\p{L}\\p{N}_-]+"), "_").take(70)
                        pickOutputMp4.launch("${name}_Prism.mp4")
                    } else {
                        android.app.AlertDialog.Builder(this@MainActivity)
                            .setTitle("Unsupported output setting")
                            .setMessage(unsupportedMessage)
                            .setPositiveButton("OK", null)
                            .show()
                    }
                }
            } catch (error: CancellationException) {
                throw error
            } catch (error: Exception) {
                if (!destroyed.get()) statusText.text = "Encoder check failed: ${error.message}"
            } finally {
                checkingEncoder.set(false)
                if (!destroyed.get() && !isExporting.get() && !isImporting.get()) setBusy(false)
            }
        }
    }

    private fun startOfflineRender(outputUri: Uri) {
        val project = currentProject ?: return
        if (!isExporting.compareAndSet(false, true)) return
        val (width, height) = selectedResolution()
        val fps = selectedFps()
        val look = lookSpinner.selectedItemPosition.coerceIn(0, 2)
        val quality = presetSpinner.selectedItemPosition.coerceIn(0, 2)
        val frames = project.frameCount(fps) // Preserve duration at every output frame rate.
        stopPreview()
        previewEnabled.set(false)
        renderPaused.set(false)
        renderCancelled.set(false)
        setBusy(true)
        progressBar.max = frames
        progressBar.progress = 0
        statusText.text = "Preparing $width × $height, $fps FPS, $frames frames…"
        val released = releasePreview()
        exportExecutor.execute {
            var encoder: VideoEncoder? = null
            var submittedFrames = 0
            var finalized = false
            var nativeStarted = false
            var failure: Throwable? = null
            try {
                check(released.await(30, TimeUnit.SECONDS)) { "Preview GPU release timed out" }
                val descriptor = contentResolver.openFileDescriptor(outputUri, "rw") ?: error("Cannot open MP4 destination")
                val baseBitrate = if (width >= 1080) 14_000_000 else 8_000_000
                val bitrate = (baseBitrate.toLong() * maxOf(30, fps) / 30).toInt()
                val activeEncoder = VideoEncoder(width, height, fps, bitrate, descriptor)
                encoder = activeEncoder
                check(NativeFluidRenderer.nativeStartExport(activeEncoder.inputSurface, project.rootDir.absolutePath, width, height, quality, look)) {
                    NativeFluidRenderer.nativeLastError(true).ifBlank { "Cannot initialize GPU export" }
                }
                nativeStarted = true
                for (frame in 0 until frames) {
                    if (renderCancelled.get()) break
                    while (renderPaused.get() && !renderCancelled.get()) Thread.sleep(100)
                    if (renderCancelled.get()) break
                    val telemetry = telemetryMonitor.sample()
                    if (telemetry.thermalSevere) Thread.sleep(300)
                    activeEncoder.drain(false)
                    val ptsNs = frame.toLong() * 1_000_000_000L / fps
                    check(NativeFluidRenderer.nativeRenderExportFrame(frame, fps.toFloat(), ptsNs)) {
                        NativeFluidRenderer.nativeLastError(true).ifBlank { "GPU export failed at frame $frame" }
                    }
                    submittedFrames = frame + 1
                    activeEncoder.drain(false)
                    if (frame % fps == 0 || submittedFrames == frames) checkpointManager.save(RenderCheckpoint(project.rootDir.absolutePath, width, height, fps, quality, frame, frames))
                    val timings = NativeFluidRenderer.nativeGetTimings(true)
                    runOnUiThread {
                        if (!destroyed.get()) {
                            progressBar.progress = frame + 1
                            statusText.text = "Rendering ${frame + 1} / $frames • ${activeEncoder.codecName}"
                            telemetryText.text = "Submit sim/render: %.1f / %.1f ms | RAM: %d/%d MB | %s".format(
                                timings.getOrElse(0) { 0f }, timings.getOrElse(1) { 0f }, telemetry.usedRamMb, telemetry.totalRamMb, telemetry.thermalLabel
                            )
                        }
                    }
                }
                NativeFluidRenderer.nativeStopExport()
                nativeStarted = false
                if (submittedFrames > 0) { activeEncoder.finish(); finalized = true }
                if (!renderCancelled.get() && finalized) {
                    checkpointManager.clear()
                    File(filesDir, "last_crash.txt").delete()
                }
            } catch (error: Throwable) {
                failure = error
                runCatching { File(filesDir, "last_crash.txt").writeText("${error.javaClass.simpleName}: ${error.message}") }
            } finally {
                if (nativeStarted) runCatching { NativeFluidRenderer.nativeStopExport() }
                encoder?.close()
                if (!finalized) runCatching { contentResolver.delete(outputUri, null, null) }
                isExporting.set(false)
                val error = failure
                runOnUiThread {
                    if (!destroyed.get()) {
                        setBusy(false)
                        statusText.text = when {
                            error != null -> "Render error: ${error.message}"
                            renderCancelled.get() && finalized -> "Cancelled. Saved a $submittedFrames-frame partial MP4."
                            renderCancelled.get() -> "Render cancelled before the first frame."
                            finalized -> "Render complete: $frames frames, ${project.durationSeconds}s. MP4 saved."
                            else -> "No frames were written."
                        }
                        previewReloadRequested = true
                        previewFrame = 0
                        // Keep the large GLB unloaded until Play is requested.
                    }
                }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        resumedForCapture=true
        if (::glView.isInitialized) { glView.onResume(); glView.requestRender() }
    }
    override fun onPause() {
        resumedForCapture=false
        pendingPng.getAndSet(null)?.complete?.invoke(JSONObject().put("ok",false).put("error","Preview paused"))
        stopPreview()
        if (::glView.isInitialized) {
            // Export already released preview. Do not block the UI pause path
            // waiting for its unrelated native rendering mutex.
            if (!isExporting.get() && !isImporting.get()) releasePreview()
            glView.onPause()
        }
        super.onPause()
    }
    override fun onDestroy() {
        controlDialog?.dismiss()
        controlServer?.close();controlServer=null
        pendingPng.getAndSet(null)?.complete?.invoke(JSONObject().put("ok",false).put("error","Activity closed"))
        pngExecutor.shutdown()
        destroyed.set(true)
        renderCancelled.set(true)
        renderPaused.set(false)
        handler.removeCallbacksAndMessages(null)
        // Let the dedicated export thread release EGL, MediaCodec and the FD.
        exportExecutor.shutdown()
        super.onDestroy()
    }
}

private class ProjectSurfaceView(context: Context) : GLSurfaceView(context) {
    private var aspect = 9.0 / 16.0
    fun setAspect(width: Int, height: Int) {
        aspect = width.toDouble() / height.coerceAtLeast(1)
        requestLayout()
    }
    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val maxWidth = MeasureSpec.getSize(widthMeasureSpec)
        val maxHeight = MeasureSpec.getSize(heightMeasureSpec)
        val width = minOf(maxWidth, (maxHeight * aspect).toInt()).coerceAtLeast(1)
        val height = minOf(maxHeight, (width / aspect).toInt()).coerceAtLeast(1)
        setMeasuredDimension(width, height)
    }
}
