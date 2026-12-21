package com.shivakashyap.prismrender

import android.content.Context
import android.text.InputType
import android.view.View
import android.widget.*

/** Model offsets and a fixed world-space camera, with shared edit history. */
class SceneEditorPanel(context: Context, private val session: SceneEditorSession,
    private val changed: () -> Unit, private val selection: (Int) -> Unit,
    private val save: () -> Unit, private val done: () -> Unit,
    private val previewSeconds: Double, private val seek: (Double) -> Unit) : LinearLayout(context) {
    private val objects=Spinner(context)
    private val details=TextView(context)
    private fun numberField(label: String) = EditText(context).apply {
        inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or InputType.TYPE_NUMBER_FLAG_SIGNED
        setSingleLine(true);textSize=13f;contentDescription=label
    }
    private val values=Array(9) { numberField("Model transform value") }
    private val cameraValues=Array(8) { numberField("Camera value") }
    private val cameraStatus=TextView(context)
    private val modelControls=LinearLayout(context).apply {orientation=VERTICAL}
    private val cameraControls=LinearLayout(context).apply {orientation=VERTICAL;visibility=View.GONE}
    private lateinit var visibilityButton: Button
    private lateinit var undoButton: Button
    private lateinit var redoButton: Button
    private var updating=false
    private var cameraMode=false

    private fun action(text: String, block: () -> Unit) = Button(context).apply {
        this.text=text
        setOnClickListener {
            try { block() } catch(error: Exception) {
                Toast.makeText(context,error.message ?: "Editor action failed",Toast.LENGTH_LONG).show()
            }
        }
    }
    private fun readCamera(): SceneEditorSession.Camera {
        val v=cameraValues.map {it.text.toString().trim().toDoubleOrNull() ?: error("Enter finite camera numbers")}
        return SceneEditorSession.Camera(v.subList(0,3),v.subList(3,6),v[6],v[7])
    }
    private fun navigate(operation: (SceneEditorSession.Camera) -> SceneEditorSession.Camera) {
        require(session.camera!=null) { "Apply a fixed camera before navigating" }
        session.applyCamera(operation(readCamera()))
        changed();refresh()
    }
    private fun fields(parent: LinearLayout, label: String, fields: List<EditText>, axes: Boolean=true) {
        parent.addView(TextView(context).apply {text=label})
        parent.addView(LinearLayout(context).apply {
            fields.forEachIndexed { i,field ->
                val suffix=if(axes) " ${listOf("X","Y","Z")[i]}" else ""
                addView(field.apply {hint=if(axes) listOf("X","Y","Z")[i] else label;contentDescription=label+suffix},
                    LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            }
        })
    }
    init {
        orientation=VERTICAL
        val tabs=RadioGroup(context).apply {orientation=HORIZONTAL}
        val modelTab=RadioButton(context).apply {id=View.generateViewId();text="Models"}
        val cameraTab=RadioButton(context).apply {id=View.generateViewId();text="Camera"}
        tabs.addView(modelTab);tabs.addView(cameraTab);tabs.check(modelTab.id);addView(tabs)
        tabs.setOnCheckedChangeListener { _, id ->
            cameraMode=id==cameraTab.id
            modelControls.visibility=if(cameraMode)View.GONE else View.VISIBLE
            cameraControls.visibility=if(cameraMode)View.VISIBLE else View.GONE
            selection(if(cameraMode)-1 else session.selected)
        }
        val body=LinearLayout(context).apply { orientation=VERTICAL }
        modelControls.addView(TextView(context).apply { text="Model offsets from imported transform";textSize=14f })
        modelControls.addView(objects);modelControls.addView(details)
        listOf("Position offset (m)","Rotation offset (degrees)","Scale multiplier").forEachIndexed { row,label ->
            fields(modelControls,label,values.slice(row*3..row*3+2))
        }
        modelControls.addView(action("Apply transform") {
            val parsed=values.map { it.text.toString().trim().toDoubleOrNull() ?: error("Enter finite X, Y and Z numbers") }
            session.apply(parsed.subList(0,3),parsed.subList(3,6),parsed.subList(6,9))
            changed();refresh()
        })
        modelControls.addView(LinearLayout(context).apply {
            visibilityButton=action("Hide") { session.toggleVisibility();changed();refresh() }
            addView(visibilityButton,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Duplicate") { session.duplicate();changed();refresh() },LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        cameraControls.addView(cameraStatus)
        fields(cameraControls,"Camera position (world metres)",cameraValues.slice(0..2))
        fields(cameraControls,"Look-at target (world metres)",cameraValues.slice(3..5))
        fields(cameraControls,"Vertical FOV (degrees)",listOf(cameraValues[6]),false)
        fields(cameraControls,"Ortho height (m), 0 = perspective",listOf(cameraValues[7]),false)
        cameraControls.addView(TextView(context).apply {
            text="Apply fixes this shot for the entire video. Initial fields are a default pose, not the imported GLB view. World up is Y."
        })
        cameraControls.addView(action("Apply fixed camera") {
            session.applyCamera(readCamera())
            changed();refresh()
        })
        cameraControls.addView(TextView(context).apply {
            text="Step controls apply the entered camera fields. Orbit 5°, pan 5% of distance/ortho height, zoom 10%. Apply a fixed camera first."
        })
        fun navigationRow(vararg buttons: Pair<String, () -> Unit>) {
            cameraControls.addView(LinearLayout(context).apply {
                buttons.forEach { (label,block) -> addView(action(label,block),LayoutParams(0,LayoutParams.WRAP_CONTENT,1f)) }
            })
        }
        navigationRow("Orbit left" to {navigate {CameraNavigation.orbit(it,-5.0,0.0)}},
            "Orbit right" to {navigate {CameraNavigation.orbit(it,5.0,0.0)}})
        navigationRow("Orbit up" to {navigate {CameraNavigation.orbit(it,0.0,5.0)}},
            "Orbit down" to {navigate {CameraNavigation.orbit(it,0.0,-5.0)}})
        navigationRow("Pan left" to {navigate {CameraNavigation.pan(it,-.05,0.0)}},
            "Pan right" to {navigate {CameraNavigation.pan(it,.05,0.0)}})
        navigationRow("Pan up" to {navigate {CameraNavigation.pan(it,0.0,.05)}},
            "Pan down" to {navigate {CameraNavigation.pan(it,0.0,-.05)}})
        navigationRow("Zoom in" to {navigate {CameraNavigation.zoom(it,.9)}},
            "Zoom out" to {navigate {CameraNavigation.zoom(it,1/.9)}})
        cameraControls.addView(action("Restore authored camera") {session.restoreAuthoredCamera();changed();refresh()})
        body.addView(modelControls);body.addView(cameraControls)
        val time=EditText(context).apply {
            inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL
            setSingleLine(true);setText(previewSeconds.toString())
            contentDescription="Preview time in seconds"
        }
        body.addView(TextView(context).apply {text="Preview time (seconds)"})
        body.addView(LinearLayout(context).apply {
            addView(time,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Go") {seek(time.text.toString().toDoubleOrNull() ?: error("Enter preview seconds"))})
        })
        body.addView(LinearLayout(context).apply {
            undoButton=action("Undo") { session.undo();changed();refresh() }
            redoButton=action("Redo") { session.redo();changed();refresh() }
            addView(undoButton,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(redoButton,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        body.addView(action("Discard this editing session") { session.discardSession();changed();refresh() })
        addView(ScrollView(context).apply { addView(body) },LayoutParams(LayoutParams.MATCH_PARENT,(260*resources.displayMetrics.density).toInt()))
        addView(LinearLayout(context).apply {
            addView(action("Save Copy",save),LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Done",done),LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        objects.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(parent: AdapterView<*>?) {}
            override fun onItemSelected(parent: AdapterView<*>?,view: View?,position: Int,id: Long) {
                if(!updating) {session.selected=position;showEntry()}
            }
        }
        refresh()
    }
    fun refresh() {
        updating=true
        objects.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,session.entries.indices.map {session.label(it)})
        objects.setSelection(session.selected)
        updating=false
        showEntry()
        val camera=session.camera ?: SceneEditorSession.Camera()
        (camera.position+camera.target+listOf(camera.fovDeg,camera.orthoHeight)).forEachIndexed {i,n -> cameraValues[i].setText(n.toString())}
        cameraStatus.text=if(session.camera==null) "Authored camera active" else "Fixed editor camera active • preview and export"
    }
    private fun showEntry() {
        val e=session.entries[session.selected]
        details.text=session.sources[e.sourceIndex].path+"\nWhole model including its animation/camera. World-space effects are separate."
        (e.position+e.rotation+e.scale).forEachIndexed { i,n -> values[i].setText(n.toString()) }
        visibilityButton.text=if(e.visible) "Hide" else "Show"
        undoButton.isEnabled=session.canUndo;redoButton.isEnabled=session.canRedo
        selection(if(cameraMode)-1 else session.selected)
    }
}
