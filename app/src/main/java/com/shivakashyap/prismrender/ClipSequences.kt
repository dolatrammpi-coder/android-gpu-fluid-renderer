package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import java.util.UUID

object ClipSequences {
    fun validate(doc: JSONObject,identities: Set<String>?=null) {
        if(!doc.has("clip_sequences"))return
        val rows=doc.getJSONArray("clip_sequences");require(rows.length()<=128)
        val targets=mutableSetOf<String>();var total=0
        for(i in 0 until rows.length()) {
            val track=rows.getJSONObject(i);val key=track.getString("model_key")
            require(targets.add(key));if(identities!=null)require(key in identities) {"Sequence model is missing"}
            if(track.has("enabled"))require(track.get("enabled") is Boolean)
            val segments=track.getJSONArray("segments");require(segments.length() in 1..32) {"Sequence needs 1–32 segments"}
            total+=segments.length();require(total<=2048)
            val ids=mutableSetOf<String>();var previousEnd=-1f
            for(j in 0 until segments.length()) {
                val s=segments.getJSONObject(j);val id=s.getString("id")
                require(id.isNotBlank() && id.length<=120 && ids.add(id))
                val clip=JSONObject(s.toString()).put("model_key",key).put("playing",true).put("offset",0)
                AnimationClips.validate(JSONObject().put("animation_clips",JSONArray().put(clip)),identities)
                for(field in listOf("end","fade"))require(s.get(field) is Number && s.getDouble(field).isFinite())
                val start=s.getDouble("start").toFloat();val end=s.getDouble("end").toFloat();val fade=s.getDouble("fade").toFloat()
                require(start>=previousEnd && end>start && end<=7200 && fade>=0 && fade<=end-start && (j>0 || fade==0f)) {"Segments cannot overlap; fade must fit inside its segment and first fade must be zero"}
                previousEnd=end
            }
        }
    }
}
fun SceneEditorSession.modelSequence(): JSONObject? {
    val rows=extra.optJSONArray("clip_sequences") ?: return null
    return (0 until rows.length()).map {rows.getJSONObject(it)}.firstOrNull {it.getString("model_key")==modelKey(selected)}
}
fun SceneEditorSession.hasClipSequence()=modelSequence()?.optBoolean("enabled",true)==true
fun SceneEditorSession.setClipSequence(track: JSONObject?) {
    require(selectedNode<0) {"Choose Whole model in Objects to edit clip sequences"}
    val next=track?.let {JSONObject(it.toString()).put("model_key",modelKey(selected))}
    if(modelSequence()?.toString()==next?.toString())return
    editExtra {doc ->
        val old=doc.optJSONArray("clip_sequences") ?: JSONArray();val rows=JSONArray()
        for(i in 0 until old.length())if(old.getJSONObject(i).getString("model_key")!=modelKey(selected))rows.put(old.getJSONObject(i))
        next?.let {rows.put(it)}
        if(rows.length()==0)doc.remove("clip_sequences")else doc.put("clip_sequences",rows)
    }
}
fun SceneEditorSession.saveClipSegment(value: JSONObject,id: String?=null): String {
    val track=modelSequence() ?: JSONObject().put("enabled",true)
    val old=track.optJSONArray("segments") ?: JSONArray()
    if(id!=null)require((0 until old.length()).any {old.getJSONObject(it).getString("id")==id}) {"Segment was removed"}
    val identity=id ?: UUID.randomUUID().toString()
    val rows=(0 until old.length()).map {old.getJSONObject(it)}.filter {it.getString("id")!=identity}+
        JSONObject(value.toString()).put("id",identity)
    track.put("segments",JSONArray(rows.sortedBy {it.getDouble("start")}));setClipSequence(track);return identity
}
fun SceneEditorSession.removeClipSegment(id: String) {
    val track=modelSequence() ?: return;val old=track.getJSONArray("segments")
    val kept=(0 until old.length()).map {old.getJSONObject(it)}.filter {it.getString("id")!=id}
    if(kept.size==old.length())return
    if(kept.isEmpty())setClipSequence(null)
    else {kept.first().put("fade",0);track.put("segments",JSONArray(kept));setClipSequence(track)}
}
