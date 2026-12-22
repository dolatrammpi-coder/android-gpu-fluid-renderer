package com.shivakashyap.prismrender

import android.content.Context
import android.text.Editable
import android.text.InputType
import android.text.TextWatcher
import android.view.View
import android.widget.*
import org.json.JSONArray
import org.json.JSONObject

/** Detached controls for a sorted track. The enclosing Apply owns persistence. */
internal class KeyControls(context: Context,label: String,private val end: Double,
    private val now: ()->Double,private val owner: ()->JSONObject,
    private val capture: ()->JSONObject,private val load: (JSONObject)->Unit,
    private val dirty: ()->Unit,private val field: String="keys",private val axis: String="time"
): LinearLayout(context) {
    private val picker=Spinner(context)
    private val time=EditText(context).apply {
        hint=if(axis=="age")"Age 0–1" else "Seconds"
        inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL
    }
    private fun action(title: String,block: ()->Unit)=Button(context).apply {
        text=title
        setOnClickListener {try{block()}catch(e: Exception){Toast.makeText(context,e.message ?: "Invalid key",Toast.LENGTH_LONG).show()}}
    }
    private fun row(vararg views: View)=addView(LinearLayout(context).apply {
        views.forEach {addView(it,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))}
    })
    private fun selected()=owner().studioRows(field).getOrNull(picker.selectedItemPosition) ?: error("Choose a saved key")
    fun refresh(at: Double=now()) {
        val rows=owner().studioRows(field)
        picker.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,rows.map {"$axis = ${it.getDouble(axis)}"})
        picker.setSelection(rows.indexOfLast {it.getDouble(axis)<=at}.coerceAtLeast(0))
        time.setText(at.toString())
    }
    init {
        orientation=VERTICAL
        addView(TextView(context).apply {text=label})
        addView(picker)
        row(time,action(if(axis=="age")"Age 0.5" else "Now"){time.setText(now().toString())})
        row(action("Add / update key"){
            val t=time.text.toString().toDouble()
            require(t in 0.0..end) {"$axis must be 0–$end"}
            val k=capture().put(axis,t)
            owner().updateKey(k,field,axis,if(axis=="age")32 else 128)
            refresh(t);dirty()
        },action("Read key"){val k=selected();load(k);time.setText(k.getDouble(axis).toString());dirty()})
        row(action("Delete key"){
            val o=owner();selected();o.putRows(field,o.studioRows(field).filterIndexed {i,_->i!=picker.selectedItemPosition})
            refresh();dirty()
        },action("Clear keys"){owner().remove(field);refresh();dirty()})
    }
}

