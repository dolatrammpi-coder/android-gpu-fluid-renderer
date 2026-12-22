package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.sqrt

object EditorLighting {
    fun validate(value: JSONObject) {
        StudioEdits.lighting(value)
        fun number(o: JSONObject,key: String,min: Double,max: Double): Double {
            require(o.get(key) is Number);return o.getDouble(key).also {require(it.isFinite() && it in min..max) {"Invalid lighting $key ($min–$max)"}}
        }
        fun vector(o: JSONObject,key: String,positive: Boolean=false,direction: Boolean=false) {
            val v=o.getJSONArray(key);require(v.length()==3);var length=0.0
            for(i in 0..2){require(v.get(i) is Number);val n=v.getDouble(i);require(n.isFinite() && n in (if(positive)0.0 else -1e6)..1e6) {"Invalid lighting $key"};length+=n*n}
            if(direction)require(length>=1e-12) {"$key must be a nonzero direction"}
        }
        vector(value,"sun_direction",direction=true);vector(value,"sun_color",positive=true)
        number(value,"sun_intensity",0.0,1e6);number(value,"exposure",.001,1e6)
        require(value.get("shadows_enabled") is Boolean)
        number(value,"shadow_softness",0.0,8.0);number(value,"shadow_bias",0.0,.05);number(value,"shadow_slope_bias",0.0,.05)
        val lights=value.getJSONArray("local_lights");require(lights.length()<=4) {"At most four point/spot lights"}
        for(i in 0 until lights.length()) {
            val l=lights.getJSONObject(i);require(l.getString("type") in setOf("point","spot"))
            vector(l,"position");vector(l,"color",positive=true)
            number(l,"intensity",0.0,1e6);number(l,"range",.001,1e6)
            if(l.getString("type")=="spot"){vector(l,"direction",direction=true);number(l,"cone_degrees",1.0,89.0)}
        }
    }
    fun canonical(value: JSONObject): JSONObject {
        validate(value);val copy=JSONObject(value.toString())
        fun normalize(o: JSONObject,key: String) {
            val v=o.getJSONArray(key);val length=sqrt((0..2).sumOf {v.getDouble(it)*v.getDouble(it)})
            o.put(key,JSONArray((0..2).map {v.getDouble(it)/length}))
        }
        normalize(copy,"sun_direction")
        val lights=copy.getJSONArray("local_lights")
        for(i in 0 until lights.length()){val l=lights.getJSONObject(i);if(l.getString("type")=="spot")normalize(l,"direction")}
        return copy
    }
}
fun SceneEditorSession.applyLighting(value: JSONObject) {
    val next=EditorLighting.canonical(value)
    if(extra.optJSONObject("lighting")?.toString()!=next.toString())editExtra {it.put("lighting",next)}
}
fun SceneEditorSession.restoreLighting() {if(extra.has("lighting"))editExtra {it.remove("lighting")}}
fun SceneEditorSession.lightingDraft(value: JSONObject): String = JSONObject(serialize())
    .put("lighting",EditorLighting.canonical(value)).put("_live_geometry",false).toString()
