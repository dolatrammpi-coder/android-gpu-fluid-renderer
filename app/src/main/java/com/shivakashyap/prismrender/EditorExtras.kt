package com.shivakashyap.prismrender
import org.json.JSONObject
object EditorExtras {
    fun validate(doc: JSONObject,models: Int) {
        VfxEditor.validate(doc)
        if(doc.has("lighting"))EditorLighting.validate(doc.getJSONObject("lighting"))
        ModelAnimation.validate(doc)
        AnimationClips.validate(doc)
        ClipSequences.validate(doc)
        if(doc.has("physics_linked"))require(doc.get("physics_linked") is Boolean)
        if(doc.has("physics_links")) {
            val links=doc.getJSONArray("physics_links");require(links.length()<=512)
            val seen=mutableSetOf<String>()
            for(i in 0 until links.length()) {
                val row=links.getJSONObject(i);val kind=row.getString("kind");val index=row.getInt("index")
                require(kind in setOf("body","collider") && index in 0..65535 && seen.add("$kind:$index"))
                val key=row.getString("model_key")
                require(key.length<=125 && (key.matches(Regex("source:[0-9]+")) || key.startsWith("copy:") && key.length>5))
                for(flag in listOf("environment","motion"))if(row.has(flag))require(kind=="body" && row.get(flag) is Boolean)
            }
        }
        doc.optJSONObject("editor_tools")?.let {tools->
            require(tools.getString("space") in setOf("World","Local"))
            require(tools.getString("pivot_mode") in setOf("Origin","Centre","Custom"))
            val pivot=tools.getJSONArray("pivot");require(pivot.length()==3)
            for(i in 0..2)require(pivot.get(i) is Number && pivot.getDouble(i).isFinite() && kotlin.math.abs(pivot.getDouble(i))<=1e6)
        }
        fun model(index: Int) {require(index in 0 until models)}
        doc.optJSONArray("nodes")?.let { rows ->
            require(rows.length()<=4096);val seen=mutableSetOf<String>()
            for(i in 0 until rows.length()) {
                val row=rows.getJSONObject(i);model(row.getInt("model"));require(row.getInt("node") in 0..1_000_000)
                require(seen.add("${row.getInt("model")}:${row.getInt("node")}"));require(row.getString("name").length<=4096)
                val t=row.getJSONObject("transform")
                for(key in listOf("translation","rotation_deg","scale")) {
                    val v=t.getJSONArray(key);require(v.length()==3)
                    for(axis in 0..2){val n=v.getDouble(axis);require(n.isFinite() && if(key=="scale")n in .001..1000.0 else kotlin.math.abs(n)<=1e6)}
                }
            }
        }
        doc.optJSONArray("camera_track")?.let {rows ->
            require(rows.length()<=512);var previous=-1.0
            for(i in 0 until rows.length()) {
                val k=rows.getJSONObject(i);SceneEditorSession.Camera.fromJson(k)
                val easing=if(k.optBoolean("cut",false))"cut" else k.optString("easing","smooth")
                require(easing in setOf("smooth","linear","cut"))
                val time=k.getDouble("time");require(time.isFinite() && time>previous && time<=7200);previous=time
            }
        }
        doc.optJSONObject("follow")?.let {model(it.getInt("model"));require(it.getInt("node")>= -1)}
        doc.optJSONArray("effects")?.let {rows ->
            require(rows.length()<=256);val seen=mutableSetOf<Int>()
            for(i in 0 until rows.length()){val e=rows.getJSONObject(i);require(e.getInt("index")>=0 && seen.add(e.getInt("index")));val from=e.getDouble("from");val until=e.getDouble("until");require(from.isFinite() && until.isFinite() && from>=0 && until>from && until<=7200)}
        }
    }
}
