package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import java.util.UUID

object VfxEditor {
    val types=listOf("smoke","dust","sparks","embers","pollen","fire")
    fun sourceIndex(key: String): Int? = key.removePrefix("source:").toIntOrNull()?.takeIf {it>=0 && key=="source:$it"}
    fun validate(doc: JSONObject) {
        if(!doc.has("vfx"))return
        val vfx=doc.getJSONObject("vfx")
        if(vfx.has("ambient_pollen")) {
            require(vfx.get("ambient_pollen") is Number && vfx.getDouble("ambient_pollen")==vfx.getInt("ambient_pollen").toDouble() && vfx.getInt("ambient_pollen") in 0..256)
        }
        if(!vfx.has("emitters"))return
        val rows=vfx.getJSONArray("emitters");require(rows.length()<=256) {"256 VFX editor entries maximum"}
        val seen=mutableSetOf<String>()
        for(i in 0 until rows.length()) {
            val e=rows.getJSONObject(i);val key=e.getString("key");val source=sourceIndex(key)
            require(key.toByteArray(Charsets.UTF_8).size<=125 && (source!=null || key.startsWith("copy:") && key.length>5) && seen.add(key)) {"Invalid/duplicate VFX identity"}
            if(e.has("removed"))require(e.get("removed") is Boolean)
            if(e.optBoolean("removed",false)){require(source!=null);continue}
            require(e.getString("type") in types && e.optString("name","").toByteArray(Charsets.UTF_8).size<=120)
            VfxMotion.validate(e);StudioEdits.particles(e)
            require(e.get("enabled") is Boolean)
            if(e.has("use_authored_timing")){require(e.get("use_authored_timing") is Boolean);if(e.getBoolean("use_authored_timing"))require(source!=null)}
            fun num(key: String,lo: Double,hi: Double): Double {
                require(e.get(key) is Number);return e.getDouble(key).also {require(it.isFinite() && it in lo..hi) {"VFX $key must be $lo–$hi"}}
            }
            fun vector(key: String,count: Int,lo: Double,hi: Double) {
                val v=e.getJSONArray(key);require(v.length()==count)
                for(j in 0 until count){require(v.get(j) is Number);val n=v.getDouble(j);require(n.isFinite() && n in lo..hi) {"Invalid VFX $key"}}
            }
            vector("position",3,-1e6,1e6);vector("velocity",3,-10000.0,10000.0);vector("emitter_velocity",3,-10000.0,10000.0)
            vector("color",4,0.0,1e6);require(e.getJSONArray("color").getDouble(3)<=1)
            val from=num("start_time",0.0,7200.0);val end=num("end_time",0.0,7200.0)
            require(end.toFloat()>from.toFloat()) {"VFX end must be after start"}
            val count=num("count",0.0,640.0);require(count==e.getInt("count").toDouble())
            num("spread",0.0,10000.0);num("gravity",-1000.0,1000.0);num("drag",0.0,100.0);num("floor_y",-1e6,1e6)
            num("size",.001,1000.0);num("lifetime",.1,7200.0)
        }
    }
    fun preset(type: String,now: Double,duration: Double): JSONObject {
        require(type in types)
        val e=JSONObject().put("key","copy:"+UUID.randomUUID().toString()).put("name",type).put("type",type).put("enabled",true)
            .put("position",JSONArray(listOf(0,1,0))).put("emitter_velocity",JSONArray(listOf(0,0,0)))
            .put("start_time",now.coerceAtLeast(0.0)).put("end_time",duration).put("count",32)
            .put("velocity",JSONArray(listOf(0,1,0))).put("spread",.6).put("gravity",-2).put("drag",1.2).put("floor_y",0)
            .put("color",JSONArray(listOf(.82,.76,.62,.75))).put("size",.12).put("lifetime",1.2)
        when(type) {
            "fire" ->e.put("velocity",JSONArray(listOf(0,1.6,0))).put("gravity",.7).put("spread",.32)
                .put("color",JSONArray(listOf(1,.55,.16,.95))).put("count",320).put("size",.24).put("lifetime",.85)
            "smoke" ->e.put("velocity",JSONArray(listOf(0,.85,0))).put("gravity",.25).put("color",JSONArray(listOf(.75,.75,.75,.45))).put("size",.28).put("lifetime",2.2)
            "embers","sparks" ->e.put("velocity",JSONArray(listOf(0,1.4,0))).put("gravity",-.6).put("color",JSONArray(listOf(1,.58,.16,.95))).put("size",.045).put("lifetime",1.1)
            "pollen" ->e.put("velocity",JSONArray(listOf(.2,.1,.15))).put("gravity",0).put("color",JSONArray(listOf(1,.92,.65,.5))).put("size",.035).put("lifetime",3)
        }
        return e
    }
}
fun SceneEditorSession.vfxRow(key: String): JSONObject? {
    val rows=extra.optJSONObject("vfx")?.optJSONArray("emitters") ?: return null
    return (0 until rows.length()).map {rows.getJSONObject(it)}.firstOrNull {it.getString("key")==key}
}
private fun withoutLegacyEffect(doc: JSONObject,key: String) {
    val index=VfxEditor.sourceIndex(key) ?: return;val old=doc.optJSONArray("effects") ?: return
    val kept=JSONArray();for(i in 0 until old.length())if(old.getJSONObject(i).getInt("index")!=index)kept.put(old.getJSONObject(i))
    if(kept.length()==0)doc.remove("effects")else doc.put("effects",kept)
}
private fun patchVfx(doc: JSONObject,key: String,value: JSONObject?) {
    val vfx=doc.optJSONObject("vfx") ?: JSONObject();val old=vfx.optJSONArray("emitters") ?: JSONArray();val rows=JSONArray()
    for(i in 0 until old.length())if(old.getJSONObject(i).getString("key")!=key)rows.put(old.getJSONObject(i))
    value?.let {rows.put(JSONObject(it.toString()))}
    if(rows.length()==0)vfx.remove("emitters")else vfx.put("emitters",rows)
    if(vfx.length()==0)doc.remove("vfx")else doc.put("vfx",vfx)
}
fun SceneEditorSession.setVfxEmitter(value: JSONObject,ambient: Int?=null) {
    val key=value.getString("key");val doc=extra;patchVfx(doc,key,value);if(ambient!=null)doc.getJSONObject("vfx").put("ambient_pollen",ambient);withoutLegacyEffect(doc,key);VfxEditor.validate(doc)
    if(doc.toString()!=extra.toString())editExtra {target->target.remove("effects");doc.optJSONArray("effects")?.let {target.put("effects",it)};target.put("vfx",doc.getJSONObject("vfx"))}
}
fun SceneEditorSession.removeVfxEmitter(key: String) {
    val doc=extra;patchVfx(doc,key,if(VfxEditor.sourceIndex(key)!=null)JSONObject().put("key",key).put("removed",true) else null);withoutLegacyEffect(doc,key)
    if(doc.toString()!=extra.toString())editExtra {target->target.remove("vfx");target.remove("effects");doc.optJSONObject("vfx")?.let {target.put("vfx",it)};doc.optJSONArray("effects")?.let {target.put("effects",it)}}
}
fun SceneEditorSession.restoreVfxEmitter(key: String) {
    require(VfxEditor.sourceIndex(key)!=null) {"Created emitters have no authored version; remove the copy instead"}
    val doc=extra;patchVfx(doc,key,null);withoutLegacyEffect(doc,key)
    if(doc.toString()!=extra.toString())editExtra {target->target.remove("vfx");target.remove("effects");doc.optJSONObject("vfx")?.let {target.put("vfx",it)};doc.optJSONArray("effects")?.let {target.put("effects",it)}}
}
fun SceneEditorSession.setAmbientVfx(count: Int?) {
    require(count==null || count in 0..256)
    val doc=extra;val vfx=doc.optJSONObject("vfx") ?: JSONObject()
    if(count==null)vfx.remove("ambient_pollen")else vfx.put("ambient_pollen",count)
    if(vfx.length()==0)doc.remove("vfx")else doc.put("vfx",vfx)
    if(doc.toString()!=extra.toString())editExtra {it.remove("vfx");doc.optJSONObject("vfx")?.let {v->it.put("vfx",v)}}
}
fun SceneEditorSession.restoreAllVfx() {if(extra.has("vfx") || extra.has("effects"))editExtra {it.remove("vfx");it.remove("effects")}}
fun SceneEditorSession.vfxDraft(value: JSONObject,ambient: Int?=null): String {
    val doc=JSONObject(serialize());val key=value.getString("key");patchVfx(doc,key,value);if(ambient!=null)doc.getJSONObject("vfx").put("ambient_pollen",ambient);withoutLegacyEffect(doc,key);VfxEditor.validate(doc)
    return doc.put("_live_geometry",false).toString()
}
fun SceneEditorSession.vfxCatalog(snapshot: JSONObject): List<JSONObject> {
    val originals=snapshot.optJSONObject("vfx")?.optJSONArray("emitters") ?: JSONArray();val result=mutableListOf<JSONObject>()
    val document=extra;val rows=document.optJSONObject("vfx")?.optJSONArray("emitters") ?: JSONArray()
    val savedRows=(0 until rows.length()).associate {rows.getJSONObject(it).let {e->e.getString("key") to e}}
    val legacy=document.optJSONArray("effects") ?: JSONArray()
    for(i in 0 until originals.length()) {
        val row=originals.getJSONObject(i);if(!row.optBoolean("source"))continue
        val original=row.optJSONObject("authored") ?: continue;val key=row.getString("key");val saved=savedRows[key]
        val removed=saved?.optBoolean("removed",false)==true
        val current=JSONObject((if(saved!=null && !removed)saved else original).toString())
        if(saved==null)for(j in 0 until legacy.length()) {
            val e=legacy.getJSONObject(j);if(e.getInt("index")==VfxEditor.sourceIndex(key))current.put("start_time",e.getDouble("from")).put("end_time",e.getDouble("until")).put("enabled",e.getBoolean("enabled"))
        }
        if(saved?.optBoolean("use_authored_timing",false)==true)current.put("start_time",original.getDouble("start_time")).put("end_time",original.getDouble("end_time")).put("enabled",original.getBoolean("enabled"))
        result.add(JSONObject().put("key",key).put("source",true).put("removed",removed).put("settings",current).put("authored",original))
    }
    for(i in 0 until rows.length()){val row=rows.getJSONObject(i);if(row.getString("key").startsWith("copy:"))result.add(JSONObject().put("key",row.getString("key")).put("source",false).put("removed",false).put("settings",row))}
    return result
}
fun SceneEditorSession.applyVfxTiming(effect: JSONObject,from: Double,until: Double,enabled: Boolean) {
    val key=effect.optString("key","source:${effect.getInt("index")}");val row=vfxRow(key)
    require(row?.optBoolean("removed",false)!=true) {"Emitter has been removed"}
    if(row!=null) {
        val next=JSONObject(row.toString());next.remove("use_authored_timing")
        setVfxEmitter(next.put("start_time",from).put("end_time",until).put("enabled",enabled))
    } else {
        val index=VfxEditor.sourceIndex(key) ?: error("Emitter was removed; wait for a refreshed snapshot")
        editExtra {doc->val rows=doc.optJSONArray("effects") ?: JSONArray();val next=JSONArray();for(i in 0 until rows.length())if(rows.getJSONObject(i).getInt("index")!=index)next.put(rows.getJSONObject(i));next.put(JSONObject().put("index",index).put("from",from).put("until",until).put("enabled",enabled));doc.put("effects",next)}
    }
}
fun SceneEditorSession.restoreVfxTiming(effect: JSONObject): Boolean {
    val key=effect.optString("key","source:${effect.getInt("index")}");val index=VfxEditor.sourceIndex(key) ?: error("Created emitter has no authored timing; edit its timing directly")
    val row=vfxRow(key)
    if(row!=null && !row.optBoolean("removed",false)){setVfxEmitter(JSONObject(row.toString()).put("use_authored_timing",true));return true}
    return restoreEffectTiming(index)
}
