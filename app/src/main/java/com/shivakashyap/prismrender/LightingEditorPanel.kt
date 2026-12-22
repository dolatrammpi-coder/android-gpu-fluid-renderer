package com.shivakashyap.prismrender

import android.content.Context
import android.text.Editable
import android.text.InputType
import android.text.TextWatcher
import android.widget.*
import org.json.JSONArray
import org.json.JSONObject

/** Detached light form; Preview is nonpersistent, Apply commits one shared history entry. */
class LightingEditorPanel(context: Context,private val session: SceneEditorSession,
    duration: Double,now: ()->Double,private val snapshot: ()->JSONObject,private val preview: (JSONObject)->Unit,
    private val apply: (JSONObject)->Unit,private val restore: ()->Unit,
    private val cancel: ()->Unit,private val dirty: ()->Unit): LinearLayout(context) {
    private val status=TextView(context)
    private val feedback=TextView(context)
    private val auto=CheckBox(context).apply {text="Auto preview after valid field edits";isChecked=true}
    private val shadow=CheckBox(context).apply {text="Sun shadows enabled"}
    private val sunDirection=fields("Sun direction X/Y/Z")
    private val sunColor=fields("Sun RGB • linear, 0–1000000")
    private val power=number("Sun intensity • 0–1000000")
    private val exposure=number("Exposure • 0.001–1000000")
    private val softness=number("PCF softness • 0 hard, 1 default, max 8")
    private val bias=number("Minimum shadow bias • 0–0.05")
    private val slope=number("Slope shadow bias • 0–0.05")
    private val lamps=Spinner(context)
    private val type=Spinner(context).apply {adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf("point","spot"))}
    private val position=fields("Local light position XYZ • world metres")
    private val direction=fields("Spot direction XYZ • light toward scene")
    private val color=fields("Local light RGB • linear")
    private val intensity=number("Local light intensity")
    private val range=number("Local light range • metres, >0")
    private val cone=number("Spot half angle • 1–89 degrees")
    private val extent=number("Shadow half extent 1–10000 m")
    private var sunTrack=JSONObject()
    private var lampTrack=JSONObject()
    private var environment=""
    private val environmentLabel=TextView(context)
    private val linkLabel=TextView(context)
    private val sunKeys: KeyControls
    private val lampKeys: KeyControls
    private var buffer=JSONArray()
    private var selectedLamp=-1
    private var shownType=0
    private var filling=false
    private var seeded=false
    private val pending=Runnable {runCatching {requireReady();preview(read());feedback.text="Live preview • Apply to save"}.onFailure {feedback.text=it.message}}
    private fun number(label: String)=EditText(context).apply {hint=label;contentDescription=label;setSingleLine(true);inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or InputType.TYPE_NUMBER_FLAG_SIGNED}
    private fun fields(label: String)=(0..2).map {number("$label ${listOf("X/R","Y/G","Z/B")[it]}")}
    private fun row(vararg views: android.view.View){addView(LinearLayout(context).apply {views.forEach {addView(it,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))}})}
    private fun label(text: String){addView(TextView(context).apply {this.text=text})}
    private fun vector(label: String,values: List<EditText>){label(label);row(*values.toTypedArray())}
    private fun action(label: String,block: ()->Unit)=Button(context).apply {text=label;setOnClickListener {try {block()}catch(e: Exception){feedback.text=e.message;Toast.makeText(context,e.message ?: "Lighting error",Toast.LENGTH_LONG).show()}}}
    private fun num(field: EditText)=field.text.toString().toDoubleOrNull()?.also {require(it.isFinite())} ?: error("Enter finite lighting values")
    private fun array(fields: List<EditText>)=JSONArray(fields.map {num(it)})
    private fun fillVector(fields: List<EditText>,array: JSONArray){fields.forEachIndexed {i,f->f.setText(array.getDouble(i).toString())}}
    private fun requireReady(){require(snapshot().optJSONObject("lighting")!=null) {"Wait for the editor preview to load"}}
    private fun source(): JSONObject=snapshot().optJSONObject("lighting")?.optJSONObject("authored") ?: error("Wait for authored lighting snapshot")
    private fun lamp(): JSONObject = JSONObject(lampTrack.toString()).apply {remove("time")}.put("type",listOf("point","spot")[type.selectedItemPosition.coerceAtLeast(0)])
        .put("position",array(position)).put("direction",array(direction)).put("color",array(color))
        .put("intensity",num(intensity)).put("range",num(range)).put("cone_degrees",num(cone))
    private fun read(): JSONObject {
        val lights=JSONArray(buffer.toString());if(selectedLamp in 0 until lights.length())lights.put(selectedLamp,lamp())
        return JSONObject(sunTrack.toString()).put("shadow_extent",num(extent)).apply {
            if(environment.isNotEmpty())put("environment",environment)
        }.put("sun_direction",array(sunDirection)).put("sun_color",array(sunColor)).put("sun_intensity",num(power))
            .put("exposure",num(exposure)).put("shadows_enabled",shadow.isChecked).put("shadow_softness",num(softness))
            .put("shadow_bias",num(bias)).put("shadow_slope_bias",num(slope)).put("local_lights",lights).also {EditorLighting.validate(it)}
    }
    private fun edited(){if(filling)return;dirty();removeCallbacks(pending);if(auto.isChecked)postDelayed(pending,250)}
    fun cancelPending(){removeCallbacks(pending)}
    override fun onDetachedFromWindow(){cancelPending();super.onDetachedFromWindow()}
    private fun fillLamp(index: Int) {
        selectedLamp=index
        val light=if(index in 0 until buffer.length())buffer.getJSONObject(index) else defaultLamp("point")
        val old=filling;filling=true
        lampTrack=JSONObject()
        lampTrack.putRows("keys",light.studioRows("keys"))
        light.optJSONObject("attachment")?.let {lampTrack.put("attachment",it)}
        updateLink();lampKeys.refresh()
        shownType=if(light.optString("type")=="spot")1 else 0
        type.setSelection(shownType)
        fillVector(position,light.getJSONArray("position"));fillVector(direction,light.optJSONArray("direction") ?: JSONArray(listOf(0,-1,0)))
        fillVector(color,light.getJSONArray("color"));intensity.setText(light.getDouble("intensity").toString());range.setText(light.getDouble("range").toString());cone.setText(light.optDouble("cone_degrees",35.0).toString())
        filling=old;lampFieldsEnabled()
    }
    private fun lampFieldsEnabled() {
        val enabled=selectedLamp>=0
        (position+color+listOf(intensity,range)).forEach {it.isEnabled=enabled}
        (direction+listOf(cone)).forEach {it.isEnabled=enabled && type.selectedItemPosition==1}
        type.isEnabled=enabled;lamps.isEnabled=buffer.length()>0
    }
    private fun defaultLamp(type: String)=JSONObject().put("type",type).put("position",JSONArray(listOf(0,2,0)))
        .put("direction",JSONArray(listOf(0,-1,0))).put("color",JSONArray(listOf(1,1,1))).put("intensity",1).put("range",10).put("cone_degrees",35)
    private fun refreshLamps(index: Int) {
        val old=filling;filling=true
        lamps.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,(0 until buffer.length()).map {"${it+1}. ${buffer.getJSONObject(it).getString("type")}"})
        val next=if(buffer.length()>0)index.coerceIn(0,buffer.length()-1) else -1
        lamps.setSelection(next);fillLamp(next);filling=old
    }
    private fun fill(value: JSONObject) {
        cancelPending();filling=true
        sunTrack=JSONObject();sunTrack.putRows("keys",value.studioRows("keys"));sunKeys.refresh()
        extent.setText(value.optDouble("shadow_extent",18.0).toString())
        environment=value.optString("environment","");updateEnvironment()
        fillVector(sunDirection,value.getJSONArray("sun_direction"));fillVector(sunColor,value.getJSONArray("sun_color"))
        power.setText(value.getDouble("sun_intensity").toString());exposure.setText(value.getDouble("exposure").toString());shadow.isChecked=value.getBoolean("shadows_enabled")
        softness.setText(value.getDouble("shadow_softness").toString());bias.setText(value.getDouble("shadow_bias").toString());slope.setText(value.getDouble("shadow_slope_bias").toString())
        buffer=JSONArray(value.getJSONArray("local_lights").toString());refreshLamps(selectedLamp.coerceAtLeast(0));filling=false;feedback.text=""
    }
    private fun updateEnvironment() {
        environmentLabel.text=if(environment.isEmpty())"Environment • authored sky / IBL" else "Environment • $environment"
    }
    private fun updateLink() {
        val a=lampTrack.optJSONObject("attachment")
        linkLabel.text=if(a==null)"World XYZ • drag numbered lamp in preview" else
            "Local XYZ • ${a.optString("model_key")} / ${a.optString("name")}"
    }
    fun moveLight(index: Int,world: List<Double>) {
        try {
            require(index in 0 until buffer.length()) {"Wait for lamp preview"}
            if(index!=selectedLamp) {
                buffer=read().getJSONArray("local_lights")
                lamps.setSelection(index);fillLamp(index)
            }
            require(!lampTrack.has("attachment")) {"Edit linked lamps with the local XYZ fields"}
            require(!lampTrack.has("keys")) {"Edit XYZ and update the lamp key"}
            fillVector(position,JSONArray(world));cancelPending();preview(read())
        }catch(e: Exception){feedback.text=e.message}
    }
    private fun preset(warm: Boolean) {
        requireReady();val value=read().put("sun_direction",JSONArray(if(warm)listOf(-.8,.3,.4) else listOf(.52,.74,.42)))
            .put("sun_color",JSONArray(if(warm)listOf(1,.64,.35) else listOf(1,.96,.89))).put("sun_intensity",if(warm)2.5 else 3.4).put("exposure",1.05)
        fill(value);edited()
    }
    init {
        orientation=VERTICAL
        label("Project Lighting & Shadows • Sun direction points FROM surface TO sun; spot direction points FROM light INTO scene.")
        addView(status);addView(feedback);addView(auto)
        vector("Sun direction XYZ • nonzero",sunDirection);vector("Sun color RGB • linear/HDR",sunColor)
        row(power,exposure);addView(shadow);addView(softness);row(bias,slope)
        label("Sun shadow coverage • max half extent in metres, default 18. Raise for distant casters.")
        addView(extent);addView(environmentLabel)
        row(action("Project HDR / KTX"){
            val files=session.root.walkTopDown().filter {it.isFile && it.extension in setOf("hdr","HDR","ktx","KTX")}
                .map {it.relativeTo(session.root).invariantSeparatorsPath}.sorted().toList()
            require(files.isNotEmpty()) {"Include an HDR or KTX environment inside the project"}
            android.app.AlertDialog.Builder(context).setTitle("Environment • sky + IBL").setItems(files.toTypedArray()) {_,i->
                environment=files[i];updateEnvironment();edited()
            }.show()
        },action("Authored sky + IBL"){environment="";updateEnvironment();edited()})
        sunKeys=KeyControls(context,"Sun + exposure keys • keys override the static fields",duration,now,{sunTrack},{
            JSONObject().put("direction",array(sunDirection)).put("color",array(sunColor)).put("intensity",num(power)).put("exposure",num(exposure))
        },{k->
            fillVector(sunDirection,k.getJSONArray("direction"));fillVector(sunColor,k.getJSONArray("color"))
            power.setText(k.getDouble("intensity").toString());exposure.setText(k.getDouble("exposure").toString())
        },{edited()})
        addView(sunKeys)
        row(action("Daylight fields") {preset(false)},action("Warm sunset fields") {preset(true)})
        label("Point / Spot lights • max 4, world space. These lights do not have individual shadow maps.")
        addView(lamps);addView(type);vector("Position XYZ",position);vector("Spot direction XYZ",direction);vector("Color RGB",color);row(intensity,range,cone)
        addView(linkLabel)
        row(action("Link selected model / mesh"){
            require(selectedLamp>=0) {"Add a lamp first"}
            lampTrack.put("attachment",JSONObject().put("model_key",session.modelKey(session.selected))
                .put("node",session.selectedNode).put("name",session.selectedNodeName))
            updateLink();edited()
        },action("Detach • keep XYZ values"){lampTrack.remove("attachment");updateLink();edited()})
        lampKeys=KeyControls(context,"Lamp keys • position, color, intensity, range and spot direction / cone",duration,now,{lampTrack},{
            require(selectedLamp>=0) {"Add a lamp first"}
            lamp().apply {remove("keys");remove("attachment");remove("type")}
        },{k->
            fillVector(position,k.getJSONArray("position"));fillVector(color,k.getJSONArray("color"))
            k.optJSONArray("direction")?.let {fillVector(direction,it)}
            intensity.setText(k.getDouble("intensity").toString());range.setText(k.getDouble("range").toString())
            cone.setText(k.optDouble("cone_degrees",35.0).toString())
        },{edited()})
        addView(lampKeys)
        row(action("Add point light") {
            requireReady();if(selectedLamp>=0)buffer=read().getJSONArray("local_lights");require(buffer.length()<4) {"Four local lights maximum"}
            buffer.put(defaultLamp("point"));refreshLamps(buffer.length()-1);edited()
        },action("Add spot light") {
            requireReady();if(selectedLamp>=0)buffer=read().getJSONArray("local_lights");require(buffer.length()<4) {"Four local lights maximum"}
            buffer.put(defaultLamp("spot"));refreshLamps(buffer.length()-1);edited()
        })
        addView(action("Remove selected local light") {
            require(selectedLamp>=0) {"No selected local light"};val kept=JSONArray()
            for(i in 0 until buffer.length())if(i!=selectedLamp)kept.put(buffer.getJSONObject(i))
            buffer=kept;refreshLamps(selectedLamp);edited()
        })
        row(action("Preview lighting") {requireReady();cancelPending();preview(read());feedback.text="Live preview • Apply to save"},action("Apply lighting") {requireReady();cancelPending();apply(read())})
        row(action("Cancel lighting draft") {cancelPending();cancel()},action("Restore authored lighting") {requireReady();cancelPending();restore()})
        label("Apply saves one Undo step; Restore removes only lighting override. Save Copy preserves it. PCF softness is a 9-tap filter radius in shadow-map texels (0=hard); bias is normalized light-depth offset. Large softness can show sparse taps; excessive bias detaches shadows. Exposure is global post tone-map input. Sun shadows apply to the GLB map path, not separate point/spot maps or a new particle-fluid shadow solver.")
        val watcher=object: TextWatcher {
            override fun beforeTextChanged(s: CharSequence?,start: Int,count: Int,after: Int) {}
            override fun onTextChanged(s: CharSequence?,start: Int,before: Int,count: Int){edited()}
            override fun afterTextChanged(s: Editable?) {}
        }
        (sunDirection+sunColor+listOf(power,exposure,softness,bias,slope,extent)+position+direction+color+listOf(intensity,range,cone)).forEach {it.addTextChangedListener(watcher)}
        shadow.setOnCheckedChangeListener {_,_->edited()}
        type.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(p: AdapterView<*>?) {}
            override fun onItemSelected(p: AdapterView<*>?,v: android.view.View?,i: Int,id: Long){if(!filling && i!=shownType){shownType=i;lampFieldsEnabled();if(selectedLamp>=0) {
                if(i==1)lampTrack.studioRows("keys").forEach {k->
                    if(!k.has("direction"))k.put("direction",JSONArray(listOf(0,-1,0)))
                    if(!k.has("cone_degrees"))k.put("cone_degrees",35)
                }
                edited()
            }}}
        }
        lamps.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(p: AdapterView<*>?) {}
            override fun onItemSelected(p: AdapterView<*>?,v: android.view.View?,i: Int,id: Long) {
                if(filling || i==selectedLamp || i !in 0 until buffer.length())return
                try {if(selectedLamp>=0)buffer=read().getJSONArray("local_lights");fillLamp(i)}
                catch(e: Exception){feedback.text=e.message;filling=true;lamps.setSelection(selectedLamp);filling=false}
            }
        }
        auto.setOnCheckedChangeListener {_,checked->cancelPending();if(checked && seeded)edited()}
        refresh()
    }
    fun refresh() {
        cancelPending();val authored=snapshot().optJSONObject("lighting")?.optJSONObject("authored")
        if(authored!=null){fill(session.extra.optJSONObject("lighting") ?: authored);seeded=true}
        updateSnapshot()
    }
    fun updateSnapshot() {
        val state=snapshot().optJSONObject("lighting")
        if(!seeded && state?.optJSONObject("authored")!=null){fill(session.extra.optJSONObject("lighting") ?: state.getJSONObject("authored"));seeded=true}
        val gpu=state?.optJSONObject("gpu")
        status.text=when {
            state==null ->"Waiting for lighting snapshot"
            gpu?.optBoolean("shadow_controls_supported")!=true ->"Shader does not expose all shadow controls; a custom shader may ignore edits."
            gpu.optBoolean("shadow_map_ready")!=true ->"Shadow framebuffer unavailable on this GPU; values can save but shadows are unavailable."
            else ->"${if(session.extra.has("lighting"))"Saved lighting override" else "Authored lighting"} • shadow map ready"
        }+(if(state!=null && !state.optBoolean("exposure_supported",false))"\nPost shader does not expose exposure." else "")+
            (if(gpu!=null && (!gpu.optBoolean("sun_supported") || !gpu.optBoolean("local_lights_supported")))"\nShader may ignore sun/local-light controls." else "")
    }
}
