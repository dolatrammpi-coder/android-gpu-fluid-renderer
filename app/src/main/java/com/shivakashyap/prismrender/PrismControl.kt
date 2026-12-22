package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject

/** Control wire contract. All edits use the existing version-1 layer and history. */
object PrismControl {
    private fun field(type: String)=JSONObject().put("type",type)
    private val revision=field("string").put("description","Required scene revision from scene.get; rejects stale writes")
    private fun spec(name: String,description: String,properties: JSONObject=JSONObject(),required: List<String> = emptyList())=JSONObject()
        .put("name",name).put("description",description).put("inputSchema",JSONObject().put("type","object").put("properties",properties).put("required",JSONArray(required)).put("additionalProperties",false))
    val tools: JSONArray get()=JSONArray(listOf(
        spec("scene.get","Read saved edit layer, evaluated preview catalog, studio materials and bones, effective lighting/VFX, revision and renderer status. Catalog can be stale while paused; check snapshot time/readiness."),
        spec("scene.patch","Atomic add/replace/remove JSON Pointer operations on the edit layer. One Undo. Validate before persist; apply asynchronously reloads GPU. Objects/camera/lighting/camera_track/vfx/materials/poses and other editor fields supported.",JSONObject().put("revision",revision).put("ops",field("array").put("maxItems",256).put("items",JSONObject().put("type","object").put("properties",JSONObject().put("op",field("string").put("enum",JSONArray(listOf("add","replace","remove")))).put("path",field("string")).put("value",JSONObject())).put("required",JSONArray(listOf("op","path"))).put("additionalProperties",false))),listOf("revision","ops")),
        spec("scene.validate","Dry run the same ops as scene.patch; no save/history/preview change.",JSONObject().put("revision",revision).put("ops",field("array").put("items",field("object"))),listOf("revision","ops")),
        spec("scene.select","Select stable model key and optional catalog mesh node index/name.",JSONObject().put("model_key",field("string")).put("node",field("integer")).put("name",field("string")),listOf("model_key")),
        spec("preview.screenshot","Capture a fresh GPU preview frame as PNG. Pauses playback; foreground ready editor required, no draft. Returns png_base64 and exact frame metadata. Excludes Android UI. Default fit 1024x1024.",JSONObject().put("resolution",field("string").put("enum",JSONArray(listOf("preview","1080p")))).put("max_width",field("integer")).put("max_height",field("integer"))),
        spec("preview.fullscreen","Show the GPU preview across the phone display while MCP edits continue. Preserves project aspect ratio. Exit using Back or enabled=false.",JSONObject().put("enabled",field("boolean")),listOf("enabled")),
        spec("preview.seek","Seek saved scene to project seconds; pauses playback.",JSONObject().put("seconds",field("number")),listOf("seconds")),
        spec("preview.play","Set saved-scene playback explicitly; UI must be resumed for rendering.",JSONObject().put("playing",field("boolean")),listOf("playing")),
        spec("history.undo","Undo one saved operation.",JSONObject().put("revision",revision),listOf("revision")),
        spec("history.redo","Redo one saved operation.",JSONObject().put("revision",revision),listOf("revision")),
        spec("project.save_copy","Open Android Save Copy UI. Requires user to choose destination. Does not export video."),
        spec("server.log","Read last 100 control command outcomes; no request payloads retained.")
    ))
    fun checkArguments(name: String,args: JSONObject) {
        val spec=(0 until tools.length()).map {tools.getJSONObject(it)}.firstOrNull {it.getString("name")==name} ?: error("Unknown command: $name")
        if(name=="preview.screenshot" && args.has("resolution"))require(args.getString("resolution") in setOf("preview","1080p"))
        val schema=spec.getJSONObject("inputSchema");val props=schema.getJSONObject("properties");val required=schema.getJSONArray("required")
        for(i in 0 until required.length())require(args.has(required.getString(i))) {"Missing ${required.getString(i)}"}
        for(k in args.keys()) {
            require(props.has(k)) {"Unknown argument $k"};val v=args.get(k)
            require(when(props.getJSONObject(k).getString("type")){"string"->v is String;"boolean"->v is Boolean;"number"->v is Number && (v as Number).toDouble().isFinite();"integer"->v is Number && v.toDouble()==v.toInt().toDouble();"array"->v is JSONArray;else->true}) {"Invalid argument $k"}
        }
    }
    fun patch(text: String,ops: JSONArray): String {
        require(ops.length() in 1..256) {"Use 1–256 operations"};val doc=JSONObject(text)
        val allowed=setOf("objects","camera","nodes","camera_track","effects","follow","editor_tools","physics_linked","physics_links","model_tracks","animation_clips","clip_sequences","lighting","vfx","materials","poses")
        for(i in 0 until ops.length()) {
            val op=ops.getJSONObject(i);val kind=op.getString("op");require(kind in setOf("add","replace","remove"))
            require(op.keys().asSequence().all {it in setOf("op","path","value")})
            val path=op.getString("path");require(path.startsWith("/"));val parts=path.substring(1).split('/').map {part->require(!Regex("~(?![01])").containsMatchIn(part));part.replace("~1","/").replace("~0","~")}
            require(parts.first() in allowed) {"Unsupported edit-layer path"}
            var parent: Any=doc
            fun index(a: JSONArray,k: String,append: Boolean=false): Int {if(append && k=="-")return a.length();val n=k.toIntOrNull() ?: error("Invalid array index");require(n.toString()==k && n>=0 && if(append)n<=a.length()else n<a.length());return n}
            for(k in parts.dropLast(1))parent=when(val p=parent){is JSONObject->p.get(k);is JSONArray->p.get(index(p,k));else->error("Path traverses scalar")}
            val key=parts.last();val value=if(kind=="remove")JSONObject.NULL else op.get("value")
            when(val p=parent) {
                is JSONObject->{if(kind!="add")require(p.has(key)) {"Path does not exist: $path"};if(kind=="remove")p.remove(key)else p.put(key,value)}
                is JSONArray->{val n=index(p,key,kind=="add");val rebuilt=JSONArray();for(j in 0 until p.length()){if(kind=="add" && j==n)rebuilt.put(value);if(j==n && kind!="add"){if(kind=="replace")rebuilt.put(value)}else rebuilt.put(p.get(j))};if(kind=="add" && n==p.length())rebuilt.put(value);while(p.length()>0)p.remove(p.length()-1);for(j in 0 until rebuilt.length())p.put(rebuilt.get(j))}
                else->error("Invalid parent")
            }
        }
        return doc.toString()
    }
}
