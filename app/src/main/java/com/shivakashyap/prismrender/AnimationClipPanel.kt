package com.shivakashyap.prismrender

import android.content.Context
import android.text.InputType
import android.widget.*
import org.json.JSONArray
import org.json.JSONObject

/** Controls saved clip playback; global preview transport and root keyframes remain independent. */
class AnimationClipPanel(context: Context,private val session: SceneEditorSession,
    private val duration: Double,private val now: ()->Double,private val snapshot: ()->JSONObject,
    private val changed: ()->Unit): LinearLayout(context) {
    private val status=TextView(context)
    private val clips=Spinner(context)
    private val speed=number("Clip speed • 0.01–100")
    private val from=number("Clip trim start seconds")
    private val until=number("Clip trim end • -1 = full duration",true)
    private val start=number("Timeline clip start seconds")
    private val loop=CheckBox(context).apply {text="Loop trimmed clip"}
    private var signature=""
    private fun number(label: String,signed: Boolean=false)=EditText(context).apply {
        hint=label;contentDescription=label;setSingleLine(true)
        inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or (if(signed)InputType.TYPE_NUMBER_FLAG_SIGNED else 0)
    }
    private fun action(label: String,block: ()->Unit)=Button(context).apply {text=label;setOnClickListener {try {block()}catch(e: Exception){Toast.makeText(context,e.message ?: "Clip error",Toast.LENGTH_LONG).show()}}}
    private fun row(vararg views: android.view.View) {addView(LinearLayout(context).apply {views.forEach {addView(it,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))}})}
    private fun catalog(): JSONObject? {
        val rows=snapshot().optJSONArray("animation_clips") ?: return null
        return (0 until rows.length()).map {rows.getJSONObject(it)}.firstOrNull {it.getInt("model")==session.selected && it.optString("model_key")==session.modelKey(session.selected)}
    }
    private fun available(): JSONArray=catalog()?.getJSONArray("clips") ?: JSONArray()
    private fun saved(): JSONObject {
        session.modelClip()?.let {return it}
        val loaded=catalog() ?: error("Load the selected model in preview first")
        return JSONObject().apply {for(k in listOf("index","speed","from","until","start","offset","loop","playing"))put(k,loaded.get(k))}
    }
    private fun value(field: EditText)=field.text.toString().toDoubleOrNull()?.also {require(it.isFinite())} ?: error("Enter finite clip values")
    private fun validClip(index: Int): JSONObject {
        val a=available();require(index in 0 until a.length()) {"No selected animation clip; load a model containing animation"}
        return a.getJSONObject(index).also {require(it.optBoolean("valid",false)) {"Selected clip has invalid timing or exceeds supported duration"}}
    }
    private fun read() {
        val c=saved();val index=c.getInt("index");clips.setSelection(if(index in 0 until available().length())index else -1)
        speed.setText(c.getDouble("speed").toString());from.setText(c.getDouble("from").toString())
        until.setText(c.getDouble("until").toString());start.setText(c.getDouble("start").toString());loop.isChecked=c.getBoolean("loop")
    }
    private fun playback(playing: Boolean) {
        val c=saved();val length=validClip(c.getInt("index")).getDouble("duration")
        if(c.getBoolean("playing")==playing)return
        val end=if(c.getDouble("until")<0)length else c.getDouble("until")
        val span=(end-c.getDouble("from")).coerceAtLeast(0.0)
        var phase=c.getDouble("offset")+if(c.getBoolean("playing"))(now()-c.getDouble("start")).coerceAtLeast(0.0)*c.getDouble("speed") else 0.0
        phase=if(c.getBoolean("loop") && span>0)phase%span else phase.coerceAtMost(span)
        c.put("offset",phase).put("start",now()).put("playing",playing)
        session.setModelClip(c);changed();refresh()
    }
    init {
        orientation=VERTICAL
        addView(TextView(context).apply {text="Animation clips • Whole model चुनें। ये GLB में मौजूद body/bone/morph animations हैं; root movement keys नीचे अलग हैं।"})
        addView(status);addView(clips)
        row(speed,loop);row(from,until);addView(start)
        row(action("Read saved clip") {read()},action("Trim = full clip") {from.setText("0.0");until.setText("-1.0")})
        addView(action("Clip start = now") {start.setText(now().toString())})
        addView(action("Apply clip settings / restart clip") {
            val index=clips.selectedItemPosition;val info=validClip(index);val first=value(from);val last=value(until)
            val end=if(last== -1.0)info.getDouble("duration") else last
            require(first>=0 && first<=info.getDouble("duration") && end<=info.getDouble("duration") && (end>first || end==0.0 && first==0.0)) {"Trim must fit inside the selected clip duration"}
            val timelineStart=value(start);require(timelineStart in 0.0..duration) {"Clip start must be inside project duration"}
            session.setModelClip(JSONObject().put("index",index).put("speed",value(speed)).put("from",first).put("until",last)
                .put("start",timelineStart).put("loop",loop.isChecked).put("playing",true).put("offset",0.0))
            changed();refresh()
        })
        row(action("Pause saved clip here") {playback(false)},action("Resume saved clip now") {playback(true)})
        addView(action("Restore authored clip settings") {session.setModelClip(null);changed();refresh()})
        addView(TextView(context).apply {text="Apply restarts from trim start at the entered Timeline start. Before start, first trimmed pose holds. Non-loop ends hold; loop wraps inside trim. Pause/Resume is saved for this model; Timeline Play/Pause only controls preview transport. Root keys continue independently. Undo/Redo and Save Copy preserve all settings."})
        refresh()
    }
    fun refresh() {
        val loaded=catalog();val a=loaded?.getJSONArray("clips") ?: JSONArray()
        val c=session.modelClip();val sig=session.modelKey(session.selected)+":"+a.toString()+":"+(c?.toString() ?: loaded?.let {listOf(it.optInt("index"),it.optBoolean("loop"),it.optDouble("start")).toString()})
        if(sig!=signature) {
            signature=sig
            clips.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,(0 until a.length()).map {val clip=a.getJSONObject(it);"$it. ${clip.getString("name")} • ${clip.getDouble("duration")}s${if(!clip.optBoolean("valid"))" (unsupported timing)" else ""}"})
            if(loaded!=null)read()
            else {speed.setText("1.0");from.setText("0.0");until.setText("-1.0");start.setText("0.0");loop.isChecked=false}
        }
        status.text=session.label(session.selected)+" • "+when {session.hasClipSequence()->"Sequence controls playback; mute it to edit single clip";loaded==null->"Model not loaded at this preview time";a.length()==0->"No embedded animation clips";c==null->"Authored clip settings";c.getBoolean("playing")->"Saved clip playing";else->"Saved clip paused"}
    }
}
