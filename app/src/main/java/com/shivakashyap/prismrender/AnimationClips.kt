package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject

object AnimationClips {
    fun validate(doc: JSONObject,identities: Set<String>?=null) {
        if(!doc.has("animation_clips"))return
        val rows=doc.getJSONArray("animation_clips");require(rows.length()<=1024)
        val seen=mutableSetOf<String>()
        for(i in 0 until rows.length()) {
            val c=rows.getJSONObject(i);val key=c.getString("model_key")
            require(seen.add(key) && key.length<=125 && (key.matches(Regex("source:[0-9]+")) || key.startsWith("copy:") && key.length>5))
            if(identities!=null)require(key in identities) {"Animation clip model is missing"}
            require(c.get("index") is Number && c.getDouble("index")==c.getInt("index").toDouble() && c.getInt("index") in 0..255)
            for(field in listOf("speed","from","until","start","offset"))require(c.get(field) is Number && c.getDouble(field).isFinite())
            require(c.getDouble("speed") in .01..100.0 && c.getDouble("from") in 0.0..7200.0)
            val end=c.getDouble("until");require(end== -1.0 || end>c.getDouble("from") && end.toFloat()>c.getDouble("from").toFloat() && end<=7200)
            require(c.getDouble("start") in 0.0..7200.0 && c.getDouble("offset") in 0.0..7200.0)
            require(c.get("loop") is Boolean && c.get("playing") is Boolean)
        }
    }
}
fun SceneEditorSession.modelClip(): JSONObject? {
    val rows=extra.optJSONArray("animation_clips") ?: return null
    return (0 until rows.length()).map {rows.getJSONObject(it)}.firstOrNull {it.getString("model_key")==modelKey(selected)}
}
fun SceneEditorSession.setModelClip(settings: JSONObject?) {
    require(!hasClipSequence()) {"Mute the clip sequence before editing single-clip settings"}
    require(selectedNode<0) {"Choose Whole model in Objects to edit its clip"}
    val next=settings?.let {JSONObject(it.toString()).put("model_key",modelKey(selected))}
    if(modelClip()?.toString()==next?.toString())return
    editExtra {doc ->
        val old=doc.optJSONArray("animation_clips") ?: JSONArray();val rows=JSONArray()
        for(i in 0 until old.length())if(old.getJSONObject(i).getString("model_key")!=modelKey(selected))rows.put(old.getJSONObject(i))
        next?.let {rows.put(it)}
        if(rows.length()==0)doc.remove("animation_clips")else doc.put("animation_clips",rows)
    }
}