internal class StudioPanel(context: Context,private val session: SceneEditorSession,
    private val bones: Boolean,private val duration: Double,private val now: ()->Double,
    private val snapshot: ()->JSONObject,private val dirty: ()->Unit,
    private val preview: (String)->Unit,private val commit: ()->Unit,
    private val cancel: ()->Unit): LinearLayout(context) {
    private val section=if(bones)"poses" else "materials"
    private val catalog=if(bones)"bones" else "materials"
    private val index=if(bones)"node" else "slot"
    private val picker=Spinner(context)
    private val info=TextView(context)
    private var rows=emptyList<JSONObject>()
    private var selected: JSONObject?=null
    private var clipboard: JSONObject?=null
    private var track=JSONObject()
    private val limits=CheckBox(context).apply {text="Joint limits • local degrees relative to bind pose"}
    private val pole=CheckBox(context).apply {text="Use pole target • two-parent IK"}
    private val lock=CheckBox(context).apply {text="Plant foot / hold world target during interval"}
    private val smooth=CheckBox(context).apply {text="Smooth pose keys"}
    private var filling=false
    private var edited=false
    private var signature=""
    private val fields=linkedMapOf<String,List<EditText>>()
    private var keys: KeyControls?=null
    private fun mark(){if(!filling && selected!=null){edited=true;dirty()}}
    private fun field(key: String,title: String,count: Int=3) {
        addView(TextView(context).apply {text=title})
        val controls=List(count){EditText(context).apply {
            contentDescription="$title ${it+1}";setSingleLine(true)
            inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_SIGNED or InputType.TYPE_NUMBER_FLAG_DECIMAL
            addTextChangedListener(object: TextWatcher {
                override fun beforeTextChanged(s: CharSequence?,a: Int,b: Int,c: Int){}
                override fun onTextChanged(s: CharSequence?,a: Int,b: Int,c: Int){mark()}
                override fun afterTextChanged(s: Editable?){}
            })
        }}
        fields[key]=controls
        addView(LinearLayout(context).apply {controls.forEach {addView(it,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))}})
    }
    private fun button(title: String,block: ()->Unit)=Button(context).apply {
        text=title;setOnClickListener {try{block()}catch(e: Exception){Toast.makeText(context,e.message ?: "Choose a target",Toast.LENGTH_LONG).show()}}
    }
    private fun row(vararg views: View)=addView(LinearLayout(context).apply {
        views.forEach {addView(it,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))}
    })
    private fun same(a: JSONObject,b: JSONObject?)=b!=null && a.getString("model_key")==b.getString("model_key") &&
        a.getInt(index)==b.getInt(index) && a.getString("name")==b.getString("name")
    private fun target()=selected ?: error("Choose a loaded ${if(bones)"skin joint" else "material"}")
    private fun read(key: Boolean=false): JSONObject {
        val src=target()
        val out=JSONObject()
        for((name,controls) in fields) {
            if(key && name !in setOf("rotation_deg","target"))continue
            if(name in setOf("limits_min","limits_max") && !limits.isChecked)continue
            if(name=="pole" && !pole.isChecked)continue
            if(name in setOf("lock_from","lock_until") && !lock.isChecked)continue
            val numbers=controls.map {it.text.toString().toDoubleOrNull()?.takeIf(Double::isFinite) ?: error("Enter $name")}
            if(name=="ik_chain")require(numbers.first()%1==0.0 && numbers.first() in 0.0..src.getInt("max_chain").toDouble()) {"Choose 0–${src.getInt("max_chain")} parent joints"}
            if(name=="ik_chain")out.put(name,numbers.first().toInt())
            else if(numbers.size==1)out.put(name,numbers.first()) else out.put(name,JSONArray(numbers))
        }
        if(!key) {
            if(bones)out.put("smooth",smooth.isChecked)
            for(k in listOf("model_key",index,"name"))out.put(k,src.get(k))
            out.putRows("keys",track.studioRows("keys"))
        }
        return out
    }
    private fun fill(value: JSONObject) {
        for((name,controls) in fields)if(value.has(name))controls.forEachIndexed {i,c->
            val n=if(controls.size==1)value.getDouble(name) else value.getJSONArray(name).getDouble(i)
            c.setText(n.toString())
        }
    }
    private fun choose(src: JSONObject?) {
        filling=true;selected=src;edited=false
        val saved=session.extra.studioRows(section).firstOrNull {same(it,src)}
        track=saved ?: JSONObject()
        limits.isChecked=track.has("limits_min");pole.isChecked=track.has("pole")
        lock.isChecked=track.has("lock_from");smooth.isChecked=track.optBoolean("smooth")

        fields.values.flatten().forEach {it.isEnabled=src!=null;it.setText("")}
        info.text=when {
            src==null -> if(bones)"No skin joints on the selected model. Choose a rigged GLB in Objects." else "Select a loaded model in Objects."
            bones -> "Local pose over clip • IK chain 0–${src.getInt("max_chain")} • target in world metres"
            else -> "Linear PBR factors multiply imported textures • shared across this model’s uses of the slot"
        }
        if(src!=null) {
            if(bones)fill(JSONObject().put("rotation_deg",JSONArray(listOf(0,0,0))).put("ik_chain",0).put("target",src.getJSONArray("position")))
            if(bones)fill(JSONObject().put("limits_min",JSONArray(listOf(-180,-180,-180))).put("limits_max",JSONArray(listOf(180,180,180)))
                .put("pole",src.getJSONArray("position")).put("lock_from",now()).put("lock_until",(now()+1).coerceAtMost(duration))
                .put("weight",1).put("fade",.1).put("lag",0).put("lag_strength",0))
            fill(saved ?: src.optJSONObject("authored") ?: src)
        }
        keys?.refresh();filling=false
    }
    private fun document(remove: Boolean=false): String {
        val src=target()
        val doc=JSONObject(session.serialize())
        val rows=doc.studioRows(section).toMutableList()
        val old=rows.indexOfFirst {same(it,src)}
        if(remove) {
            if(old>=0)rows.removeAt(old)
        } else if(old>=0)rows[old]=read() else rows.add(read())
        doc.putRows(section,rows)
        val text=doc.toString();session.validateControl(text);return text
    }
    fun refresh(force: Boolean=true) {
        if(!force && edited)return
        val key=session.modelKey(session.selected)
        val state=snapshot().optJSONObject("studio")
        val next=state?.studioRows(catalog)?.filter {it.getString("model_key")==key}.orEmpty()
        val id=key+"|"+next.joinToString {"${it.getInt(index)}:${it.getString("name")}"}
        if(!force && id==signature)return
        signature=id;rows=next
        val i=rows.indexOfFirst {same(it,selected)}.coerceAtLeast(0)
        picker.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,rows.map {"${it.getInt(index)} • ${it.getString("name").ifEmpty {"Unnamed"}}"})
        picker.setSelection(i);choose(rows.getOrNull(i))
        if(state?.optBoolean("truncated")==true)info.append(" • catalog limited")
    }
    init {
        orientation=VERTICAL
        addView(info);addView(picker)
        if(bones) {
            field("rotation_deg","Joint rotation offset XYZ • degrees")
            field("ik_chain","IK parent count • 0 disables IK",1)
            field("target","IK target XYZ • world metres")
            addView(button("Target = current joint position"){
                val current=snapshot().getJSONObject("studio").studioRows("bones").first {same(it,target())}
                fill(JSONObject().put("target",current.getJSONArray("position")))
            })
            addView(TextView(context).apply {text="Set limits on each parent joint used by IK. Plant uses the static Target field. Secondary delay samples the imported clip, with no random motion."})
            addView(smooth);field("weight","Pose / IK blend weight 0–1",1)
            addView(limits);field("limits_min","Minimum local XYZ degrees");field("limits_max","Maximum local XYZ degrees")
            addView(pole);field("pole","Pole XYZ • world bend direction")
            addView(lock);field("lock_from","Plant start seconds",1);field("lock_until","Plant end seconds",1)
            field("fade","Plant blend in/out seconds",1)
            field("lag","Secondary rotation delay • 0–0.3 seconds",1)
            field("lag_strength","Secondary rotation blend • 0–1",1)
            for(box in listOf(limits,pole,lock,smooth))box.setOnCheckedChangeListener {_,_->mark()}
            keys=KeyControls(context,"Pose keys • rotation and target. Keys take priority over static values.",duration,now,
                {track},{read(true)},{fill(it)},::mark)
            addView(keys)
        } else {
            field("color","Base RGB • 0–1")
            field("roughness","Roughness • 0–1",1);field("metallic","Metallic • 0–1",1)
            field("opacity","Opacity • 0–1",1);field("emissive","Emission RGB • linear HDR")
            row(button("Copy values"){clipboard=read();Toast.makeText(context,"Material copied",Toast.LENGTH_SHORT).show()},
                button("Paste values"){target();fill(clipboard ?: error("Copy a material first"));mark()})
        }
        row(button("Preview"){val text=document();mark();preview(text)},button("Apply"){session.applyControl(document());commit()})
        row(button("Cancel draft"){cancel()},button(if(bones)"Reset joint" else "Restore material"){session.applyControl(document(true));commit()})
        picker.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(p: AdapterView<*>?){}
            override fun onItemSelected(p: AdapterView<*>?,v: View?,i: Int,id: Long) {
                val src=rows.getOrNull(i) ?: return
                if(filling || same(src,selected))return
                if(edited) {
                    picker.setSelection(rows.indexOfFirst {same(it,selected)})
                    Toast.makeText(context,"Apply or cancel the draft first",Toast.LENGTH_SHORT).show()
                } else choose(src)
            }
        }
    }
}
