package com.shivakashyap.prismrender

import android.content.Context
import android.app.AlertDialog
import android.text.InputType
import android.view.View
import android.widget.*
import org.json.JSONObject
import org.json.JSONArray

/** Model offsets and a fixed world-space camera, with shared edit history. */
class SceneEditorPanel(context: Context, private val session: SceneEditorSession,
    private val changed: () -> Unit, private val selection: (Int) -> Unit,
    private val save: () -> Unit, private val done: () -> Unit,
    private val previewSeconds: Double, private val seek: (Double) -> Unit,
    private val duration: Double,private val fps: Int,private val now: ()->Double,private val play: ()->Unit,
    private val live: (String)->Unit,private val cancelDraft: ()->Unit,
    private val isPlaying: ()->Boolean,private val playDraft: ()->Unit) : LinearLayout(context) {
    private val objects=Spinner(context)
    private val nodes=Spinner(context)
    private var nodeRows=emptyList<JSONObject>()
    private var nodeSignature=""
    private var snapshot=JSONObject()
    private val physicsMode=CheckBox(context).apply {text="Physics follows edits / dimensions साथ बदलें"}
    private val physicsStatus=TextView(context)
    private fun physicsItems(): List<JSONObject> {
        val rows=snapshot.optJSONObject("physics")?.optJSONArray("items") ?: JSONArray()
        return (0 until rows.length()).map {rows.getJSONObject(it)}
    }
    private fun choosePhysics(restore: Boolean) {
        require(!hasDraft) {"Apply or cancel the transform draft first"}
        val rows=physicsItems();require(rows.isNotEmpty()) {"No configured bodies/colliders in the loaded project"}
        AlertDialog.Builder(context).setTitle(if(restore)"Restore source physics link" else "Link to ${session.label(session.selected)}")
            .setItems(rows.map {it.getString("label")}.toTypedArray()) {_,which -> perform {
                val row=rows[which];val kind=row.getString("kind");val index=row.getInt("index")
                if(restore) {session.restorePhysicsLink(kind,index);changed();refresh()}
                else if(kind=="body") {
                    val values=booleanArrayOf(row.optBoolean("environment"),row.optBoolean("motion"))
                    AlertDialog.Builder(context).setTitle("Body link • source node name stays")
                        .setMultiChoiceItems(arrayOf("Move/resize floor + container (no tilted floor)","Transform initial velocity + spin"),values) {_,i,checked->values[i]=checked}
                        .setNegativeButton("Cancel",null).setPositiveButton("Link") {_,_->perform {
                            session.linkPhysics(kind,index,values[0],values[1]);changed();refresh()
                        }}.show()
                } else {session.linkPhysics(kind,index);changed();refresh()}
            }}.show()
    }
    private fun refreshPhysics(loadMode: Boolean=false) {
        if(loadMode)physicsMode.isChecked=session.extra.optBoolean("physics_linked",false)
        val linked=session.extra.optJSONArray("physics_links")?.length() ?: 0
        val status="${if(session.extra.optBoolean("physics_linked",false))"Linked dimensions ON" else "Legacy dimensions"} • $linked saved bindings"+
            "\nApply transform/group → clean physics replay. Live drag shows geometry only.\n"+
            physicsItems().joinToString("\n") {it.getString("label")}
        if(physicsStatus.text.toString()!=status)physicsStatus.text=status
    }
    private var lens=SceneEditorSession.Camera()
    private var updatingNodes=false
    private var filling=false
    private var seededCamera=false
    private var hasDraft=false
    var handleMode="Move";private set
    private var studio: StudioPanel?=null
    private lateinit var materialPanel: StudioPanel
    private lateinit var bonePanel: StudioPanel
    private var vfxMode=false
    private lateinit var vfxPanel: VfxEmitterPanel
    private val vfxControls=LinearLayout(context).apply {orientation=VERTICAL;visibility=View.GONE}
    private var lightingMode=false
    private lateinit var lightingPanel: LightingEditorPanel
    private val lightingControls=LinearLayout(context).apply {orientation=VERTICAL;visibility=View.GONE}
    private var timelineMode=false
    private lateinit var timeline: EditorTimelinePanel
    private val timelineControls=LinearLayout(context).apply {orientation=VERTICAL;visibility=View.GONE}
    private val details=TextView(context)
    private val pickPolicy=Spinner(context).apply {
        adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf(
            "Exact surface • alpha ≥5%","Exact fine transparency • alpha ≥0.1%","Exact solid/masked • skip Blend/transmission","Bounds • approximate fallback"))
        contentDescription="Selection surface and transparency policy"
    }
    fun surfacePickPolicy()=pickPolicy.selectedItemPosition

    private val multiSelect=CheckBox(context).apply {text="Multi-select / Group handles";isChecked=session.groupSelection.isNotEmpty()}
    private val groupStatus=TextView(context)
    private var groupGesture: EditorGroupGesture?=null
    private var numericGroupMode: String?=null
    private var loadedToolsSignature: String?=null
    private fun newGroupGesture(mode: String=handleMode): EditorGroupGesture {
        val preset=EditorPrecision.presets[snapPreset.selectedItemPosition]
        val step=if(!snap.isChecked)0.0 else when(mode){"Rotate"->preset.degrees;"Scale"->preset.scale;else->preset.metres}
        return EditorGroupGesture(session,snapshot,listOf("World","Local")[axisSpace.selectedItemPosition],
            listOf("Origin","Centre","Custom")[pivotMode.selectedItemPosition],customPivot(),step)
    }
    private fun customPivot()=pivotFields.map {it.text.toString().toDoubleOrNull() ?: error("Enter pivot XYZ")}
    private fun groupActive()=multiSelect.isChecked && session.groupSelection.isNotEmpty()
    fun groupKeys(): Set<String> = if(!multiSelect.isChecked)emptySet() else session.groupSelection.mapNotNull {t->runCatching {"${session.resolve(t)}:${t.node}"}.getOrNull()}.toSet()
    private fun updateGroupStatus() {
        groupStatus.text="Group: ${session.groupSelection.size}/128 • first root supplies Local axes/Origin. Numeric fields below edit one selection."+
            session.groupSelection.joinToString(prefix="\n",separator="\n") {t->runCatching {session.label(session.resolve(t))+(if(t.node<0)" • model" else " • ${t.name} [${t.node}]")}.getOrDefault("Removed member — clear/reselect")}
        selection(if(handlesEnabled())session.selected else -1)
    }
    private fun chooseGroup() {
        require(!hasDraft) {"Apply or cancel the draft first"}
        val rows=snapshot.optJSONArray("nodes") ?: JSONArray()
        val choices=mutableListOf<Pair<SceneEditorSession.Target,String>>()
        for(i in session.entries.indices)choices.add(session.target(i,-1,"") to session.label(i))
        for(i in 0 until rows.length()) {
            val r=rows.getJSONObject(i)
            if(r.optBoolean("editable",true) && r.optBoolean("active"))choices.add(session.target(r.getInt("model"),r.getInt("node"),r.optString("name")) to "${session.label(r.getInt("model"))} / ${r.optString("name")} [${r.getInt("node")}]")
        }
        val pending=session.groupSelection.toMutableSet()
        AlertDialog.Builder(context).setTitle("Choose group • 128 max")
            .setMultiChoiceItems(choices.map {it.second}.toTypedArray(),choices.map {it.first in pending}.toBooleanArray()) {_,which,checked->if(checked)pending.add(choices[which].first)else pending.remove(choices[which].first)}
            .setNegativeButton("Cancel",null).setPositiveButton("Use group") {_,_->perform {
                require(pending.size<=128) {"Select at most 128 members"}
                session.groupSelection.clear();session.groupSelection.addAll(pending);multiSelect.isChecked=pending.isNotEmpty();groupGesture=null;updateGroupStatus()
            }}.show()
    }
    private fun loadTools() {
        val tools=session.extra.optJSONObject("editor_tools")
        val signature=tools?.toString() ?: "default"
        if(signature==loadedToolsSignature)return
        loadedToolsSignature=signature
        axisSpace.setSelection(listOf("World","Local").indexOf(tools?.getString("space") ?: "World"))
        pivotMode.setSelection(listOf("Origin","Centre","Custom").indexOf(tools?.getString("pivot_mode") ?: "Origin"))
        (0..2).forEach {pivotFields[it].setText((tools?.getJSONArray("pivot")?.getDouble(it) ?: 0.0).toString())}
    }
    private val axisSpace=Spinner(context).apply {
        adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf("World","Local"))
        contentDescription="Transform handle axis space"
    }
    private val pivotMode=Spinner(context).apply {
        adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf("Origin","Centre","Custom"))
        contentDescription="Transform handle pivot"
    }
    private val pivotFields=listOf("Custom pivot world X (m)","Custom pivot world Y (m)","Custom pivot world Z (m)").map {label->numberField(label).apply {setText("0.0")}}
    fun spatialFrame(): EditorSpatial.Frame? {
        if(!handlesEnabled())return null
        if(groupActive())return (groupGesture ?: newGroupGesture()).frame
        val preset=EditorPrecision.presets[snapPreset.selectedItemPosition]
        val step=if(!snap.isChecked)0.0 else when(handleMode){"Rotate"->preset.degrees;"Scale"->preset.scale;else->preset.metres}
        val custom=if(pivotMode.selectedItemPosition==2)pivotFields.map {it.text.toString().toDoubleOrNull() ?: error("Enter custom pivot XYZ")}else listOf(0.0,0.0,0.0)
        return EditorSpatial.frame(snapshot,session.selected,session.selectedNode,session.selectedNodeName,
            listOf("World","Local")[axisSpace.selectedItemPosition],listOf("Origin","Centre","Custom")[pivotMode.selectedItemPosition],custom,step)
    }

    private val transformPart=Spinner(context).apply {
        adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,
            listOf("All XYZ / पूरा transform","Position / जगह","Rotation / घुमाव","Scale / आकार"))
        contentDescription="Transform part for Paste and Reset"
    }
    private val clipboardStatus=TextView(context)
    private lateinit var pasteTransformButton: Button
    private fun savedTransformOnly() {
        val e=session.selectedEntry
        require(!hasDraft && handleStart()==e.position+e.rotation+e.scale) {
            "पहले Apply transform करें या Cancel draft / fields लौटाएँ दबाएँ।"
        }
    }
    private fun transformAction(reset: Boolean) {
        savedTransformOnly()
        val part=SceneEditorSession.TransformPart.values()[transformPart.selectedItemPosition]
        val modified=if(reset)session.resetTransform(part)else session.pasteTransform(part)
        if(modified){changed();refresh()}
        else Toast.makeText(context,"चुना transform हिस्सा पहले से समान है।",Toast.LENGTH_SHORT).show()
    }
    private fun numberField(label: String) = EditText(context).apply {
        inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or InputType.TYPE_NUMBER_FLAG_SIGNED
        setSingleLine(true);textSize=13f;contentDescription=label
    }
    private val values=Array(9) { numberField("Model transform value") }
    private val cameraValues=Array(8) { numberField("Camera value") }
    private val cameraStatus=TextView(context)
    private val snap=CheckBox(context).apply {text="Snap handles / निश्चित step"}
    private val snapPreset=Spinner(context).apply {
        adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf(
            "Fine • Δ0.1 m / Δ5° / ratio Δ0.05","Medium • Δ0.5 m / Δ15° / ratio Δ0.1","Coarse • Δ1 m / Δ45° / ratio Δ0.25"))
        contentDescription="Transform snap precision"
    }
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
        if(studio!=null) {
            AlertDialog.Builder(context).setTitle(if(studio===bonePanel)"Bones" else "Materials").setMessage(
                if(studio===bonePanel)"Objects में rigged model चुनें। Joint rotation clip के ऊपर लगेगा। हाथ या पैर चुनकर IK में parent count और world target दें। 0 से IK बंद होगा। Key बनाने के बाद Apply करें।"
                else "Objects में model चुनें। Material slot बदलने से उसी model के सभी जुड़े meshes बदलेंगे। Copy और Paste केवल values लेते हैं। Preview देखें और Apply से save करें।"
            ).setPositiveButton("OK",null).show();return
        }
        if(vfxMode){AlertDialog.Builder(context).setTitle("VFX Emitter Editor")
            .setMessage("Preset से नया emitter draft बनाएँ या saved emitter चुनें। Position/velocity, particle count, size/color, spread, gravity/drag/floor, lifetime और emission time edit करें। Preview here वर्तमान समय पर दिखाता है; Play VFX preview draft को चलाता है। Apply emitter एक Undo step save करता है, फिर Save Copy करें। Count पूरे window का particle budget है; End के बाद पुराने particles Lifetime तक रहते हैं। Duplicate/Remove saved emitters पर काम करते हैं। Restore authored source settings लौटाता है; Timeline restore सिर्फ timing/enable लौटाता है। बिना link emitters world-space हैं। Link selected model/mesh से local system साथ चलता है; offset/rotation भरें। World trail से पुराने particles पीछे रहते हैं। Life curve particle की उम्र पर लगता है। Collision के लिए Objects में rigid mesh चुनें। VFX key time पर color/size/velocity/intensity भरकर Add/update key करें, फिर Apply emitter से save करें।")
            .setPositiveButton("OK",null).show();return}
        if(lightingMode){AlertDialog.Builder(context).setTitle("Lighting & Shadows")
            .setMessage("Sun direction/color/intensity, exposure, shadow controls और अधिकतम 4 point/spot lights edit करें। Auto preview valid edits के बाद चलता है; Preview nonpersistent है। Apply एक Undo step save करता है। Restore केवल authored lighting लौटाता है। Save Copy से layer रखें। Softness PCF radius है; bias light-depth units में है। Point/spot के अलग shadow maps नहीं हैं। Custom shader controls ignore कर सकता है—status देखें।")
            .setPositiveButton("OK",null).show();return}
        val message=if(timelineMode) """
            Timeline कैसे इस्तेमाल करें

            Bar से समय चुनें और छोड़ें। Play/Pause से shots देखें। Camera tab में Use current view और sliders से pose चुनें, फिर यहाँ समय भरकर Add/Update key दबाएँ।

            Start/End से पहला/आखिरी frame देखें। −1/+1 frame चुने FPS पर एक frame आगे/पीछे करता है। Previous/Next camera key से shots के बीच जाएँ। एक ही displayed frame में कई keys हों तो अलग key देखने के लिए सूची चुनें।

            हर destination key पर Smooth, Linear या Cut चुनें। Smooth धीरे शुरू/खत्म होता है, Linear समान गति रखता है, Cut उसी key पर shot बदलता है। Go to selected key उस key की pose fields में भी भरता है।

            Key का समय बदलना हो तो सूची से key चुनें, seconds में नया समय भरें और Move selected key दबाएँ। उसी stored shot की दूसरी key के लिए Copy selected key चुनें। Pose/easing सुरक्षित रहती हैं; occupied समय पर overwrite नहीं होगा।

            कई camera shots साथ खिसकाने के लिए Camera range में Start/End भरें (दोनों शामिल)। Selected key से भी range के सिरे भर सकते हैं। Shift में +2 से दो seconds आगे, −2 से पीछे जाएँ। Move camera range या Copy camera range दबाएँ। Keys के बीच का अंतर, pose/lens/easing सुरक्षित रहेंगे। टकराव या project सीमा पार होने पर पूरा बदलाव रुकेगा। पूरा range एक Undo है; model/VFX समय अलग रहते हैं।

            Follow selected mesh camera को चुने हुए node के centre के साथ चलाता है। Whole model चुना हो तो उसका पहला loaded mesh इस्तेमाल होता है। Stop follow इसे रोकता है।

            Model times में visibility का From/Until और animation का start time बदलें। Particle VFX में मौजूदा emitter का start/end और enable बदलें। Water physics events की timing इस track से नहीं बदलती।

            Restore model times या Restore selected effect से सिर्फ चुने track की original project timing लौटती है। Effect का original enable/count भी वापस आता है। Preview load होने पर Read से values भरें। Restore को Undo भी कर सकते हैं।

            Undo/Redo सभी इन बदलावों पर काम करता है। Apply/track action के बाद Save Copy करें।
        """.trimIndent() else if(cameraMode) """
            Camera कैसे बदलें

            Position camera की जगह है। Target वह जगह है जहाँ camera देखता है। दोनों world metres में हैं।

            Use current view से preview वाला camera, उसका roll और lens fields में लें। पहला ready preview भी fields भरता है। Apply fixed camera पूरे वीडियो के लिए यही स्थिर shot लगाएगा और editor camera track हटेगा।

            Slider खींचें या number लिखें, फिर Apply fixed camera दबाएँ। Slider live draft preview बदलता है; Apply से save होगा। Range हर drag के बाद नई value के आसपास बनती है।

            Preview पर एक उंगली drag = Orbit। दो उंगली drag = Pan और pinch = Zoom। Gesture भी live draft है; fixed shot के लिए Apply या Timeline में Add/Update key दबाएँ।

            FOV कम करने पर perspective दृश्य पास दिखता है। Ortho height 0 पर perspective है; उससे अधिक पर orthographic है, जैसे 5 का मतलब 5 m ऊँचा frame।

            पहले fixed camera लागू करें, फिर Orbit से target के चारों ओर घुमाएँ, Pan से framing खिसकाएँ और Zoom से पास/दूर करें। ये buttons भरे हुए numbers भी लागू करते हैं।

            Composition actions भी live drafts हैं। Objects में mesh चुनें, Camera में Aim at selected mesh से camera की जगह रखकर उसकी ओर देखें। Recenter से camera और target साथ खिसकते हैं; angle और दूरी बनी रहती है। Whole model पर पहला catalog mesh इस्तेमाल होता है, पूरे model का संयुक्त centre नहीं। यह displayed frame के catalog bounds का centre है, exact skinned surface centre या लगातार Follow नहीं। Preview reload होने के बाद इस्तेमाल करें।

            Roll delta में −180 से 180 degrees भरें या ±5° दबाएँ। यह मौजूदा view पर उतना अतिरिक्त roll लगाता है; absolute roll field नहीं है। Level horizon world Y के अनुसार tilt सीधा करता है। सीधा ऊपर/नीचे देखते समय horizon तय नहीं होता—पहले थोड़ा Orbit करें। Lens/projection वही रहते हैं। Apply fixed camera या Timeline Add/Update key से save करें; Undo या Cancel camera preview से saved preview लौटाएँ। Reload के बाद Use current view से fields भरें।

            Restore authored camera से project का original camera/animation लौटेगा। Undo से पिछला बदलाव लौटाएँ। Use current view मौजूदा view भरता है। Timeline में camera keys और Follow चुन सकते हैं।
        """.trimIndent() else """
            Model कैसे बदलें

            1. सूची से object चुनें। उसकी visible geometry highlight होगी। हर entry पूरा imported model है। एक GLB में पूरी scene हो तो सब साथ बदलेंगे; Static mesh nodes नीचे की सूची या preview पर tap करके चुनें। Skinned meshes को पूरे model के रूप में बदलें।

            2. Position offset मूल जगह से दूरी है। X और Z जमीन की दिशाएँ हैं, Y ऊपर है। उदाहरण: X=0, Y=1, Z=0 से model 1 m ऊपर जाएगा। Camera angle के अनुसार screen की दिशा अलग हो सकती है।

            Slider खींचने पर number तुरंत बदलेगा। ये live draft values हैं; video में save करने के लिए Apply दबाएँ। Bar की range छोड़ने पर नई value के आसपास फिर बनेगी। बड़े या अधिक सटीक बदलाव के लिए number लिखें।

            3. Rotation degrees में है। Scale 1 मूल आकार, 2 दोगुना, 0.5 आधा है। Snap handles से Fine/Medium/Coarse step चुन सकते हैं। Reset selected part में All चुनने से पूरा offset मूल होगा; Position/Rotation/Scale चुनकर सिर्फ वह हिस्सा लौटाएँ। Paste और Reset तुरंत एक saved Undo step हैं। Physics की world-space dimensions अलग रहती हैं।

            Copy saved transform से पहले source के fields Apply करें। फिर destination model/static node चुनें, All या Position/Rotation/Scale चुनकर Paste transform दबाएँ। यह numeric editor offsets की नकल है; अलग GLB origins के कारण world placement अलग हो सकती है। Visibility, timing, camera और बाकी हिस्से सुरक्षित रहते हैं। Copy values और Duplicate model अलग controls हैं। Clipboard इसी खुले editor session तक है; Undo/Discard से clipboard नहीं मिटता, project reload या app restart पर खाली होगा।

            Unapplied fields या live draft होने पर Copy/Paste/Reset रुकेंगे। Apply करें या Cancel draft / fields लौटाएँ से saved values लौटाएँ। Cancel history नहीं बदलता।

            Hide/Show छिपाता/दिखाता है। Duplicate उसी जगह copy बनाता है; उसे Position से खिसकाएँ। Undo/Redo पिछला बदलाव लौटाता/दोहराता है।

            Multi-select चालू करें। Choose group से models/static nodes चुनें, या preview tap से member जोड़ें/हटाएँ। Cyan boxes और group list चुने members दिखाते हैं। 128 selections तक रख सकते हैं। Model और उसका child साथ चुनने पर ancestor root ही transform होगा। Unloaded/removed member पर पूरा operation रुकेगा; clear/reselect करें।

            Group handles या Group delta से Move/Rotate/Scale करें; Uniform सभी axes का scale factor है। Centre सभी roots का साझा bounds centre है। Origin और Local axes पहले root से मिलते हैं। Preview group delta के बाद Apply group delta पूरा group एक Undo में save करता है। Cancel draft saved state लौटाता है। Group चालू रहते numeric single-object Apply रोकता है। बाकी single-object actions उसी current selection पर हैं।

            Save axes/pivot से World/Local, pivot mode और Custom XYZ project में persist होते हैं; Save Copy/reimport और Undo/Redo भी इन्हें रखते हैं। Group membership इसी imported-project editor session तक है। Child के पुराने world-offset edits group के साथ rebase होते हैं; shear जरूरी होने पर पूरा group operation रुकेगा।

            Tap का default Exact surface mode अब GPU पर actual mesh rasterization चुनता है: holes, alpha masks, skin/morph animation और wind/water mesh deformation उसी shader से आते हैं। Alpha ≥5% normal mode है; faint surfaces के लिए Fine transparency लें। Solid/masked mode Blend/transmission surfaces के पीछे चुनता है। 1.5 second के अंदर उसी जगह फिर tap से पीछे का अगला object मिलता है। GPU failure पर अपने-आप approximate selection नहीं होगी; चाहें तो Bounds mode या node list चुनें।

            Surface picking current preview pixel पर है: blur/glow, reflection/refraction में दिखने वाली दूसरी object की image या particles/GPU-fluid को अलग mesh नहीं मानता। Skinned surface का hit exact है, editing अभी whole-model है। Pick pass सिर्फ tap पर चलता है और playback रोकता है। Shader पहली tap पर compile हो सकता है।

            Handles में World या Local चुनें। Local model/node की evaluated directions लेता है; numeric fields पुराने editor offsets ही हैं। Origin पर imported origin, Centre पर active catalog bounds का centre, या Custom में world XYZ pivot चुनें और Update handles दबाएँ। Pivot के चारों ओर Rotate/Scale से जरूरी Position compensation अपने आप save होगा। Pivot बदलने से अकेले object नहीं हिलता और Undo नहीं बनता। Save axes/pivot दबाने पर tool settings भी project में रहेंगी; किया हुआ transform Apply पर save रहता है।

            Snap अब gesture delta का step है: Move metres, Rotate degrees और Scale ratio। Drag शुरू होने पर axes/pivot freeze होते हैं। Tilted/non-uniform case में axis Scale को shear चाहिए तो operation रुकता है; aligned axis या numeric Scale लें। पहले fields Apply/Cancel करें और preview reload होने दें। Physics-driven body की live pose/final replay अलग हो सकती है।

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
        return lens.copy(position=v.subList(0,3),target=v.subList(3,6),fovDeg=v[6],orthoHeight=v[7])
    }
    private fun composeCamera(operation: (SceneEditorSession.Camera)->SceneEditorSession.Camera) {
        cameraGesture(operation(readCamera()),true)
    }
    private fun compositionTarget()=CameraComposition.selectedTarget(snapshot,session.selected,session.selectedNode,session.selectedNodeName)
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
                    addView(DragNumberControl(context,field,sliderSpec(field)) {previewDraft()})
                }
                addView(column,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            }
        })
    }
    init {
        orientation=VERTICAL
        val tabs=RadioGroup(context).apply {orientation=HORIZONTAL}
        val modelTab=RadioButton(context).apply {id=View.generateViewId();text="Objects"}
        val cameraTab=RadioButton(context).apply {id=View.generateViewId();text="Camera"}
        val timelineTab=RadioButton(context).apply {id=View.generateViewId();text="Timeline"}
        val lightingTab=RadioButton(context).apply {id=View.generateViewId();text="Lighting"}
        val vfxTab=RadioButton(context).apply {id=View.generateViewId();text="VFX"}
        val materialsTab=RadioButton(context).apply {id=View.generateViewId();text="Materials"}
        val bonesTab=RadioButton(context).apply {id=View.generateViewId();text="Bones"}
        tabs.addView(modelTab);tabs.addView(cameraTab);tabs.addView(timelineTab);tabs.addView(lightingTab);tabs.addView(vfxTab);tabs.addView(materialsTab);tabs.addView(bonesTab);tabs.check(modelTab.id)
        addView(HorizontalScrollView(context).apply {isHorizontalScrollBarEnabled=false;addView(tabs)})
        addView(action("कैसे इस्तेमाल करें? / Help") {showHelp()})
        tabs.setOnCheckedChangeListener { _, id ->
            if(::lightingPanel.isInitialized)lightingPanel.cancelPending()
            if(::vfxPanel.isInitialized)vfxPanel.cancelPending()
            cancelDraft();hasDraft=false;cameraMode=id==cameraTab.id;timelineMode=id==timelineTab.id;lightingMode=id==lightingTab.id;vfxMode=id==vfxTab.id
            studio=when(id){materialsTab.id->materialPanel;bonesTab.id->bonePanel;else->null}
            materialPanel.visibility=if(studio===materialPanel)View.VISIBLE else View.GONE
            bonePanel.visibility=if(studio===bonePanel)View.VISIBLE else View.GONE
            studio?.refresh()
            if(lightingMode)lightingPanel.refresh()
            if(vfxMode)vfxPanel.refresh()
            modelControls.visibility=if(!handlesEnabled())View.GONE else View.VISIBLE
            cameraControls.visibility=if(cameraMode)View.VISIBLE else View.GONE
            timelineControls.visibility=if(timelineMode)View.VISIBLE else View.GONE
            lightingControls.visibility=if(lightingMode)View.VISIBLE else View.GONE
            vfxControls.visibility=if(vfxMode)View.VISIBLE else View.GONE
            timeline.refresh();selection(if(!handlesEnabled())-1 else session.selected)
        }
        val body=LinearLayout(context).apply { orientation=VERTICAL }
        modelControls.addView(TextView(context).apply { text="Object चुनें → slider खींचें या number भरें → Apply दबाएँ";textSize=14f })
        modelControls.addView(objects);modelControls.addView(nodes);modelControls.addView(details)
        modelControls.addView(TextView(context).apply {text="Surface selection • exact at preview pixel. Quick repeated taps cycle objects behind the surface. Fine transparency selects faint layers; solid/masked clicks through Blend/transmission. Bounds mode is approximate."})
        modelControls.addView(pickPolicy)

        modelControls.addView(multiSelect);modelControls.addView(groupStatus)
        multiSelect.setOnCheckedChangeListener {_,_->groupGesture=null;updateGroupStatus()}
        modelControls.addView(action("Choose group / कई objects चुनें") {chooseGroup()})
        modelControls.addView(action("Add/remove selected from group") {
            savedTransformOnly();val target=session.target()
            if(target in session.groupSelection)session.groupSelection.remove(target)
            else {require(session.groupSelection.size<128);session.groupSelection.add(target)}
            multiSelect.isChecked=session.groupSelection.isNotEmpty();groupGesture=null;updateGroupStatus()
        })
        modelControls.addView(action("Select all loaded models") {
            savedTransformOnly()
            val rows=snapshot.optJSONArray("nodes") ?: JSONArray()
            val models=(0 until rows.length()).map {rows.getJSONObject(it)}.filter {it.optBoolean("active")}.map {it.getInt("model")}.distinct()
            require(models.size<=128) {"Choose at most 128 models"}
            session.groupSelection.clear();session.groupSelection.addAll(models.map {session.target(it,-1,"")})
            multiSelect.isChecked=models.isNotEmpty();groupGesture=null;updateGroupStatus()
        })
        modelControls.addView(action("Clear group") {cancelDraft();session.groupSelection.clear();multiSelect.isChecked=false;refresh()})
        val groupMode=Spinner(context).apply {adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf("Move","Rotate","Scale","Uniform"));contentDescription="Group delta mode"}
        val groupAxis=Spinner(context).apply {adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf("X","Y","Z"));contentDescription="Group delta axis"}
        val groupAmount=numberField("Group delta: metres/degrees or positive scale factor").apply {setText("1.0")}
        modelControls.addView(TextView(context).apply {text="Group delta • Move metres / Rotate degrees / Scale factor. Uniform scales all axes. Centre is shared; Origin/Local use the first root."})
        modelControls.addView(groupMode);modelControls.addView(groupAxis);modelControls.addView(groupAmount)
        fun editGroup(commit: Boolean) {
            require(groupActive()) {"Choose a group first"}
            val mode=listOf("Move","Rotate","Scale","Uniform")[groupMode.selectedItemPosition]
            require(numericGroupMode==null || numericGroupMode==mode) {"Cancel the group draft before changing mode"}
            if(groupGesture==null){savedTransformOnly();groupGesture=newGroupGesture(mode);numericGroupMode=mode}
            val edits=groupGesture!!.edits(mode,groupAxis.selectedItemPosition,
                groupAmount.text.toString().toDoubleOrNull() ?: error("Enter group delta"))
            if(commit){session.applyGroup(edits);changed();refresh()}
            else {val layer=session.groupDraft(edits);hasDraft=true;undoButton.isEnabled=true;redoButton.isEnabled=false;live(layer)}
        }
        modelControls.addView(action("Preview group delta") {editGroup(false)})
        modelControls.addView(action("Apply group delta / एक Undo") {editGroup(true)})
        modelControls.addView(action("Cancel group draft") {cancelDraft();refresh()})

        modelControls.addView(Spinner(context).apply {
            adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf("Move","Rotate","Scale"))
            onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
                override fun onNothingSelected(parent: AdapterView<*>?) {}
                override fun onItemSelected(parent: AdapterView<*>?,view: View?,position: Int,id: Long) {handleMode=listOf("Move","Rotate","Scale")[position]}
            }
        })
        modelControls.addView(LinearLayout(context).apply {
            addView(snap,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(snapPreset,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        modelControls.addView(TextView(context).apply {text="Handles • World/Local axes और Origin/Centre/Custom pivot (tool settings)"})
        modelControls.addView(axisSpace);modelControls.addView(pivotMode)
        modelControls.addView(TextView(context).apply {text="Custom pivot • world metres"})
        modelControls.addView(LinearLayout(context).apply {
            pivotFields.forEachIndexed {i,field->
                addView(LinearLayout(context).apply {
                    orientation=VERTICAL
                    addView(TextView(context).apply {text=listOf("X","Y ↑","Z")[i]})
                    addView(field)
                },LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            }
        })
        modelControls.addView(action("Update handles / pivot दिखाएँ") {spatialFrame();selection(session.selected)})
        modelControls.addView(action("Save axes/pivot / project में रखें") {
            require(!hasDraft) {"Apply/cancel draft first"}
            session.saveEditorTools(listOf("World","Local")[axisSpace.selectedItemPosition],listOf("Origin","Centre","Custom")[pivotMode.selectedItemPosition],customPivot())
            refresh()
        })
        val spatialListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(parent: AdapterView<*>?) {}
            override fun onItemSelected(parent: AdapterView<*>?,view: View?,position: Int,id: Long) {selection(if(handlesEnabled())session.selected else -1)}
        }
        axisSpace.onItemSelectedListener=spatialListener;pivotMode.onItemSelectedListener=spatialListener
        listOf("Position • मूल जगह से दूरी (m)","Rotation • घुमाव (degrees)","Scale • आकार (1 = मूल)").forEachIndexed { row,label ->
            fields(modelControls,label,values.slice(row*3..row*3+2))
        }
        modelControls.addView(action("बदलाव लगाएँ / Apply transform") {
            require(!groupActive()) {"Use Apply group delta for the group, or turn Multi-select off for individual fields"}
            val parsed=values.map { it.text.toString().trim().toDoubleOrNull() ?: error("Enter finite X, Y and Z numbers") }
            session.apply(parsed.subList(0,3),parsed.subList(3,6),parsed.subList(6,9))
            changed();refresh()
        })
        modelControls.addView(LinearLayout(context).apply {
            visibilityButton=action("Hide") { session.toggleVisibility();changed();refresh() }
            addView(visibilityButton,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Duplicate model / model नकल") { session.duplicate();changed();refresh();Toast.makeText(context,"Copy उसी जगह बनी है। Position से खिसकाएँ।",Toast.LENGTH_LONG).show() },LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        modelControls.addView(TextView(context).apply {text="Saved transform offsets • पहले Apply करें। Paste/Reset के लिए हिस्सा चुनें; ये world placement नहीं, editor offsets हैं।"})
        modelControls.addView(clipboardStatus)
        modelControls.addView(action("Copy saved transform / values लें") {
            savedTransformOnly();session.copySelectedTransform();refreshClipboard()
        })
        modelControls.addView(transformPart)
        modelControls.addView(LinearLayout(context).apply {
            pasteTransformButton=action("Paste transform / values लगाएँ") {transformAction(false)}
            addView(pasteTransformButton,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Reset selected part / मूल values") {transformAction(true)},LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        modelControls.addView(action("Cancel draft / fields लौटाएँ") {cancelDraft();refresh()})
        cameraControls.addView(cameraStatus)
        modelControls.addView(action("Remove selected copy / नकल हटाएँ") {
            require(session.selectedNode<0 && session.selected>=session.sources.size) {"Whole-model editor copy चुनें। Original model के लिए Hide इस्तेमाल करें।"}
            confirm("Selected copy हटाएँ?","इस editor copy और उसके node edits हटेंगे। Source GLB सुरक्षित रहेगा। उस copy पर Follow हो तो stored base camera लौटेगा। Undo से copy वापस ला सकते हैं।") {
                session.removeSelectedCopy();nodeSignature="";changed();refresh()
            }
        })
        modelControls.addView(TextView(context).apply {text="Physics-aware editing • configured bodies/colliders"})
        modelControls.addView(physicsMode)
        modelControls.addView(action("Apply physics mode") {
            require(!hasDraft) {"Apply or cancel the transform draft first"}
            session.setPhysicsLinked(physicsMode.isChecked);changed();refresh()
        })
        modelControls.addView(physicsStatus)
        modelControls.addView(action("Link physics item to selected model") {choosePhysics(false)})
        modelControls.addView(action("Restore source physics binding") {choosePhysics(true)})
        modelControls.addView(TextView(context).apply {text="Source binding includes its editor copies; copy binding targets one copy. Body keeps its configured node. Sphere/capsule/AABB proxies enclose nonuniform resize. World gravity/floor/velocity stay unchanged unless opted in. Save Copy preserves links; Undo/Redo restores them."})
        cameraControls.addView(action("Use current view / मौजूदा camera लें") {
            lens=SceneEditorSession.Camera.fromJson(snapshot.getJSONObject("camera"));fillCamera(lens)
        })
        cameraControls.addView(TextView(context).apply {text="Slider या preview gesture से camera live बदलेगा। 1 finger = Orbit, 2 fingers = Pan, pinch = Zoom. Save के लिए Apply fixed camera या Timeline key दबाएँ।"})
        cameraControls.addView(action("Ease camera moves • keep cuts") {
            require(!hasDraft) {"Apply or cancel the draft first"}
            require(session.hasCameraTrack) {"Create camera keys in Timeline first"}
            session.editExtra {doc->
                val rows=doc.getJSONArray("camera_track")
                for(i in 0 until rows.length()) {
                    val key=rows.getJSONObject(i)
                    if(!key.optBoolean("cut") && key.optString("easing")!="cut") {
                        key.put("easing","smooth");key.remove("curve")
                    }
                }
            }
            changed();refresh()
        })
        fields(cameraControls,"Camera position (world metres)",cameraValues.slice(0..2))
        fields(cameraControls,"Look-at target (world metres)",cameraValues.slice(3..5))
        fields(cameraControls,"Vertical FOV (degrees)",listOf(cameraValues[6]),false)
        fields(cameraControls,"Ortho height (m), 0 = perspective",listOf(cameraValues[7]),false)
        cameraControls.addView(TextView(context).apply {
            text="Use current view captures preview framing. Apply fixes this shot for the entire video; camera keys are edited in Timeline."
        })
        cameraControls.addView(TextView(context).apply {text="Composition • Objects की selection इस्तेमाल होगी (whole model = पहला catalog mesh)। Preview load होने दें। ये actions live draft हैं; Apply या Timeline key से save करें।"})
        cameraControls.addView(action("Aim at selected mesh / उसकी ओर देखें") {
            val target=compositionTarget();composeCamera {CameraComposition.aim(it,target)}
        })
        cameraControls.addView(action("Recenter on selected mesh / view खिसकाएँ") {
            val target=compositionTarget();composeCamera {CameraComposition.recenter(it,target)}
        })
        val rollDelta=numberField("Roll delta (degrees, −180 to 180)").apply {setText("5.0")}
        cameraControls.addView(TextView(context).apply {text="Roll delta • degrees (−180…180), + camera-up को screen-right की ओर घुमाता है"})
        cameraControls.addView(rollDelta)
        cameraControls.addView(action("Roll draft by degrees / झुकाएँ") {
            val degrees=rollDelta.text.toString().toDoubleOrNull() ?: error("Enter roll degrees")
            composeCamera {CameraComposition.roll(it,degrees)}
        })
        cameraControls.addView(LinearLayout(context).apply {
            addView(action("Roll −5°") {composeCamera {CameraComposition.roll(it,-5.0)}},LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Roll +5°") {composeCamera {CameraComposition.roll(it,5.0)}},LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        cameraControls.addView(action("Level horizon / सीधा करें") {composeCamera {CameraComposition.level(it)}})
        cameraControls.addView(action("Cancel camera preview / preview लौटाएँ") {
            cancelDraft();refresh()
            Toast.makeText(context,"Preview reload होने दें, फिर Use current view से camera fields भरें।",Toast.LENGTH_LONG).show()
        })
        cameraControls.addView(action("Apply fixed camera") {
            val camera=readCamera().also {it.validate()}
            val apply={session.applyCamera(camera);changed();refresh()}
            if(session.camera==null || session.hasCameraTrack)confirm("पूरे वीडियो का camera बदलें?",
                "इससे camera track की जगह पूरे वीडियो में एक fixed shot लगेगा। पहले Use current view से preview वाला camera लें। Restore authored camera से वापस जा सकते हैं।",apply)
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
        timeline=EditorTimelinePanel(context,session,duration,fps,now,seek,play,{snapshot},{readCamera()},{c ->lens=c;fillCamera(c)}) {changed();refresh()}
        timelineControls.addView(timeline)
        fun studioPanel(bones: Boolean)=StudioPanel(context,session,bones,duration,now,{snapshot},
            dirty={hasDraft=true;undoButton.isEnabled=true;redoButton.isEnabled=false},
            preview=live,commit={changed();refresh()},cancel={cancelDraft();refresh()}).apply {visibility=View.GONE}
        materialPanel=studioPanel(false);bonePanel=studioPanel(true)
        body.addView(materialPanel);body.addView(bonePanel)
        lightingPanel=LightingEditorPanel(context,session,duration,now,{snapshot},
            preview={value->if(lightingMode){val layer=session.lightingDraft(value);hasDraft=true;undoButton.isEnabled=true;redoButton.isEnabled=false;live(layer)}},
            apply={value->session.applyLighting(value);changed();refresh()},
            restore={cancelDraft();session.restoreLighting();changed();refresh()},
            cancel={cancelDraft();refresh()},
            dirty={if(lightingMode){hasDraft=true;undoButton.isEnabled=true;redoButton.isEnabled=false}})
        lightingControls.addView(lightingPanel)
        vfxPanel=VfxEmitterPanel(context,session,duration,now,{snapshot},
            preview={value,ambient->if(vfxMode){val layer=session.vfxDraft(value,ambient);hasDraft=true;undoButton.isEnabled=true;redoButton.isEnabled=false;live(layer)}},
            apply={value,ambient->session.setVfxEmitter(value,ambient);changed();refresh()},
            changed={changed();refresh()},cancel={cancelDraft();refresh()},
            dirty={if(vfxMode){hasDraft=true;undoButton.isEnabled=true;redoButton.isEnabled=false}},
            playing=isPlaying,playDraft=playDraft)
        vfxControls.addView(vfxPanel)
        body.addView(modelControls);body.addView(cameraControls);body.addView(timelineControls);body.addView(lightingControls);body.addView(vfxControls)
        val time=EditText(context).apply {
            inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL
            setSingleLine(true);setText(previewSeconds.toString())
            contentDescription="Preview time in seconds"
        }
        body.addView(TextView(context).apply {text="इस second पर देखें / Preview time"})
        body.addView(LinearLayout(context).apply {
            addView(time,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Go") {val seconds=time.text.toString().toDoubleOrNull() ?: error("Enter preview seconds");cancelDraft();refresh();seek(seconds)})
        })
        body.addView(LinearLayout(context).apply {
            undoButton=action("Undo") { if(hasDraft){cancelDraft();refresh()}else{session.undo();changed();refresh()} }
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
            addView(action("नई copy सहेजें / Save Copy") {
                require(!hasDraft) {"Live draft है। पहले Apply से save करें या Undo/Discard करें।"};save()
            },LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("बंद करें / Done") {
                if(!hasDraft)done() else AlertDialog.Builder(context).setTitle("बिना save किए बंद करें?")
                    .setMessage("Live draft छोड़ दिया जाएगा। बदलाव रखने के लिए वापस जाकर Apply करें।")
                    .setNegativeButton("वापस",null).setPositiveButton("Draft छोड़कर बंद करें") {_,_ ->done()}.show()
            },LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        objects.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(parent: AdapterView<*>?) {}
            override fun onItemSelected(parent: AdapterView<*>?,view: View?,position: Int,id: Long) {
                if(!updating && position!=session.selected) {cancelDraft();hasDraft=false;session.selected=position;session.selectedNode=-1;nodeSignature="";updateScene(snapshot);showEntry()}
            }
        }
        nodes.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(parent: AdapterView<*>?) {}
            override fun onItemSelected(parent: AdapterView<*>?,view: View?,position: Int,id: Long) {
                if(!updatingNodes && position>=0) {
                    val row=nodeRows.getOrNull(position-1)
                    val next=row?.getInt("node") ?: -1
                    if(next!=session.selectedNode){cancelDraft();hasDraft=false;session.selectedNode=next;session.selectedNodeName=row?.optString("name") ?: "";showEntry()}
                }
            }
        }
        refresh()
    }
    fun refresh() {
        hasDraft=false;groupGesture=null;numericGroupMode=null
        studio?.refresh()
        if(::lightingPanel.isInitialized)lightingPanel.refresh()
        if(::vfxPanel.isInitialized)vfxPanel.refresh()
        loadTools();updateGroupStatus()
        updating=true
        objects.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,session.entries.indices.map {session.label(it)})
        objects.setSelection(session.selected)
        updating=false
        showEntry()
        refreshClipboard();refreshPhysics(true)
        val camera=session.camera ?: snapshot.optJSONObject("camera")?.let {runCatching {SceneEditorSession.Camera.fromJson(it)}.getOrNull()} ?: SceneEditorSession.Camera()
        lens=camera;fillCamera(camera);timeline.refresh()
        cameraStatus.text=if(session.hasCameraTrack) "Editor camera track चालू" else if(session.camera==null) "Project camera • Use current view से fields भरें" else "Fixed camera • पूरे video में"
    }
    private fun refreshClipboard() {
        clipboardStatus.text=session.transformClipboardSource?.let {"Copied saved values: $it"}
            ?: "Transform clipboard खाली है। Copy saved transform से शुरू करें।"
        pasteTransformButton.isEnabled=session.canPasteTransform
    }
    private fun showEntry() {
        val e=session.selectedEntry
        details.text=session.sources[e.sourceIndex].path+if(session.selectedNode<0) "\nWhole model • tap preview or choose a static mesh below" else "\nNode ${session.selectedNode}: ${session.selectedNodeName} • world-axis offsets"
        filling=true
        (e.position+e.rotation+e.scale).forEachIndexed { i,n -> values[i].setText(n.toString()) }
        filling=false
        visibilityButton.text=if(e.visible) "छिपाएँ / Hide" else "दिखाएँ / Show"
        undoButton.isEnabled=session.canUndo;redoButton.isEnabled=session.canRedo
        selection(if(!handlesEnabled())-1 else session.selected)
    }
    private fun fillCamera(camera: SceneEditorSession.Camera) {
        filling=true
        (camera.position+camera.target+listOf(camera.fovDeg,camera.orthoHeight)).forEachIndexed {i,n -> cameraValues[i].setText(n.toString())}
        filling=false
    }
    private fun previewDraft() {
        if(filling)return
        runCatching {
            val layer=if(cameraMode)session.draft(camera=readCamera()) else {
                val v=handleStart();session.draft(v.subList(0,3),v.subList(3,6),v.subList(6,9))
            }
            hasDraft=true;undoButton.isEnabled=true;redoButton.isEnabled=false;live(layer)
        }
    }
    fun updateScene(data: JSONObject) {
        snapshot=data
        studio?.refresh(false)
        if(::lightingPanel.isInitialized)lightingPanel.updateSnapshot()
        if(::vfxPanel.isInitialized)vfxPanel.updateSnapshot()
        refreshPhysics()
        if(!seededCamera && data.optJSONObject("camera")!=null) {
            seededCamera=true
            if(session.camera==null && !session.hasCameraTrack)runCatching {lens=SceneEditorSession.Camera.fromJson(data.getJSONObject("camera"));fillCamera(lens)}
        }
        val array=data.optJSONArray("nodes") ?: JSONArray()
        val rows=(0 until array.length()).map {array.getJSONObject(it)}.filter {it.getInt("model")==session.selected && it.optBoolean("editable",true)}.toMutableList()
        // GPU ID hits can be outside the bounded CPU catalog. Keep the exact identity
        // in the list so its asynchronous selection callback does not reset to model mode.
        if(session.selectedNode>=0 && rows.none {it.getInt("node")==session.selectedNode})
            rows.add(JSONObject().put("model",session.selected).put("node",session.selectedNode).put("name",session.selectedNodeName).put("editable",true).put("catalog_missing",true))
        val signature=rows.joinToString {"${it.getInt("node")}:${it.optString("name")}:${it.optBoolean("catalog_missing")}"}
        if(signature!=nodeSignature) {
            nodeSignature=signature;nodeRows=rows;updatingNodes=true
            nodes.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf("Whole model / पूरा model")+rows.map {"${it.getInt("node")}. ${it.optString("name").ifBlank {"Unnamed mesh"}}${if(it.optBoolean("catalog_missing")) " (outside preview catalog)" else ""}"})
            nodes.setSelection((rows.indexOfFirst {it.getInt("node")==session.selectedNode}+1).coerceAtLeast(0));updatingNodes=false
        }
        if(::timeline.isInitialized){timeline.updateTime()}
    }
    fun pick(row: JSONObject) {
        cancelDraft();session.selected=row.getInt("model")
        session.selectedNode=if(row.optBoolean("editable",true))row.getInt("node") else -1
        session.selectedNodeName=row.optString("name")
        if(multiSelect.isChecked) {
            val target=session.target()
            if(target in session.groupSelection)session.groupSelection.remove(target)
            else if(session.groupSelection.size<128)session.groupSelection.add(target)
        }
        nodeSignature="";refresh();updateScene(snapshot)
    }
    fun hasControlDraft()=hasDraft
    fun handlesEnabled()=studio==null && !cameraMode && !timelineMode && !lightingMode && !vfxMode
    fun previewMode()=when {
        cameraMode->"Camera"
        lightingMode->"Lighting"
        studio!=null && studio===bonePanel->"Bones"
        timelineMode || vfxMode || studio!=null->"Disabled"
        else->handleMode
    }
    fun moveLight(index: Int,position: List<Double>) {if(lightingMode)lightingPanel.moveLight(index,position)}
    fun cameraGestureStart()=readCamera()
    fun cameraGesture(camera: SceneEditorSession.Camera,finished: Boolean) {
        perform {
            lens=camera;fillCamera(camera);previewDraft()
            if(finished)Toast.makeText(context,"Camera draft तैयार है—Apply fixed camera या Add/Update key दबाएँ।",Toast.LENGTH_SHORT).show()
        }
    }
    fun handleSpatialStart(): List<Double> {
        savedTransformOnly()
        groupGesture=if(groupActive())newGroupGesture()else null
        return groupGesture?.primaryValues ?: handleStart()
    }
    fun handleStart(): List<Double> = values.map {it.text.toString().toDoubleOrNull() ?: error("Enter valid transform")}
    fun handleDrag(v: List<Double>,commit: Boolean,axis: Int,amount: Double) {
        groupGesture?.let {gesture->
            val edits=gesture.edits(handleMode,axis,amount)
            if(commit){session.applyGroup(edits);changed();refresh()}
            else {val layer=session.groupDraft(edits);hasDraft=true;undoButton.isEnabled=true;redoButton.isEnabled=false;live(layer)}
            return
        }
        perform {
            val adjusted=v // Frozen spatial handle math already applies tool-delta snapping.
            filling=true;adjusted.forEachIndexed {i,n ->values[i].setText(n.toString())};filling=false
            if(commit){session.apply(adjusted.subList(0,3),adjusted.subList(3,6),adjusted.subList(6,9));changed();refresh()}
            else previewDraft()
        }
    }

}

