package com.shivakashyap.prismrender

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.text.Editable
import android.text.InputType
import android.text.TextWatcher
import android.view.View
import android.widget.*
import org.json.JSONArray
import org.json.JSONObject

/** Model-only animation authoring; the surrounding editor layout is unchanged. */
class ModelTimelinePanel(context: Context,private val session: SceneEditorSession,
    private val duration: Double,private val fps: Int,private val now: ()->Double,
    private val seek: (Double)->Unit,private val changed: ()->Unit): LinearLayout(context) {
    private val clock=EditorFrameTime(duration,fps)
    private val status=TextView(context)
    private val keys=Spinner(context)
    private val time=number("Model key seconds",false).apply {setText(now().toString())}
    private val values=(0..8).map {number("${listOf("Position","Rotation","Scale")[it/3]} ${listOf("X","Y","Z")[it%3]}").apply {setText(if(it<6)"0.0" else "1.0")}}
    private val easing=Spinner(context).apply {
        adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,listOf("Smooth","Linear","Cut","Bezier"))
        contentDescription="Interpolation into this model key"
    }
    private val controls=listOf(.25,.1,.25,1.0).mapIndexed {i,v->number(listOf("Bezier X1","Bezier Y1","Bezier X2","Bezier Y2")[i],false).apply {setText(v.toString())}}
    private val curve=object: View(context) {
        private val paint=Paint(Paint.ANTI_ALIAS_FLAG)
        override fun onDraw(canvas: Canvas) {
            super.onDraw(canvas)
            val d=resources.displayMetrics.density;val margin=20*d
            val w=(width-2*margin).coerceAtLeast(1f);val h=(height-2*margin).coerceAtLeast(1f)
            fun x(t: Float)=margin+w*t
            fun y(t: Float)=height-margin-h*t
            paint.style=Paint.Style.STROKE;paint.strokeWidth=d;paint.color=Color.GRAY
            canvas.drawRect(x(0f),y(1f),x(1f),y(0f),paint)
            val p=controls.map {it.text.toString().toFloatOrNull() ?: Float.NaN}
            val path=Path().apply {
                moveTo(x(0f),y(0f))
                when(easing.selectedItemPosition) {
                    1 ->lineTo(x(1f),y(1f))
                    2 ->{lineTo(x(1f),y(0f));lineTo(x(1f),y(1f))}
                    3 ->if(p.all {it.isFinite() && it in 0f..1f})cubicTo(x(p[0]),y(p[1]),x(p[2]),y(p[3]),x(1f),y(1f))
                    else ->for(i in 1..100){val t=i/100f;lineTo(x(t),y(t*t*(3-2*t)))}
                }
            }
            paint.color=Color.CYAN;paint.strokeWidth=2*d;canvas.drawPath(path,paint)
            if(easing.selectedItemPosition==3 && p.all {it.isFinite() && it in 0f..1f}) {
                paint.color=Color.YELLOW;paint.strokeWidth=d
                canvas.drawLine(x(0f),y(0f),x(p[0]),y(p[1]),paint);canvas.drawLine(x(1f),y(1f),x(p[2]),y(p[3]),paint)
                paint.style=Paint.Style.FILL;canvas.drawCircle(x(p[0]),y(p[1]),3*d,paint);canvas.drawCircle(x(p[2]),y(p[3]),3*d,paint)
            }
        }
    }.apply {contentDescription="Normalized time versus model interpolation curve"}
    private var signature=""
    private var modelIdentity=""
    private fun number(label: String,signed: Boolean=true)=EditText(context).apply {
        hint=label;contentDescription=label;setSingleLine(true)
        inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or if(signed)InputType.TYPE_NUMBER_FLAG_SIGNED else 0
    }
    private fun row(vararg views: View) {addView(LinearLayout(context).apply {views.forEach {addView(it,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))}})}
    private fun action(label: String,block: ()->Unit)=Button(context).apply {
        text=label;setOnClickListener {try {block()}catch(e: Exception){Toast.makeText(context,e.message ?: "Model track error",Toast.LENGTH_LONG).show()}}
    }
    private fun seconds(): Double = time.text.toString().toDoubleOrNull()?.also {require(it.isFinite() && it in 0.0..duration) {"Enter key time inside project duration"}} ?: error("Enter model key seconds")
    private fun selectedKey(): JSONObject {
        val rows=session.modelTrack()?.getJSONArray("keys") ?: error("No model animation keys")
        require(keys.selectedItemPosition in 0 until rows.length()) {"Choose a model key"}
        return rows.getJSONObject(keys.selectedItemPosition)
    }
    private fun load(key: JSONObject,go: Boolean) {
        time.setText(key.getDouble("time").toString())
        val all=listOf("translation","rotation_deg","scale").flatMap {field->(0..2).map {key.getJSONArray(field).getDouble(it)}}
        all.forEachIndexed {i,v->values[i].setText(v.toString())}
        easing.setSelection(ModelAnimation.easings.indexOf(key.optString("easing","smooth")).coerceAtLeast(0))
        val bezier=key.optJSONArray("bezier") ?: JSONArray(listOf(.25,.1,.25,1.0))
        controls.forEachIndexed {i,v->v.setText(bezier.getDouble(i).toString())};curve.invalidate()
        if(go)seek(clock.seconds(clock.frame(key.getDouble("time"))))
    }
    private fun relocate(copy: Boolean) {
        val source=selectedKey().getDouble("time");val destination=seconds()
        session.relocateModelKey(source,destination,copy);changed();refresh()
        val rows=session.modelTrack()?.getJSONArray("keys") ?: return
        for(i in 0 until rows.length())if(kotlin.math.abs(rows.getJSONObject(i).getDouble("time")-destination)<=.0001){keys.setSelection(i);break}
    }
    private fun adjacent(direction: Int) {
        val rows=session.modelTrack()?.getJSONArray("keys") ?: return
        val i=clock.adjacentKey((0 until rows.length()).map {rows.getJSONObject(it).getDouble("time")},now(),direction) ?: return
        keys.setSelection(i);load(rows.getJSONObject(i),true)
    }
    init {
        orientation=VERTICAL
        addView(TextView(context).apply {text="Model animation • Whole model चुनें। Keys static offsets की जगह लेंगी; first/last poses बाहर hold होंगी।"})
        addView(status);addView(keys)
        row(action("Read selected model key") {load(selectedKey(),false)},action("Go to model key") {load(selectedKey(),true)})
        row(action("Previous model key") {adjacent(-1)},action("Next model key") {adjacent(1)})
        row(time,action("Model key = now") {time.setText(now().toString())})
        listOf("Position offsets X/Y/Z • metres","Rotation X/Y/Z • degrees (shortest quaternion path)","Scale X/Y/Z • 0.001–1000").forEachIndexed {i,label ->
            addView(TextView(context).apply {text=label});row(*values.subList(i*3,i*3+3).toTypedArray())
        }
        addView(action("Read saved model offsets") {
            val e=session.entries[session.selected]
            (e.position+e.rotation+e.scale).forEachIndexed {i,v->values[i].setText(v.toString())}
        })
        addView(TextView(context).apply {text="Easing INTO this key • Bezier controls X1/Y1/X2/Y2 (0–1). Graph: time → / progress ↑. First key has no incoming segment."})
        addView(easing);row(*controls.toTypedArray())
        addView(curve,LayoutParams(LayoutParams.MATCH_PARENT,(130*resources.displayMetrics.density).toInt()))
        easing.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(parent: AdapterView<*>?) {}
            override fun onItemSelected(parent: AdapterView<*>?,view: View?,position: Int,id: Long) {curve.invalidate()}
        }
        controls.forEach {field->field.addTextChangedListener(object: TextWatcher {
            override fun beforeTextChanged(s: CharSequence?,start: Int,count: Int,after: Int) {}
            override fun onTextChanged(s: CharSequence?,start: Int,before: Int,count: Int) {curve.invalidate()}
            override fun afterTextChanged(s: Editable?) {}
        })}
        row(action("Add / Update model key") {
            val pose=values.map {it.text.toString().toDoubleOrNull() ?: error("Enter all nine transform values")}
            val bezier=controls.map {it.text.toString().toDoubleOrNull() ?: error("Enter four Bezier controls")}
            val destination=seconds()
            session.setModelKey(destination,pose,ModelAnimation.easings[easing.selectedItemPosition],bezier);changed();refresh()
            val stored=session.modelTrack()?.getJSONArray("keys") ?: error("Model track was not stored")
            for(i in 0 until stored.length())if(kotlin.math.abs(stored.getJSONObject(i).getDouble("time")-destination)<=.0001){keys.setSelection(i);break}
        },action("Delete selected model key") {
            session.removeModelKey(selectedKey().getDouble("time"));changed();refresh()
        })
        row(action("Move selected model key") {relocate(false)},action("Copy selected model key") {relocate(true)})
        row(action("Enable model track") {session.enableModelTrack(true);changed();refresh()},action("Mute model track") {session.enableModelTrack(false);changed();refresh()})
        addView(action("Remove model track / static offsets लौटाएँ") {session.clearModelTrack();changed();refresh()})
        addView(TextView(context).apply {text="Move/Copy occupied time पर overwrite नहीं करेंगे। Mute/Remove से saved static offsets लौटेंगे। Model duplication track की independent copy बनाएगा। All changes share Undo/Redo and Save Copy. Released rigid bodies keep their simulated pose after detach."})
        refresh()
    }
    fun refresh() {
        val track=session.modelTrack();val rows=track?.getJSONArray("keys") ?: JSONArray()
        val identity=session.modelKey(session.selected)
        if(identity!=modelIdentity) {
            modelIdentity=identity
            if(rows.length()>0)load(rows.getJSONObject(0),false)
            else {
                val e=session.entries[session.selected]
                (e.position+e.rotation+e.scale).forEachIndexed {i,v->values[i].setText(v.toString())}
                time.setText(now().toString())
            }
        }
        status.text="${session.label(session.selected)} • ${if(track==null)"No track" else if(track.optBoolean("enabled",true))"Enabled" else "Muted"} • ${rows.length()} keys"+
            if(session.selectedNode>=0)"\nObjects → Whole model चुनें; ये bone/node keys नहीं हैं।" else ""
        val next=session.modelKey(session.selected)+":"+rows.toString()
        if(next!=signature) {
            signature=next;val previous=keys.selectedItemPosition
            keys.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,(0 until rows.length()).map {val k=rows.getJSONObject(it);"${k.getDouble("time")}s • ${k.optString("easing","smooth")}"})
            if(rows.length()>0)keys.setSelection(previous.coerceIn(0,rows.length()-1))
        }
    }
}
