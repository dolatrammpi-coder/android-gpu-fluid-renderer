package com.shivakashyap.prismrender

import android.content.Context
import android.text.InputType
import android.widget.*
import org.json.JSONArray
import org.json.JSONObject

class ClipSequencePanel(context: Context,private val session: SceneEditorSession,
    private val duration: Double,private val now: ()->Double,private val seek: (Double)->Unit,
    private val snapshot: ()->JSONObject,private val changed: ()->Unit): LinearLayout(context) {
    private val status=TextView(context)
    private val segments=Spinner(context)
    private val clips=Spinner(context)
    private val speed=number("Segment speed",1.0)
    private val from=number("Clip trim start",0.0)
    private val until=number("Clip trim end • -1 = full",-1.0)
    private val start=number("Timeline segment start",0.0)
    private val end=number("Timeline segment end",duration.coerceAtMost(1.0))
    private val fade=number("Incoming crossfade seconds • first = 0",0.0)
    private val loop=CheckBox(context).apply {text="Loop source clip within segment"}
    private var signature=""
    private fun number(label: String,value: Double)=EditText(context).apply {
        hint=label;contentDescription=label;setSingleLine(true);setText(value.toString())
        inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or InputType.TYPE_NUMBER_FLAG_SIGNED
    }
    private fun row(vararg views: android.view.View){addView(LinearLayout(context).apply {views.forEach {addView(it,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))}})}
    private fun action(label: String,block: ()->Unit)=Button(context).apply {text=label;setOnClickListener {try{block()}catch(e: Exception){Toast.makeText(context,e.message ?: "Sequence error",Toast.LENGTH_LONG).show()}}}
    private fun available(): JSONArray {
        val rows=snapshot().optJSONArray("animation_clips") ?: return JSONArray()
        return (0 until rows.length()).map {rows.getJSONObject(it)}.firstOrNull {it.optString("model_key")==session.modelKey(session.selected)}?.getJSONArray("clips") ?: JSONArray()
    }
    private fun rows()=session.modelSequence()?.getJSONArray("segments") ?: JSONArray()
    private fun selected(): JSONObject {val rows=rows();require(segments.selectedItemPosition in 0 until rows.length()) {"Choose a sequence segment"};return rows.getJSONObject(segments.selectedItemPosition)}
    private fun num(field: EditText)=field.text.toString().toDoubleOrNull()?.also {require(it.isFinite())} ?: error("Enter finite segment values")
    private fun values(): JSONObject {
        val index=clips.selectedItemPosition;val catalog=available();require(index in 0 until catalog.length()) {"Load an animated model in preview"}
        val clip=catalog.getJSONObject(index);require(clip.getBoolean("valid")) {"Clip timing is unsupported"}
        val first=num(from);val last=num(until);val trimmedEnd=if(last== -1.0)clip.getDouble("duration") else last
        require(first>=0 && first<=trimmedEnd && trimmedEnd<=clip.getDouble("duration") && (first<trimmedEnd || trimmedEnd==0.0)) {"Trim must fit selected clip"}
        val a=num(start);val b=num(end);require(a>=0 && b>a && b<=duration) {"Segment must fit project duration"}
        return JSONObject().put("index",index).put("speed",num(speed)).put("from",first).put("until",last).put("start",a).put("end",b).put("fade",num(fade)).put("loop",loop.isChecked)
    }
    private fun focus(id: String) {val rows=rows();for(i in 0 until rows.length())if(rows.getJSONObject(i).getString("id")==id){segments.setSelection(i);break}}
    private fun relocate(copy: Boolean) {
        val old=selected();val destination=num(start);val finish=destination+old.getDouble("end")-old.getDouble("start")
        require(destination>=0 && finish<=duration) {"Moved segment must fit project duration"}
        val id=session.saveClipSegment(JSONObject(old.toString()).put("start",destination).put("end",finish),if(copy)null else old.getString("id"));changed();refresh();focus(id)
    }
    init {
        orientation=VERTICAL
        addView(TextView(context).apply {text="Clip sequence / action chain • Whole model चुनें। Non-overlapping segments; incoming fade blends previous held end pose into the new moving clip."})
        addView(status);addView(segments)
        row(action("Read selected segment") {
            val s=selected();clips.setSelection(s.getInt("index"));speed.setText(s.getDouble("speed").toString());from.setText(s.getDouble("from").toString())
            until.setText(s.getDouble("until").toString());start.setText(s.getDouble("start").toString());end.setText(s.getDouble("end").toString());fade.setText(s.getDouble("fade").toString());loop.isChecked=s.getBoolean("loop")
        },action("Go to segment start") {seek(selected().getDouble("start"))})
        addView(clips);row(speed,loop);row(from,until);row(start,end);addView(fade)
        row(action("Start = now") {start.setText(now().toString())},action("Append after last") {
            val last=rows().let {if(it.length()>0)it.getJSONObject(it.length()-1).getDouble("end") else 0.0}
            start.setText(last.toString());end.setText((last+1).coerceAtMost(duration).toString());fade.setText(if(last==0.0)"0.0" else "0.25")
        })
        row(action("Add sequence segment") {val id=session.saveClipSegment(values());changed();refresh();focus(id)},action("Update selected segment") {val id=session.saveClipSegment(values(),selected().getString("id"));changed();refresh();focus(id)})
        row(action("Move selected to Start") {relocate(false)},action("Copy selected to Start") {relocate(true)})
        addView(action("Delete selected segment") {session.removeClipSegment(selected().getString("id"));changed();refresh()})
        row(action("Enable sequence") {val track=session.modelSequence() ?: error("Add segments first");session.setClipSequence(track.put("enabled",true));changed();refresh()},action("Mute sequence") {val track=session.modelSequence() ?: error("No sequence");session.setClipSequence(track.put("enabled",false));changed();refresh()})
        addView(action("Remove sequence / single clip लौटाएँ") {session.setClipSequence(null);changed();refresh()})
        addView(TextView(context).apply {text="Crossfade starts at the incoming segment start and must fit its length. First fade = 0; zero fade cuts. Gaps/after-last hold the previous end pose; before-first holds its initial pose. Mute/Remove returns saved single-clip settings. Preview Play/Pause controls transport. All sequence edits share Undo/Redo and Save Copy."})
        refresh()
    }
    fun refresh() {
        val track=session.modelSequence();val rows=rows();val catalog=available();val sig=session.modelKey(session.selected)+":"+track.toString()+":"+catalog.toString()
        if(sig!=signature) {
            signature=sig;val old=segments.selectedItemPosition;val clip=clips.selectedItemPosition
            segments.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,(0 until rows.length()).map {val s=rows.getJSONObject(it);"${s.getDouble("start")}–${s.getDouble("end")}s • clip ${s.getInt("index")} • fade ${s.getDouble("fade")}s"})
            if(rows.length()>0)segments.setSelection(old.coerceIn(0,rows.length()-1))
            clips.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,(0 until catalog.length()).map {val c=catalog.getJSONObject(it);"$it. ${c.getString("name")} (${c.getDouble("duration")}s)"})
            if(catalog.length()>0)clips.setSelection(clip.coerceIn(0,catalog.length()-1))
        }
        status.text=session.label(session.selected)+" • ${rows.length()}/32 segments • "+if(track==null)"No sequence" else if(track.optBoolean("enabled",true))"Sequence enabled" else "Muted; single clip controls playback"
    }
}
