package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.abs

/** Version-1 sidecar tracks: stable model identity, pure JSON values, shared session history. */
object ModelAnimation {
    val easings=listOf("smooth","linear","cut","bezier")
    fun validate(doc: JSONObject,identities: Set<String>?=null) {
        if(!doc.has("model_tracks"))return
        val tracks=doc.getJSONArray("model_tracks");require(tracks.length()<=128) {"128 model tracks maximum"}
        val seen=mutableSetOf<String>();var total=0
        for(i in 0 until tracks.length()) {
            val row=tracks.getJSONObject(i);val id=row.getString("model_key")
            require(seen.add(id) && id.length<=125 && (id.matches(Regex("source:[0-9]+")) || id.startsWith("copy:") && id.length>5)) {"Invalid model track identity"}
            if(identities!=null)require(id in identities) {"Model animation target is missing"}
            if(row.has("enabled"))require(row.get("enabled") is Boolean)
            val keys=row.getJSONArray("keys");require(keys.length() in 1..512) {"A model track needs 1–512 keys"}
            total+=keys.length();require(total<=4096) {"4096 model keys maximum"}
            var previous=-1.0;var previousSample=-1f
            for(j in 0 until keys.length()) {
                val key=keys.getJSONObject(j);require(key.get("time") is Number);val time=key.getDouble("time")
                require(time.isFinite() && time in 0.0..7200.0 && time-previous>.0001) {"Invalid or overlapping model key times"};previous=time
                // The native animation clock is float seconds; reject keys it cannot distinguish before persistence.
                val sampled=time.toFloat();require(sampled-previousSample>.0001f) {"Model key times are too close for the animation clock"};previousSample=sampled
                val easing=key.optString("easing","smooth");require(easing in easings)
                for(field in listOf("translation","rotation_deg","scale")) {
                    val vector=key.getJSONArray(field);require(vector.length()==3)
                    for(axis in 0..2) {
                        require(vector.get(axis) is Number)
                        val value=vector.getDouble(axis)
                        require(value.isFinite() && if(field=="scale")value in .001..1000.0 else abs(value)<=1e6) {"Invalid model key transform"}
                    }
                }
                if(easing=="bezier" || key.has("bezier")) {
                    val curve=key.getJSONArray("bezier");require(curve.length()==4)
                    for(axis in 0..3)require(curve.get(axis) is Number && curve.getDouble(axis).isFinite() && curve.getDouble(axis) in 0.0..1.0) {"Bezier controls must be 0–1"}
                }
            }
        }
    }
}

fun SceneEditorSession.modelTrack(model: Int=selected): JSONObject? {
    val rows=extra.optJSONArray("model_tracks") ?: return null
    val key=modelKey(model)
    return (0 until rows.length()).map {rows.getJSONObject(it)}.firstOrNull {it.getString("model_key")==key}
}
fun SceneEditorSession.hasModelAnimation(model: Int=selected)=modelTrack(model)?.optBoolean("enabled",true)==true
private fun SceneEditorSession.changeModelTrack(block: (JSONObject?)->JSONObject?) {
    require(selectedNode<0) {"Choose Whole model in Objects to edit model animation"}
    val old=modelTrack();val next=block(old?.let {JSONObject(it.toString())})
    if(old?.toString()==next?.toString())return
    editExtra {doc ->
        val rows=doc.optJSONArray("model_tracks") ?: JSONArray();val kept=JSONArray()
        for(i in 0 until rows.length())if(rows.getJSONObject(i).getString("model_key")!=modelKey(selected))kept.put(rows.getJSONObject(i))
        next?.let {kept.put(it)}
        if(kept.length()==0)doc.remove("model_tracks")else doc.put("model_tracks",kept)
    }
}
fun SceneEditorSession.setModelKey(time: Double,values: List<Double>,easing: String,curve: List<Double>) {
    require(values.size==9 && curve.size==4)
    val key=JSONObject().put("time",time).put("translation",JSONArray(values.take(3)))
        .put("rotation_deg",JSONArray(values.subList(3,6))).put("scale",JSONArray(values.takeLast(3)))
        .put("easing",easing).put("bezier",JSONArray(curve))
    changeModelTrack {old ->
        val track=old ?: JSONObject().put("model_key",modelKey(selected)).put("enabled",true)
        val rows=track.optJSONArray("keys") ?: JSONArray()
        val keys=(0 until rows.length()).map {rows.getJSONObject(it)}.filter {abs(it.getDouble("time")-time)>.0001}+key
        track.put("keys",JSONArray(keys.sortedBy {it.getDouble("time")}))
    }
}
fun SceneEditorSession.removeModelKey(time: Double) = changeModelTrack {track ->
    track?.let {
        val rows=it.getJSONArray("keys");val kept=(0 until rows.length()).map {i->rows.getJSONObject(i)}.filter {k->abs(k.getDouble("time")-time)>.0001}
        if(kept.isEmpty())null else it.put("keys",JSONArray(kept))
    }
}
fun SceneEditorSession.relocateModelKey(source: Double,destination: Double,copy: Boolean) = changeModelTrack {track ->
    require(track!=null) {"No model track"}
    val rows=track.getJSONArray("keys");val keys=(0 until rows.length()).map {rows.getJSONObject(it)}.toMutableList()
    val index=keys.indexOfFirst {abs(it.getDouble("time")-source)<=.0001};require(index>=0) {"Selected model key is missing"}
    if(!copy && abs(source-destination)<=.0001)return@changeModelTrack track
    require(keys.none {abs(it.getDouble("time")-destination)<=.0001}) {"A model key already occupies that time"}
    val moved=JSONObject(keys[index].toString()).put("time",destination)
    if(!copy)keys.removeAt(index)
    keys.add(moved);track.put("keys",JSONArray(keys.sortedBy {it.getDouble("time")}))
}
fun SceneEditorSession.enableModelTrack(enabled: Boolean) = changeModelTrack {track ->
    require(track!=null) {"No model track"};track.put("enabled",enabled)
}
fun SceneEditorSession.clearModelTrack() = changeModelTrack {null}
