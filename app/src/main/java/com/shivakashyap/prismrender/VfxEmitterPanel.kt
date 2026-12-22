package com.shivakashyap.prismrender

import android.content.Context
import android.text.Editable
import android.text.InputType
import android.text.TextWatcher
import android.widget.*
import org.json.JSONArray
import org.json.JSONObject
import java.util.UUID

class VfxEmitterPanel(context: Context,private val session: SceneEditorSession,
    private val duration: Double,private val now: ()->Double,private val snapshot: ()->JSONObject,
    private val preview: (JSONObject,Int?)->Unit,private val apply: (JSONObject,Int?)->Unit,
    private val changed: ()->Unit,private val cancel: ()->Unit,private val dirty: ()->Unit,
    private val playing: ()->Boolean,private val playDraft: ()->Unit): LinearLayout(context) {
    private val status=TextView(context)
    private val feedback=TextView(context)
    private val picker=Spinner(context)
    private val type=Spinner(context).apply {adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,VfxEditor.types)}
    private val name=EditText(context).apply {hint="Emitter name • 120 UTF-8 bytes";contentDescription=hint;setSingleLine(true)}
    private val enabled=CheckBox(context).apply {text="Emitter enabled (Count 0 also emits nothing)"}
    private val auto=CheckBox(context).apply {text="Auto preview valid changes (pauses preview transport)"}
    private val pos=vectorFields("Position XYZ • world metres",3)
    private val emitterVelocity=vectorFields("Emitter movement velocity XYZ • m/s",3)
    private val velocity=vectorFields("Particle initial velocity XYZ • m/s",3)
    private val color=vectorFields("Particle color RGBA • alpha 0–1",4)
    private val start=number("Emission start seconds")
    private val end=number("Emission end seconds")
    private val count=number("Particle budget • integer 0–640")
    private val spread=number("Random velocity spread • 0–10000")
    private val gravity=number("Gravity Y acceleration • -1000–1000")
    private val drag=number("Drag • 0–100")
    private val floor=number("Floor Y • world metres")
    private val size=number("Particle size • 0.001–1000")
    private val lifetime=number("Particle lifetime • 0.1–7200 seconds")
    private val ambient=number("Ambient forest pollen • integer 0–256")
    private var catalog=emptyList<JSONObject>()
    private var key: String?=null
    private var removed=false
    private var filling=false
    private var emitterDirty=false
    private var ambientDirty=false
    private var seeded=false
    private var shownType=-1
    private val pending=Runnable {runCatching {sendPreview()}.onFailure {feedback.text=it.message}}
    private val emitterFields get()=pos+emitterVelocity+velocity+color+listOf(start,end,count,spread,gravity,drag,floor,size,lifetime)
    private fun number(label: String)=EditText(context).apply {hint=label;contentDescription=label;setSingleLine(true);inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or InputType.TYPE_NUMBER_FLAG_SIGNED}
    private fun vectorFields(label: String,count: Int)=(0 until count).map {number("$label ${listOf("X/R","Y/G","Z/B","A")[it]}")}
    private fun label(text: String){addView(TextView(context).apply {this.text=text})}
    private fun row(vararg views: android.view.View){addView(LinearLayout(context).apply {views.forEach {addView(it,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))}})}
    private fun vector(label: String,fields: List<EditText>){label(label);row(*fields.toTypedArray())}
    private fun action(label: String,block: ()->Unit)=Button(context).apply {text=label;setOnClickListener {try{block()}catch(e: Exception){feedback.text=e.message;Toast.makeText(context,e.message ?: "VFX error",Toast.LENGTH_LONG).show()}}}
    private fun requireReady(){require(snapshot().optJSONObject("vfx")!=null) {"Wait for the editor preview"}}
    private fun clean(){require(!emitterDirty && !ambientDirty) {"Apply or cancel the current VFX draft first"}}
    private fun num(field: EditText)=field.text.toString().toDoubleOrNull()?.also {require(it.isFinite())} ?: error("Enter finite VFX values")
    private fun ambientValue(): Int {val n=num(ambient);require(n in 0.0..256.0 && n==n.toInt().toDouble()) {"Ambient pollen must be integer 0–256"};return n.toInt()}
    private fun read(): JSONObject {
        requireReady();require(!removed) {"Restore the removed source emitter before editing"}
        val identity=key ?: error("Choose an emitter or create a preset")
        fun arr(fields: List<EditText>)=JSONArray(fields.map {num(it)})
        val kind=VfxEditor.types.getOrNull(type.selectedItemPosition) ?: error("Choose a supported emitter type")
        val a=num(start);val b=num(end);require(a>=0 && b>a && b<=duration) {"Emission window must fit project duration"}
        val value=JSONObject().put("key",identity).put("name",name.text.toString()).put("type",kind).put("enabled",enabled.isChecked)
            .put("position",arr(pos)).put("emitter_velocity",arr(emitterVelocity)).put("velocity",arr(velocity)).put("color",arr(color))
            .put("start_time",a).put("end_time",b).put("count",num(count)).put("spread",num(spread)).put("gravity",num(gravity))
            .put("drag",num(drag)).put("floor_y",num(floor)).put("size",num(size)).put("lifetime",num(lifetime))
        VfxEditor.validate(JSONObject().put("vfx",JSONObject().put("emitters",JSONArray().put(value))))
        return value
    }
    private fun sendPreview(){cancelPending();preview(read(),if(ambientDirty)ambientValue() else null);feedback.text="Live VFX draft • Apply emitter to save"}
    private fun edited(isAmbient: Boolean=false) {
        if(filling)return
        if(isAmbient)ambientDirty=true else emitterDirty=true
        dirty();cancelPending();if(auto.isChecked && key!=null && !removed)postDelayed(pending,250)
    }
    fun cancelPending(){removeCallbacks(pending)}
    override fun onDetachedFromWindow(){cancelPending();super.onDetachedFromWindow()}
    private fun fill(value: JSONObject?,isRemoved: Boolean=false) {
        cancelPending();filling=true;key=value?.getString("key");removed=isRemoved
        val e=value ?: VfxEditor.preset("dust",0.0,duration)
        name.setText(e.optString("name",e.getString("type")));shownType=VfxEditor.types.indexOf(e.getString("type"));type.setSelection(shownType)
        enabled.isChecked=e.getBoolean("enabled")
        for((fields,field) in listOf(pos to "position",emitterVelocity to "emitter_velocity",velocity to "velocity",color to "color"))fields.forEachIndexed {i,f->f.setText(e.getJSONArray(field).getDouble(i).toString())}
        for((f,field) in listOf(start to "start_time",end to "end_time",count to "count",spread to "spread",gravity to "gravity",drag to "drag",floor to "floor_y",size to "size",lifetime to "lifetime"))f.setText(e.getDouble(field).toString())
        val canEdit=value!=null && !removed
        emitterFields.forEach {it.isEnabled=canEdit};name.isEnabled=canEdit;type.isEnabled=canEdit;enabled.isEnabled=canEdit
        emitterDirty=false;filling=false;feedback.text=if(removed)"Source emitter removed • Restore authored emitter to bring it back" else ""
    }
    private fun chosen(): JSONObject {require(picker.selectedItemPosition in catalog.indices) {"Choose a saved emitter"};return catalog[picker.selectedItemPosition]}
    private fun mutate(block: ()->Unit){clean();cancelPending();block();changed();refresh()}
    init {
        orientation=VERTICAL
        label("VFX Emitter Editor • world-space point particles. Smoke / dust / sparks / embers / pollen; no volumetric fire/smoke or automatic model attachment.")
        addView(status);addView(feedback);addView(picker)
        label("Create preset draft → edit fields → Preview / Play → Apply emitter → Save Copy")
        VfxEditor.types.chunked(3).forEach {types->row(*types.map {kind->action("New $kind") {clean();requireReady();fill(VfxEditor.preset(kind,now(),duration));picker.setSelection(-1);edited()}}.toTypedArray())}
        addView(name);addView(type);addView(enabled)
        vector("Emitter position XYZ",pos);vector("Moving emitter velocity XYZ • straight world path",emitterVelocity)
        addView(action("Position = selected mesh centre (one-time)") {
            require(key!=null && !removed);val nodes=snapshot().optJSONArray("nodes") ?: error("Load the selection in preview")
            val target=(0 until nodes.length()).map {nodes.getJSONObject(it)}.firstOrNull {it.optBoolean("active") && it.getInt("model")==session.selected && (session.selectedNode<0 || it.getInt("node")==session.selectedNode)} ?: error("Selected mesh is not loaded")
            fillPosition(target.getJSONArray("center"))
        })
        vector("Initial particle velocity XYZ",velocity);vector("Linear/HDR RGB + alpha",color)
        row(start,end);row(count,spread);row(size,lifetime);row(gravity,drag,floor)
        label("Count is a total deterministic particle budget across the emission window, not particles/second. End stops births; surviving particles can fade until End + Lifetime. Disabled hides the entire effect.")
        addView(auto)
        row(action("Preview here") {sendPreview()},action("▶ / Pause VFX preview") {if(playing())playDraft()else{sendPreview();playDraft()}})
        row(action("Apply emitter") {val value=read();cancelPending();apply(value,if(ambientDirty)ambientValue() else null)},action("Cancel VFX draft") {cancelPending();cancel()})
        row(action("Duplicate selected saved emitter") {
            clean();requireReady();val selected=chosen();require(!selected.optBoolean("removed")) {"Restore source emitter first"}
            val value=JSONObject(selected.getJSONObject("settings").toString());value.remove("use_authored_timing")
            val identity="copy:"+UUID.randomUUID().toString()
            var copyName=value.optString("name",value.getString("type"));while(copyName.toByteArray(Charsets.UTF_8).size>115)copyName=copyName.dropLast(1)
            value.put("key",identity).put("name",copyName+" copy")
            session.setVfxEmitter(value);key=identity;changed();refresh()
        },action("Remove selected emitter") {mutate {session.removeVfxEmitter(chosen().getString("key"))}})
        addView(action("Restore selected authored emitter") {mutate {session.restoreVfxEmitter(chosen().getString("key"))}})
        label("Ambient forest pollen is independent of emitter presets. Set it to zero when inspecting a clean VFX scene.")
        addView(ambient)
        row(action("Apply ambient pollen") {require(!emitterDirty) {"Apply or cancel emitter fields first"};requireReady();session.setAmbientVfx(ambientValue());changed();refresh()},action("Restore authored ambient pollen") {require(!emitterDirty) {"Apply or cancel emitter fields first"};session.setAmbientVfx(null);changed();refresh()})
        addView(action("Restore ALL authored VFX") {mutate {session.restoreAllVfx()}})
        label("Apply is one shared Undo step, including a changed ambient count. Source removal keeps a disabled editor tombstone; source JSON/files stay intact. Copies use stable IDs/seeds. Seek with saved state, then Preview again to inspect another time. Camera/lighting/model/physics edits remain separate.")
        val watcher=object: TextWatcher {
            override fun beforeTextChanged(s: CharSequence?,start: Int,count: Int,after: Int) {}
            override fun onTextChanged(s: CharSequence?,start: Int,before: Int,count: Int){edited()}
            override fun afterTextChanged(s: Editable?) {}
        }
        (emitterFields+name).forEach {it.addTextChangedListener(watcher)}
        ambient.addTextChangedListener(object: TextWatcher {
            override fun beforeTextChanged(s: CharSequence?,start: Int,count: Int,after: Int) {}
            override fun onTextChanged(s: CharSequence?,start: Int,before: Int,count: Int){edited(true)}
            override fun afterTextChanged(s: Editable?) {}
        })
        enabled.setOnCheckedChangeListener {_,_->edited()}
        type.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(p: AdapterView<*>?) {}
            override fun onItemSelected(p: AdapterView<*>?,v: android.view.View?,i: Int,id: Long){if(!filling && i!=shownType){shownType=i;edited()}}
        }
        picker.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(p: AdapterView<*>?) {}
            override fun onItemSelected(p: AdapterView<*>?,v: android.view.View?,i: Int,id: Long) {
                if(filling || i !in catalog.indices || catalog[i].getString("key")==key)return
                if(emitterDirty || ambientDirty){feedback.text="Apply or cancel this VFX draft before changing emitter";filling=true;picker.setSelection(catalog.indexOfFirst {it.getString("key")==key});filling=false;return}
                fill(catalog[i].getJSONObject("settings"),catalog[i].optBoolean("removed"))
            }
        }
        auto.setOnCheckedChangeListener {_,value->cancelPending();if(value && (emitterDirty || ambientDirty))edited()}
        refresh()
    }
    private fun fillPosition(value: JSONArray){require(value.length()==3);pos.forEachIndexed {i,f->f.setText(value.getDouble(i).toString())}}
    fun refresh() {
        cancelPending();val state=snapshot().optJSONObject("vfx");catalog=session.vfxCatalog(snapshot());filling=true
        val index=catalog.indexOfFirst {it.getString("key")==key}.let {if(it>=0)it else if(catalog.isEmpty())-1 else 0}
        picker.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,catalog.map {val e=it.getJSONObject("settings");"${e.optString("name",e.getString("type"))} • ${it.getString("key")}${if(it.optBoolean("removed"))" (removed)" else ""}"})
        picker.setSelection(index)
        if(index>=0)fill(catalog[index].getJSONObject("settings"),catalog[index].optBoolean("removed"))else fill(null)
        filling=true;ambient.setText((session.extra.optJSONObject("vfx")?.takeIf {it.has("ambient_pollen")}?.getInt("ambient_pollen") ?: state?.optInt("authored_ambient_pollen") ?: 0).toString());ambientDirty=false;filling=false
        seeded=state!=null;updateSnapshot()
    }
    fun updateSnapshot() {
        val state=snapshot().optJSONObject("vfx")
        if(!seeded && state!=null){refresh();return}
        status.text=if(state==null)"Waiting for VFX snapshot" else "${catalog.count {!it.optBoolean("removed")}} saved emitters • ${"%.3f".format(now())}s • form: ${key ?: "new preset required"}"+
            if(state.optBoolean("catalog_truncated"))"\nSource catalog limited to 768 entries; created emitters still listed" else ""
    }
}
