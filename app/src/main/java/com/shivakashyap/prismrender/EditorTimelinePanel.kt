package com.shivakashyap.prismrender

import android.content.Context
import android.text.InputType
import android.widget.*
import org.json.JSONArray
import org.json.JSONObject

/** Bounded timeline for existing model, camera and particle-emitter tracks. */
class EditorTimelinePanel(context: Context,private val session: SceneEditorSession,
    private val duration: Double,private val fps: Int,private val now: ()->Double,private val seek: (Double)->Unit,
    private val play: ()->Unit,private val snapshot: ()->JSONObject,
    private val camera: ()->SceneEditorSession.Camera,private val loadCamera: (SceneEditorSession.Camera)->Unit,
    private val changed: ()->Unit) : LinearLayout(context) {
    private lateinit var sequencePanel: ClipSequencePanel
    private lateinit var clipPanel: AnimationClipPanel
    private lateinit var modelAnimation: ModelTimelinePanel
    private val keys=Spinner(context)
    private val effects=Spinner(context)
    private var effectKeys=emptyList<String>()
    private var effectSignature=""
    private val from=number("From seconds")
    private val until=number("Until seconds")
    private val animation=number("Animation start seconds")
    private val time=number("Camera key seconds")
    private val rangeFrom=number("Range start seconds")
    private val rangeUntil=number("Range end seconds")
    private val rangeOffset=number("Shift by seconds (+ / −)").apply {
        inputType=inputType or InputType.TYPE_NUMBER_FLAG_SIGNED
    }
    private val easing=Spinner(context).apply {
        adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf("Smooth","Linear","Cut"))
        contentDescription="Camera key interpolation"
    }
    private val enabled=CheckBox(context).apply {text="Effect enabled";isChecked=true}
    private val effectFrom=number("Effect from seconds")
    private val effectUntil=number("Effect until seconds")
    private val summary=TextView(context)
    private val scrub=SeekBar(context).apply {max=10000;contentDescription="Timeline scrub"}
    private var seeking=false
    private var keySignature=""
    private val clock=EditorFrameTime(duration,fps)
    private fun goKey(key: JSONObject) {
        loadCamera(SceneEditorSession.Camera.fromJson(key));time.setText(key.getDouble("time").toString())
        val curve=if(key.optBoolean("cut",false))"cut" else key.optString("easing","smooth")
        easing.setSelection(listOf("smooth","linear","cut").indexOf(curve).coerceAtLeast(0))
        seek(clock.seconds(clock.frame(key.getDouble("time"))))
    }
    private fun adjacentKey(direction: Int) {
        val rows=session.extra.optJSONArray("camera_track") ?: JSONArray()
        val index=clock.adjacentKey((0 until rows.length()).map {rows.getJSONObject(it).getDouble("time")},now(),direction)
            ?: return
        keys.setSelection(index);goKey(rows.getJSONObject(index))
    }
    private fun number(label: String)=EditText(context).apply {
        hint=label;contentDescription=label;inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL
        setSingleLine(true)
    }
    private fun row(vararg fields: android.view.View) {addView(LinearLayout(context).apply {fields.forEach {addView(it,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))}})}
    private fun action(label: String,block:()->Unit)=Button(context).apply {text=label;setOnClickListener {try {block()}catch(e:Exception){Toast.makeText(context,e.message ?: "Timeline error",Toast.LENGTH_LONG).show()}}}
    private fun seconds(field: EditText)=field.text.toString().toDoubleOrNull()?.also {require(it.isFinite() && it>=0 && it<=duration)} ?: error("Enter seconds inside project duration")
    private fun selectedKey(): JSONObject {
        val rows=session.extra.optJSONArray("camera_track") ?: JSONArray()
        require(keys.selectedItemPosition in 0 until rows.length()) {"No selected camera key"}
        return rows.getJSONObject(keys.selectedItemPosition)
    }
    private fun relocate(copy: Boolean) {
        val source=selectedKey().getDouble("time");val destination=seconds(time)
        session.relocateCameraKey(source,destination,copy);changed();refresh()
        val rows=session.extra.getJSONArray("camera_track")
        for(i in 0 until rows.length())if(kotlin.math.abs(rows.getJSONObject(i).getDouble("time")-destination)<=.0001){keys.setSelection(i);break}
    }
    private fun relocateRange(copy: Boolean) {
        val offset=rangeOffset.text.toString().toDoubleOrNull() ?: error("Enter signed shift seconds")
        val start=seconds(rangeFrom);val end=seconds(rangeUntil)
        val previous=session.extra.optJSONArray("camera_track")?.optJSONObject(keys.selectedItemPosition)?.getDouble("time")
        val count=session.relocateCameraRange(start,end,offset,duration,copy)
        if(count==0) {
            Toast.makeText(context,"समय नहीं बदला।",Toast.LENGTH_SHORT).show();return
        }
        changed();refresh()
        previous?.let {old ->
            val destination=if(old in start..end)old+offset else old
            val rows=session.extra.getJSONArray("camera_track")
            for(i in 0 until rows.length())if(rows.getJSONObject(i).getDouble("time")==destination){keys.setSelection(i);break}
        }
        Toast.makeText(context,"$count camera keys ${if(copy) "copied / नकल हुई" else "moved / खिसकीं"}. Undo से वापस करें।",Toast.LENGTH_LONG).show()
    }
    init {
        orientation=VERTICAL
        addView(TextView(context).apply {text="Timeline • मौजूदा tracks संपादित करें। Camera track fixed camera पर प्राथमिकता लेता है।"})
        addView(summary);addView(scrub)
        row(action("▶ / Pause",play),action("Use current time") {time.setText(now().toString())})
        row(action("Start") {seek(0.0)},action("−1 frame") {seek(clock.step(now(),-1))},
            action("+1 frame") {seek(clock.step(now(),1))},action("End") {seek(clock.seconds(clock.count-1))})
        row(action("Previous camera key") {adjacentKey(-1)},action("Next camera key") {adjacentKey(1)})
        scrub.setOnSeekBarChangeListener(object: SeekBar.OnSeekBarChangeListener {
            override fun onStartTrackingTouch(bar: SeekBar){seeking=true}
            override fun onProgressChanged(bar: SeekBar,p: Int,user: Boolean){if(user){summary.text="${"%.3f".format(p*duration/10000)} s / $duration s"}}
            override fun onStopTrackingTouch(bar: SeekBar){seeking=false;seek(clock.seconds(clock.frame(bar.progress*duration/10000)))}
        })
        clipPanel=AnimationClipPanel(context,session,duration,now,snapshot,changed)
        addView(clipPanel)
        sequencePanel=ClipSequencePanel(context,session,duration,now,seek,snapshot,changed)
        addView(sequencePanel)
        modelAnimation=ModelTimelinePanel(context,session,duration,fps,now,seek,changed)
        addView(modelAnimation)
        addView(TextView(context).apply {text="Camera keys • pose को Camera tab में बदलकर यहाँ add/update करें"})
        addView(keys);row(time,easing)
        row(action("Add / Update key") {session.setCameraKey(seconds(time),camera(),listOf("smooth","linear","cut")[easing.selectedItemPosition]);changed();refresh()},
            action("Delete key") {session.removeCameraKey(seconds(time));changed();refresh()})
        addView(TextView(context).apply {text="सूची से key चुनें → seconds में नया समय भरें → Move या Copy। Stored pose/easing बनी रहेगी; occupied time पर overwrite नहीं होगा।"})
        row(action("Move selected key") {relocate(false)},action("Copy selected key") {relocate(true)})
        addView(action("Go to selected key") {
            goKey(selectedKey())
        })
        addView(TextView(context).apply {text="Camera range / कई shots साथ खिसकाएँ • Start और End दोनों शामिल हैं। Shift: + आगे, − पीछे। Model/VFX times अलग रहेंगे।"})
        row(rangeFrom,rangeUntil)
        row(action("Start = selected key") {rangeFrom.setText(selectedKey().getDouble("time").toString())},
            action("End = selected key") {rangeUntil.setText(selectedKey().getDouble("time").toString())})
        addView(rangeOffset)
        row(action("Move camera range / खिसकाएँ") {relocateRange(false)},
            action("Copy camera range / नकल") {relocateRange(true)})
        rangeFrom.setText("0.0");rangeUntil.setText(duration.toString());rangeOffset.setText("1.0")
        addView(action("Follow selected mesh (model = first mesh)") {
            val c=SceneEditorSession.Camera.fromJson(snapshot().getJSONObject("camera"))
            val nodes=snapshot().optJSONArray("nodes") ?: JSONArray()
            val selected=(0 until nodes.length()).map {nodes.getJSONObject(it)}.firstOrNull {it.getInt("model")==session.selected && (session.selectedNode<0 || it.getInt("node")==session.selectedNode)} ?: error("Selected target is not loaded")
            val target=(0..2).map {selected.getJSONArray("center").getDouble(it)}
            session.follow(c.copy(target=target),session.selected,selected.getInt("node"));changed();refresh()
        })
        addView(action("Stop follow") {require(session.extra.has("follow")) {"Tracking is not active"};session.applyCamera(SceneEditorSession.Camera.fromJson(snapshot().getJSONObject("camera")));changed();refresh()})
        addView(TextView(context).apply {text="Selected whole model • visibility / animation start (seconds)"})
        row(from,until,animation)
        row(action("Read model times") {readModel()},action("Apply model times") {session.setTiming(SceneEditorSession.Timing(seconds(from),seconds(until),seconds(animation)));changed();refresh()})
        addView(action("Restore model times / मूल समय") {
            if(session.restoreModelTiming()) {
                changed();refresh();from.text.clear();until.text.clear();animation.text.clear()
                Toast.makeText(context,"Model timing restored. Preview load होने पर Read model times दबाएँ।",Toast.LENGTH_LONG).show()
            } else Toast.makeText(context,"Model पहले से original timing इस्तेमाल कर रहा है।",Toast.LENGTH_SHORT).show()
        })
        addView(TextView(context).apply {text="Existing particle VFX • start/end and enable (not water/physics events)"})
        addView(effects);row(effectFrom,effectUntil);addView(enabled)
        row(action("Read effect") {readEffect()},action("Apply effect") {
            val effect=selectedEffect();val start=seconds(effectFrom);val end=seconds(effectUntil);require(end>start)
            session.applyVfxTiming(effect,start,end,enabled.isChecked);changed();refresh()
        })
        addView(action("Restore selected effect / मूल VFX") {
            if(session.restoreVfxTiming(selectedEffect())) {
                changed();refresh();effectFrom.text.clear();effectUntil.text.clear()
                Toast.makeText(context,"Effect timing/enable restored. Preview load होने पर Read effect दबाएँ।",Toast.LENGTH_LONG).show()
            } else Toast.makeText(context,"Effect पहले से original settings इस्तेमाल कर रहा है।",Toast.LENGTH_SHORT).show()
        })
        time.setText(now().toString());refresh()
    }
    private fun readModel() {
        val rows=snapshot().optJSONArray("models") ?: return
        val row=rows.optJSONObject(session.selected) ?: return
        from.setText(row.optDouble("from",0.0).toString());until.setText(row.optDouble("until",duration).coerceAtMost(duration).toString())
        animation.setText(row.optDouble("animation_start",0.0).toString())
    }
    private fun selectedEffect(): JSONObject = snapshot().optJSONArray("effects")?.optJSONObject(effects.selectedItemPosition) ?: error("No selected particle effect")
    private fun refreshEffects() {
        val fx=snapshot().optJSONArray("effects") ?: JSONArray()
        val rows=(0 until fx.length()).map {fx.getJSONObject(it)}
        val signature=rows.joinToString {"${it.optString("key")}:${it.optString("name")}:${it.optString("type")}"}
        if(signature==effectSignature)return
        val selected=effectKeys.getOrNull(effects.selectedItemPosition)
        effectSignature=signature;effectKeys=rows.map {it.optString("key","source:${it.getInt("index")}")}
        effects.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,rows.map {"${it.optString("name",it.optString("type"))} • ${it.optString("key")}"})
        if(rows.isNotEmpty())effects.setSelection(effectKeys.indexOf(selected).coerceAtLeast(0))
    }
    private fun readEffect() {
        val row=snapshot().optJSONArray("effects")?.optJSONObject(effects.selectedItemPosition) ?: return
        effectFrom.setText(row.getDouble("from").toString());effectUntil.setText(row.getDouble("until").coerceAtMost(duration).toString());enabled.isChecked=row.optBoolean("enabled",true)
    }
    fun refresh() {
        if(::modelAnimation.isInitialized)modelAnimation.refresh()
        if(::clipPanel.isInitialized)clipPanel.refresh()
        if(::sequencePanel.isInitialized)sequencePanel.refresh()
        val rows=session.extra.optJSONArray("camera_track") ?: JSONArray()
        val signature=rows.toString()
        if(signature!=keySignature) {
            keySignature=signature;val previous=keys.selectedItemPosition
            keys.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,(0 until rows.length()).map {val k=rows.getJSONObject(it);val curve=if(k.optBoolean("cut"))"cut" else k.optString("easing","smooth");"${k.getDouble("time")}s $curve"})
            if(rows.length()>0)keys.setSelection(previous.coerceIn(0,rows.length()-1))
        }
        updateTime()
    }
    fun updateTime() {refreshEffects();if(::clipPanel.isInitialized)clipPanel.refresh();if(::sequencePanel.isInitialized)sequencePanel.refresh();if(!seeking){summary.text="${"%.3f".format(now())} s / $duration s • frame ${clock.frame(now())+1}/${clock.count} • $fps FPS";scrub.progress=(now()/duration*10000).toInt().coerceIn(0,10000)}}
}

