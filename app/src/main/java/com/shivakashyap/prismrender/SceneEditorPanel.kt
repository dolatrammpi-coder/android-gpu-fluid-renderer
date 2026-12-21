package com.shivakashyap.prismrender

import android.content.Context
import android.app.AlertDialog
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
        setOnClickListener { perform(block) }
    }
    private fun perform(block: () -> Unit) {
        try { block() } catch(error: Exception) {
            Toast.makeText(context,error.message ?: "Editor action failed",Toast.LENGTH_LONG).show()
        }
    }
    private fun confirm(title: String, message: String, block: () -> Unit) {
        AlertDialog.Builder(context).setTitle(title).setMessage(message)
            .setNegativeButton("वापस / Cancel",null)
            .setPositiveButton("लागू करें / Apply") { _,_ -> perform(block) }.show()
    }
    private fun showHelp() {
        val message=if(cameraMode) """
            Camera कैसे बदलें

            Position camera की जगह है। Target वह जगह है जहाँ camera देखता है। दोनों world metres में हैं।

            पहली बार दिखने वाले numbers एक default pose हैं, आपके imported GLB camera की जगह नहीं। Apply fixed camera पूरे वीडियो के लिए यही स्थिर shot लगाएगा।

            Slider खींचें या number लिखें, फिर Apply fixed camera दबाएँ। Slider अकेले preview नहीं बदलता। Range हर drag के बाद नई value के आसपास बनती है।

            FOV कम करने पर perspective दृश्य पास दिखता है। Ortho height 0 पर perspective है; उससे अधिक पर orthographic है, जैसे 5 का मतलब 5 m ऊँचा frame।

            पहले fixed camera लागू करें, फिर Orbit से target के चारों ओर घुमाएँ, Pan से framing खिसकाएँ और Zoom से पास/दूर करें। ये buttons भरे हुए numbers भी लागू करते हैं।

            Restore authored camera से project का original camera/animation लौटेगा। Undo से पिछला बदलाव लौटाएँ। अभी drag/pinch, camera capture और keyframes नहीं हैं।
        """.trimIndent() else """
            Model कैसे बदलें

            1. सूची से object चुनें। उसकी visible geometry highlight होगी। हर entry पूरा imported model है। एक GLB में पूरी scene हो तो सब साथ बदलेंगे; अंदर की train/stone को अलग चुनना अभी उपलब्ध नहीं।

            2. Position offset मूल जगह से दूरी है। X और Z जमीन की दिशाएँ हैं, Y ऊपर है। उदाहरण: X=0, Y=1, Z=0 से model 1 m ऊपर जाएगा। Camera angle के अनुसार screen की दिशा अलग हो सकती है।

            Slider खींचने पर number तुरंत बदलेगा। ये draft values हैं; preview/video बदलने के लिए Apply दबाएँ। Bar की range छोड़ने पर नई value के आसपास फिर बनेगी। बड़े या अधिक सटीक बदलाव के लिए number लिखें।

            3. Rotation degrees में है। Scale 1 मूल आकार, 2 दोगुना, 0.5 आधा है। फिर Apply transform दबाएँ। Physics की world-space dimensions अलग रहती हैं।

            Hide/Show छिपाता/दिखाता है। Duplicate उसी जगह copy बनाता है; उसे Position से खिसकाएँ। Undo/Redo पिछला बदलाव लौटाता/दोहराता है।

            Preview time और Go से उस second पर देखें। हर edit पर physics शुरू से replay होती है, इसलिए preview में समय लग सकता है।

            Done सिर्फ editor बंद करता है। Save Copy edits को नए folder में रखता है। Source को दोबारा import/reload करने से पहले Save Copy करें।
        """.trimIndent()
        val padding=(16*resources.displayMetrics.density).toInt()
        val text=TextView(context).apply {this.text=message;textSize=16f;setPadding(padding,padding,padding,padding)}
        AlertDialog.Builder(context).setTitle("Editor मदद / Help")
            .setView(ScrollView(context).apply {addView(text)})
            .setPositiveButton("समझ गया / OK",null).show()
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
    private fun sliderSpec(field: EditText): EditorSliderRange.Spec {
        val model=values.indexOf(field)
        if(model>=0)return when(model/3) {
            0 -> EditorSliderRange.Spec(-1_000_000.0,1_000_000.0,5.0)
            1 -> EditorSliderRange.Spec(-1_000_000.0,1_000_000.0,90.0)
            else -> EditorSliderRange.Spec(.001,1000.0,1.0)
        }
        return when(cameraValues.indexOf(field)) {
            6 -> EditorSliderRange.Spec(2.0,178.0,88.0)
            7 -> EditorSliderRange.Spec(0.0,1000.0,5.0,.01)
            else -> EditorSliderRange.Spec(-10000.0,10000.0,5.0)
        }
    }
    private fun fields(parent: LinearLayout, label: String, fields: List<EditText>, axes: Boolean=true) {
        parent.addView(TextView(context).apply {text=label})
        parent.addView(LinearLayout(context).apply {
            fields.forEachIndexed { i,field ->
                val suffix=if(axes) " ${listOf("X","Y","Z")[i]}" else ""
                val column=LinearLayout(context).apply {
                    orientation=VERTICAL
                    if(axes)addView(TextView(context).apply {text=listOf("X","Y ↑","Z")[i]})
                    field.hint=if(axes) listOf("X","Y","Z")[i] else label
                    field.contentDescription=label+suffix
                    addView(DragNumberControl(context,field,sliderSpec(field)))
                }
                addView(column,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            }
        })
    }
    init {
        orientation=VERTICAL
        val tabs=RadioGroup(context).apply {orientation=HORIZONTAL}
        val modelTab=RadioButton(context).apply {id=View.generateViewId();text="Models / वस्तुएँ"}
        val cameraTab=RadioButton(context).apply {id=View.generateViewId();text="Camera / कैमरा"}
        tabs.addView(modelTab);tabs.addView(cameraTab);tabs.check(modelTab.id);addView(tabs)
        addView(action("कैसे इस्तेमाल करें? / Help") {showHelp()})
        tabs.setOnCheckedChangeListener { _, id ->
            cameraMode=id==cameraTab.id
            modelControls.visibility=if(cameraMode)View.GONE else View.VISIBLE
            cameraControls.visibility=if(cameraMode)View.VISIBLE else View.GONE
            selection(if(cameraMode)-1 else session.selected)
        }
        val body=LinearLayout(context).apply { orientation=VERTICAL }
        modelControls.addView(TextView(context).apply { text="Object चुनें → slider खींचें या number भरें → Apply दबाएँ";textSize=14f })
        modelControls.addView(objects);modelControls.addView(details)
        listOf("Position • मूल जगह से दूरी (m)","Rotation • घुमाव (degrees)","Scale • आकार (1 = मूल)").forEachIndexed { row,label ->
            fields(modelControls,label,values.slice(row*3..row*3+2))
        }
        modelControls.addView(action("बदलाव लगाएँ / Apply transform") {
            val parsed=values.map { it.text.toString().trim().toDoubleOrNull() ?: error("Enter finite X, Y and Z numbers") }
            session.apply(parsed.subList(0,3),parsed.subList(3,6),parsed.subList(6,9))
            changed();refresh()
        })
        modelControls.addView(LinearLayout(context).apply {
            visibilityButton=action("Hide") { session.toggleVisibility();changed();refresh() }
            addView(visibilityButton,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Copy / नकल") { session.duplicate();changed();refresh();Toast.makeText(context,"Copy उसी जगह बनी है। Position से खिसकाएँ।",Toast.LENGTH_LONG).show() },LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        cameraControls.addView(cameraStatus)
        cameraControls.addView(TextView(context).apply {text="Slider खींचने पर number बदलेगा। Preview/video में लगाने के लिए Apply fixed camera दबाएँ।"})
        fields(cameraControls,"Camera position (world metres)",cameraValues.slice(0..2))
        fields(cameraControls,"Look-at target (world metres)",cameraValues.slice(3..5))
        fields(cameraControls,"Vertical FOV (degrees)",listOf(cameraValues[6]),false)
        fields(cameraControls,"Ortho height (m), 0 = perspective",listOf(cameraValues[7]),false)
        cameraControls.addView(TextView(context).apply {
            text="Apply fixes this shot for the entire video. Initial fields are a default pose, not the imported GLB view. World up is Y."
        })
        cameraControls.addView(action("Apply fixed camera") {
            val camera=readCamera().also {it.validate()}
            val apply={session.applyCamera(camera);changed();refresh()}
            if(session.camera==null)confirm("पूरे वीडियो का camera बदलें?",
                "ये numbers default pose हो सकते हैं। इससे original camera animation की जगह पूरे वीडियो में एक fixed shot लगेगा। Restore authored camera से वापस जा सकते हैं।",apply)
            else apply()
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
        body.addView(TextView(context).apply {text="इस second पर देखें / Preview time"})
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
        body.addView(action("इस session के बदलाव हटाएँ / Discard") {
            confirm("Session के बदलाव हटाएँ?","इस editing session की शुरुआत वाली स्थिति लौटेगी। इस session की Undo/Redo history भी हटेगी।") {
                session.discardSession();changed();refresh()
            }
        })
        addView(ScrollView(context).apply { addView(body) },LayoutParams(LayoutParams.MATCH_PARENT,(260*resources.displayMetrics.density).toInt()))
        addView(LinearLayout(context).apply {
            addView(action("नई copy सहेजें / Save Copy",save),LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("बंद करें / Done",done),LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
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
        cameraStatus.text=if(session.camera==null) "Project का original camera चालू • नीचे default numbers हैं" else "Fixed camera चालू • पूरे preview और video में"
    }
    private fun showEntry() {
        val e=session.entries[session.selected]
        details.text=session.sources[e.sourceIndex].path+"\nपूरा model चुना है • अंदर के meshes अलग नहीं चुने जा सकते। Physics dimensions अलग हैं।"
        (e.position+e.rotation+e.scale).forEachIndexed { i,n -> values[i].setText(n.toString()) }
        visibilityButton.text=if(e.visible) "छिपाएँ / Hide" else "दिखाएँ / Show"
        undoButton.isEnabled=session.canUndo;redoButton.isEnabled=session.canRedo
        selection(if(cameraMode)-1 else session.selected)
    }
}
