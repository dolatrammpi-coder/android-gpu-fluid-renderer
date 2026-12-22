package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import java.io.File

internal fun JSONObject.studioRows(field: String,limit: Int=4096): List<JSONObject> {
    if(!has(field))return emptyList()
    val a=getJSONArray(field)
    require(a.length()<=limit) {"At most $limit $field entries"}
    return List(a.length()){a.getJSONObject(it)}
}

internal fun JSONObject.putRows(field: String,rows: List<JSONObject>) {
    if(rows.isEmpty())remove(field) else put(field,JSONArray(rows))
}

internal fun JSONObject.updateKey(k: JSONObject,field: String="keys",time: String="time",limit: Int=128) {
    val rows=studioRows(field).filter {it.getDouble(time).toFloat()!=k.getDouble(time).toFloat()}+k
    require(rows.size<=limit) {"At most $limit keys"}
    putRows(field,rows.sortedBy {it.getDouble(time)})
}

internal object StudioEdits {
    private fun JSONObject.num(key: String,min: Double=0.0,max: Double=1.0): Double {
        require(get(key) is Number && getDouble(key) in min..max) {"$key must be $min–$max"}
        return getDouble(key)
    }
    private fun JSONObject.id(key: String,min: Int=0,max: Int=1_000_000): Int {
        val n=num(key,min.toDouble(),max.toDouble())
        return n.toInt().also {require(it.toDouble()==n) {"Expected integer $key"}}
    }
    private fun JSONObject.vec(key: String,min: Double= -1e6,max: Double=1e6,unit: Boolean=false) {
        val v=EditorSpatial.vector(this,key)
        require(v.all {it in min..max} && (!unit || v.sumOf {it*it}>1e-12)) {"Invalid $key"}
    }
    private fun JSONObject.keys(block: JSONObject.()->Unit) {
        var prev= -1f
        for(k in studioRows("keys",128)) {
            val t=k.num("time",0.0,7200.0).toFloat()
            require(t>prev) {"Key times must increase"};prev=t;k.block()
        }
    }
    private fun JSONObject.target(min: Int= -1) {
        require(get("model_key") is String)
        if(id("node",min)>=0)require(get("name") is String)
    }
    fun lighting(value: JSONObject) {
        if(value.has("shadow_extent"))value.num("shadow_extent",1.0,10000.0)
        if(value.has("environment")) {
            require(value.get("environment") is String)
            val path=value.getString("environment")
            require(path.substringAfterLast('.') in setOf("hdr","ktx","HDR","KTX") &&
                path.split('/').none {it.isEmpty() || it==".." || it=="."} && path.none {it=='\\' || it==':' || it=='\u0000'}) {"Choose a project HDR or KTX file"}
        }
        value.keys {
            vec("direction",unit=true);vec("color",0.0);num("intensity",0.0,1e6);num("exposure",.001,1e6)
        }
        for(l in value.studioRows("local_lights",4)) {
            if(l.has("attachment"))l.getJSONObject("attachment").target()
            l.keys {
                vec("position");vec("color",0.0);num("intensity",0.0,1e6);num("range",.001,1e6)
                if(l.getString("type")=="spot"){vec("direction",unit=true);num("cone_degrees",1.0,89.0)}
            }
        }
    }
    fun particles(e: JSONObject) {
        if(e.has("world_trail"))require(e.get("world_trail") is Boolean && (!e.getBoolean("world_trail") || e.has("attachment"))) {"Attach a model for world trails"}
        if(e.has("collision"))with(e.getJSONObject("collision")) {target(0);num("bounce")}
        var previous= -1f
        for(k in e.studioRows("life_curve",32)) {
            val age=k.num("age").toFloat()
            require(age>previous) {"Life curve ages must increase"};previous=age
            k.num("size",0.0,32.0);k.num("opacity");k.vec("tint",0.0,32.0)
        }
    }
    /** Check identities against models actually loaded at the current frame.
     * Off-screen timeline assets are resolved by name and index on native load. */
    fun validateLoaded(doc: JSONObject,snapshot: JSONObject) {
        val catalog=snapshot.optJSONObject("studio") ?: return
        if(catalog.optBoolean("truncated"))return
        val loaded=snapshot.studioRows("animation_clips").associate {it.getString("model_key") to it.getInt("model")}
        for(section in listOf("materials","poses")) {
            if(!doc.has(section))continue
            val bones=section=="poses"
            val id=if(bones)"node" else "slot"
            val entries=catalog.studioRows(if(bones)"bones" else "materials").associateBy {it.getString("model_key") to it.getInt(id)}
            for(row in doc.studioRows(section)) {
                val model=row.getString("model_key")
                if(model !in loaded)continue
                val item=entries[model to row.getInt(id)]
                require(item!=null && item.getString("name")==row.getString("name")) {"Unknown $section target on $model"}
                if(bones)require(row.optInt("ik_chain",0)<=item.getInt("max_chain")) {"IK exceeds parent joint chain"}
            }
        }
        val nodes=snapshot.studioRows("nodes")
        if(nodes.size>=4096)return
        fun mesh(a: JSONObject,collision: Boolean) {
            val model=loaded[a.getString("model_key")] ?: return
            if(a.getInt("node")<0)return
            val row=nodes.firstOrNull {it.getInt("model")==model && it.getInt("node")==a.getInt("node") && it.getString("name")==a.getString("name")}
            require(row!=null && (!collision || row.optBoolean("particle_collider"))) {"Unknown or incompatible mesh target"}
        }
        doc.optJSONObject("lighting")?.studioRows("local_lights")?.forEach {it.optJSONObject("attachment")?.let {a->mesh(a,false)}}
        doc.optJSONObject("vfx")?.studioRows("emitters")?.forEach {it.optJSONObject("collision")?.let {a->mesh(a,true)}}
    }
    fun validate(doc: JSONObject,models: Set<String>,root: File) {
        fun checkModel(o: JSONObject) {
            require(o.get("model_key") in models) {"Missing model. Detach the light or collision target before removing a copy."}
        }
        val slots=mutableSetOf<Pair<String,Int>>()
        for(m in doc.studioRows("materials",1024))with(m) {
            checkModel(m)
            require(get("name") is String && slots.add(getString("model_key") to id("slot",-1))) {"Duplicate or invalid material"}
            vec("color",0.0,1.0);vec("emissive",0.0);num("opacity");num("metallic");num("roughness")
        }
        val bones=mutableSetOf<Pair<String,Int>>()
        for(p in doc.studioRows("poses",512))with(p) {
            checkModel(p);target(0)
            require(bones.add(getString("model_key") to getInt("node"))) {"Duplicate joint"}
            val chain=if(has("ik_chain"))id("ik_chain",0,8) else 0
            for(key in listOf("limits_min","limits_max","pole"))if(has(key))vec(key,if(key=="pole")-1e6 else -180.0,if(key=="pole")1e6 else 180.0)
            if(has("limits_min") || has("limits_max")) {
                val a=getJSONArray("limits_min");val b=getJSONArray("limits_max")
                require((0..2).all {a.getDouble(it)<=b.getDouble(it)}) {"Joint min exceeds max"}
            }
            if(has("smooth"))require(get("smooth") is Boolean)
            for(key in listOf("weight","lag_strength"))if(has(key))num(key)
            if(has("lag"))num("lag",0.0,.3)
            if(has("fade"))num("fade",0.0,2.0)
            if(has("lock_from") || has("lock_until")) {
                val from=num("lock_from",0.0,7200.0);val until=num("lock_until",0.0,7200.0)
                require(chain>0 && until>from) {"Foot lock needs IK and an increasing interval"}
            }
            vec("rotation_deg");if(chain>0 || has("target"))vec("target")
            keys {vec("rotation_deg");if(chain>0 || has("target"))vec("target")}
        }
        doc.optJSONObject("lighting")?.let {l->
            l.studioRows("local_lights").forEach {it.optJSONObject("attachment")?.let(::checkModel)}
            if(l.has("environment")) {
                val file=File(root,l.getString("environment")).canonicalFile
                require(file.path.startsWith(root.canonicalPath+File.separator) && file.isFile) {"Missing project environment"}
            }
        }
        doc.optJSONObject("vfx")?.studioRows("emitters")?.forEach {it.optJSONObject("collision")?.let(::checkModel)}
    }
}
