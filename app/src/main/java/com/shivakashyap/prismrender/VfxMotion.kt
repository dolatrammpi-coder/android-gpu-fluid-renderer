package com.shivakashyap.prismrender

import org.json.JSONObject

/** Optional particle animation and stable model/node attachment metadata. */
object VfxMotion {
    fun validate(e: JSONObject) {
        fun number(o: JSONObject,k: String,lo: Double,hi: Double): Double {require(o.get(k) is Number);return o.getDouble(k).also {require(it.isFinite() && it in lo..hi) {"VFX $k must be $lo–$hi"}}}
        fun vector(o: JSONObject,k: String,n: Int,lo: Double,hi: Double) {
            val a=o.getJSONArray(k);require(a.length()==n)
            for(i in 0 until n){require(a.get(i) is Number);require(a.getDouble(i).isFinite() && a.getDouble(i) in lo..hi) {"Invalid VFX $k"}}
        }
        e.optJSONObject("attachment")?.let {a->
            val key=a.getString("model_key");require(key.toByteArray().size<=125 && (VfxEditor.sourceIndex(key)!=null || key.startsWith("copy:") && key.length>5))
            require(a.get("node") is Number && a.getDouble("node")==a.getInt("node").toDouble() && a.getInt("node") in -1..1000000)
            require(a.getString("name").toByteArray().size<=16384)
            vector(a,"offset",3,-1e6,1e6);vector(a,"rotation_deg",3,-1e6,1e6)
        }
        if(e.has("attachment"))require(e.get("attachment") is JSONObject)
        if(e.has("keys")) {
            val keys=e.getJSONArray("keys");require(keys.length()<=128) {"128 keys per emitter maximum"};var previous=-1f
            for(i in 0 until keys.length()) {
                val k=keys.getJSONObject(i);val time=number(k,"time",0.0,7200.0).toFloat();require(time>previous) {"VFX keys must have distinct increasing times"};previous=time
                number(k,"size",.001,1000.0);number(k,"intensity",0.0,1.0);vector(k,"color",4,0.0,1e6);require(k.getJSONArray("color").getDouble(3)<=1)
                vector(k,"velocity",3,-10000.0,10000.0)
            }
        }
    }
}
