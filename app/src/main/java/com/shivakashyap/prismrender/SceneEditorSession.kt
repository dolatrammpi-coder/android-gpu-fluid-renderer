package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.UUID
import java.util.ArrayDeque

/** A model/camera edit layer. Source GLBs, camera tracks and physics JSON stay intact. */
class SceneEditorSession(val root: File) {
    companion object {
        fun namedManifest(text: String, legacy: Boolean, name: String): String =
            JSONObject(text).put(if(legacy) "name" else "project_name",name).toString(2)
    }
    data class Source(val label: String, val path: String)
    data class Target(val modelKey: String,val node: Int=-1,val name: String="")
    data class GroupEdit(val target: Target,val values: List<Double>)
    val groupSelection=linkedSetOf<Target>()
    fun modelKey(index: Int)=entries[index].let {if(it.copyId.isEmpty())"source:${it.sourceIndex}" else "copy:${it.copyId}"}
    fun target(model: Int=selected,node: Int=selectedNode,name: String=selectedNodeName)=Target(modelKey(model),node,if(node<0)"" else name)
    fun resolve(target: Target): Int = entries.indices.firstOrNull {modelKey(it)==target.modelKey}
        ?: error("A group object was removed; clear/reselect the group")
    fun groupEntry(target: Target): Entry {
        val model=resolve(target)
        if(target.node<0)return entries[model]
        val rows=extra.optJSONArray("nodes") ?: JSONArray()
        for(i in 0 until rows.length()) {
            val row=rows.getJSONObject(i)
            if(row.getInt("model")==model && row.getInt("node")==target.node) {
                require(row.getString("name")==target.name) {"Group node identity changed"}
                val t=row.getJSONObject("transform")
                fun v(key: String)=(0..2).map {t.getJSONArray(key).getDouble(it)}
                return Entry(entries[model].sourceIndex,visible=row.optBoolean("visible",true),position=v("translation"),rotation=v("rotation_deg"),scale=v("scale"))
            }
        }
        return Entry(entries[model].sourceIndex)
    }
    private fun groupDocument(edits: List<GroupEdit>): JSONObject {
        require(edits.isNotEmpty() && edits.size<=4224 && edits.map {it.target}.distinct().size==edits.size) {"Select 1–128 distinct group roots"}
        val doc=JSONObject(serialize())
        val tracks=doc.optJSONArray("model_tracks") ?: JSONArray()
        val animatedModels=(0 until tracks.length()).map {tracks.getJSONObject(it)}.filter {it.optBoolean("enabled",true)}.map {it.getString("model_key")}.toSet()
        val existing=doc.optJSONArray("nodes") ?: JSONArray()
        val nodes=(0 until existing.length()).map {existing.getJSONObject(it)}.toMutableList()
        for(edit in edits) {
            val model=resolve(edit.target);val v=edit.values;require(v.size==9)
            val old=groupEntry(edit.target)
            if(v==old.position+old.rotation+old.scale)continue
            val transform=JSONObject().put("translation",JSONArray(v.take(3))).put("rotation_deg",JSONArray(v.subList(3,6))).put("scale",JSONArray(v.takeLast(3)))
            if(edit.target.node<0)require(edit.target.modelKey !in animatedModels) {"Model animation controls this model. Edit its Timeline keys or mute its track first."}
            if(edit.target.node<0)doc.getJSONArray("objects").getJSONObject(model).put("transform",transform)
            else {
                val row=nodes.firstOrNull {it.getInt("model")==model && it.getInt("node")==edit.target.node}
                if(row!=null){require(row.getString("name")==edit.target.name);row.put("transform",transform)}
                else nodes.add(JSONObject().put("model",model).put("node",edit.target.node).put("name",edit.target.name).put("visible",true).put("transform",transform))
            }
        }
        if(nodes.isNotEmpty())doc.put("nodes",JSONArray(nodes))
        decode(doc.toString());return doc
    }
    fun groupDraft(edits: List<GroupEdit>)=groupDocument(edits).put("_live_geometry",true).toString()
    fun applyGroup(edits: List<GroupEdit>): Boolean {
        val doc=groupDocument(edits);val next=decode(doc.toString())
        if(next==state)return false
        change(next);return true
    }
    fun saveEditorTools(space: String,mode: String,pivot: List<Double>) {
        val doc=extra
        val tools=JSONObject().put("space",space).put("pivot_mode",mode).put("pivot",JSONArray(pivot))
        if(doc.optJSONObject("editor_tools")?.toString()==tools.toString())return
        doc.put("editor_tools",tools);change(state.copy(extras=doc.toString()))
    }

    enum class TransformPart { ALL, POSITION, ROTATION, SCALE }
    private data class TransformValues(val position: List<Double>,val rotation: List<Double>,val scale: List<Double>)
    private var transformClipboard: TransformValues? = null
    var transformClipboardSource: String? = null
        private set
    val canPasteTransform: Boolean get() = transformClipboard!=null
    data class Entry(val sourceIndex: Int, val copyId: String = "", val visible: Boolean = true,
                     val position: List<Double> = listOf(0.0,0.0,0.0),
                     val rotation: List<Double> = listOf(0.0,0.0,0.0),
                     val scale: List<Double> = listOf(1.0,1.0,1.0), val timing: Timing? = null)
    data class Timing(val from: Double,val until: Double,val animationStart: Double) {
        fun json()=JSONObject().put("from",from).put("until",until).put("animation_start",animationStart)
        fun validate() {require(from.isFinite() && until.isFinite() && animationStart.isFinite() && from>=0 && until>from && until<=7200 && animationStart in 0.0..7200.0)}
    }
    data class Camera(val position: List<Double> = listOf(.6,.9,1.5),
                      val target: List<Double> = listOf(.3,.4,0.0),
                      val fovDeg: Double = 42.0, val orthoHeight: Double = 0.0,
                      val up: List<Double> = listOf(0.0,1.0,0.0),val near: Double=0.0,val far: Double=200.0,val aspect: Double=0.0) {
        fun json(): JSONObject = JSONObject().put("position",JSONArray(position)).put("target",JSONArray(target))
            .put("fov_deg",fovDeg).put("ortho_height",orthoHeight).put("up",JSONArray(up)).put("far",far).put("aspect",aspect)
            .apply {if(near>0)put("near",near)}
        companion object {
            fun fromJson(c: JSONObject): Camera {
                fun vector(key: String,default: List<Double>?=null): List<Double> {
                    if(!c.has(key) && default!=null)return default
                    val a=c.getJSONArray(key);require(a.length()==3)
                    return (0..2).map {require(a.get(it) is Number);a.getDouble(it)}
                }
                fun number(key: String,default: Double?=null): Double {
                    if(!c.has(key) && default!=null)return default
                    require(c.get(key) is Number);return c.getDouble(key)
                }
                return Camera(vector("position"),vector("target"),number("fov_deg"),number("ortho_height"),
                    vector("up",listOf(0.0,1.0,0.0)),number("near",0.0),number("far",200.0),number("aspect",0.0)).also {it.validate()}
            }
        }
        fun validate() {
            require(position.size==3 && target.size==3 && (position+target).all { it.isFinite() && kotlin.math.abs(it)<=10_000 }) { "Camera XYZ must be finite numbers within ±10000 metres" }
            require(fovDeg.isFinite() && fovDeg in 2.0..178.0) { "Vertical FOV must be 2–178 degrees" }
            require(orthoHeight.isFinite() && (orthoHeight==0.0 || orthoHeight in .01..1000.0)) { "Ortho height must be 0 (perspective) or 0.01–1000 metres" }
            val d=(0..2).map {(target[it].toFloat()-position[it].toFloat()).toDouble()}
            val length2=d.sumOf {it*it}
            require(up.size==3 && up.all {it.isFinite() && kotlin.math.abs(it)<=10000} && near.isFinite() && far.isFinite() && aspect.isFinite())
            val u2=up.sumOf {it*it}
            val cross=listOf(d[1]*up[2]-d[2]*up[1],d[2]*up[0]-d[0]*up[2],d[0]*up[1]-d[1]*up[0]).sumOf {it*it}
            require(length2>=.01f.toDouble()*.01f.toDouble() && u2>=1e-8 && cross>=length2*u2*1e-8) {"Invalid camera direction/up"}
            require(near>=0 && far>near && far<=1e7 && aspect in 0.0..100.0) {"Invalid camera clip/aspect"}
        }
    }
    private data class State(val entries: List<Entry>, val camera: Camera? = null,val extras: String="{}")
    val sources: List<Source>
    private var state: State
    private val undo = ArrayDeque<String>()
    private val redo = ArrayDeque<String>()
    private val initial: String
    var selected: Int = 0
        set(value) {if(field!=value){selectedNode=-1;selectedNodeName=""};field=value}
    var selectedNode: Int = -1
    var selectedNodeName: String = ""
    val extra: JSONObject get()=JSONObject(state.extras)
    val hasCameraTrack: Boolean get()=(extra.optJSONArray("camera_track")?.length() ?: 0)>0
    val selectedEntry: Entry get() {
        if(selectedNode<0)return entries[selected]
        val rows=extra.optJSONArray("nodes") ?: JSONArray()
        for(i in 0 until rows.length()) {
            val row=rows.getJSONObject(i)
            if(row.getInt("model")==selected && row.getInt("node")==selectedNode) {
                val t=row.getJSONObject("transform")
                fun v(k:String)=(0..2).map {t.getJSONArray(k).getDouble(it)}
                return Entry(entries[selected].sourceIndex,visible=row.optBoolean("visible",true),position=v("translation"),rotation=v("rotation_deg"),scale=v("scale"))
            }
        }
        return Entry(entries[selected].sourceIndex)
    }
    val entries: List<Entry> get() = state.entries
    val camera: Camera? get() = state.camera
    val canUndo get() = undo.isNotEmpty()
    val canRedo get() = redo.isNotEmpty()
    private val layer get() = File(root, "scene_edits.json")

    init {
        fun read(file: File): JSONObject {
            require(file.length() in 1..4_194_304) { "Missing or oversized editor JSON" }
            return JSONObject(file.readText())
        }
        val project = File(root,"project.json")
        val manifest = read(if(project.isFile) project else File(root,"manifest.json"))
        val models = mutableListOf<Source>()
        val document = if(project.isFile) {
            models.add(Source("Scene root",manifest.getString("renderAsset")))
            manifest
        } else {
            val files=manifest.optJSONObject("entry_files")
            val path=files?.optString("scene",files.optString("scene_json","scene.json")) ?: "scene.json"
            val scene=File(root,path).canonicalFile
            require(scene.path.startsWith(root.canonicalPath+File.separator)) { "Scene file escapes project" }
            read(scene)
        }
        val array=document.optJSONArray("models") ?: JSONArray()
        for(i in 0 until array.length()) {
            val item=array.getJSONObject(i)
            models.add(Source(item.optString("id","").ifBlank { "Model ${models.size+1}" },item.getString("path")))
        }
        require(models.isNotEmpty() && models.size<=1024) { "Editor supports 1–1024 model entries" }
        sources=models
        state=if(layer.exists()) decode(read(layer).toString()) else State(sources.indices.map { Entry(it) },extras="{\"physics_linked\":true}")
        initial=serialize()
        // New-session defaults must reach the native loader before its next frame.
        if(!layer.exists())persist()
    }
    fun label(i: Int): String {
        val e=state.entries[i];val source=sources[e.sourceIndex]
        return "${i+1}. ${source.label}${if(e.copyId.isNotEmpty()) " copy" else ""}${if(!e.visible) " (hidden)" else ""}"
    }
    fun serialize(): String = JSONObject(state.extras).put("version",1).put("objects",JSONArray().apply {
        state.entries.forEach { e -> put(JSONObject().put("source_index",e.sourceIndex).put("copy_id",e.copyId)
            .put("visible",e.visible).apply {e.timing?.let {put("timing",it.json())}}.put("transform",JSONObject()
                .put("translation",JSONArray(e.position)).put("rotation_deg",JSONArray(e.rotation)).put("scale",JSONArray(e.scale)))) }
    }).put("camera",state.camera?.json() ?: JSONObject.NULL).toString(2)
    fun validateControl(text: String) { decode(text) }
    fun applyControl(text: String) { val next=decode(text);if(JSONObject(text).toString()!=JSONObject(serialize()).toString())change(next);selected=selected.coerceAtMost(state.entries.lastIndex) }
    private fun decode(text: String): State {
        require(text.toByteArray(Charsets.UTF_8).size<=4_194_304) {"Editor layer exceeds 4 MiB"}
        val doc=JSONObject(text)
        require(doc.getInt("version")==1) { "Unsupported scene editor version" }
        val rows=doc.getJSONArray("objects")
        require(rows.length() in sources.size..1024) { "Invalid editor object count" }
        val ids=mutableSetOf<String>()
        val entries=(0 until rows.length()).map { i ->
            val row=rows.getJSONObject(i);val source=row.getInt("source_index")
            val id=row.optString("copy_id","")
            require(source in sources.indices && if(i<sources.size) source==i && id.isEmpty() else id.isNotBlank() && id.length<=120 && ids.add(id)) { "Invalid editor object source or id" }
            val t=row.getJSONObject("transform")
            fun vector(key: String, scale: Boolean=false): List<Double> {
                val a=t.getJSONArray(key);require(a.length()==3)
                return (0..2).map { a.getDouble(it).also { n ->
                    require(n.isFinite() && if(scale) n in .001..1000.0 else kotlin.math.abs(n)<=1_000_000) { "Invalid transform value" }
                } }
            }
            val timing=row.optJSONObject("timing")?.let {Timing(it.getDouble("from"),it.getDouble("until"),it.getDouble("animation_start")).also {t -> t.validate()}}
            Entry(source,id,row.optBoolean("visible",true),vector("translation"),vector("rotation_deg"),vector("scale",true),timing)
        }
        val camera=if(!doc.has("camera") || doc.isNull("camera"))null else Camera.fromJson(doc.getJSONObject("camera"))
        val extras=JSONObject()
        for(key in listOf("nodes","camera_track","effects","follow","editor_tools","physics_linked","physics_links","model_tracks","animation_clips","clip_sequences","lighting","vfx","materials","poses"))if(doc.has(key))extras.put(key,doc.get(key))
        EditorExtras.validate(extras,entries.size)
        StudioEdits.validate(extras,entries.map {if(it.copyId.isEmpty())"source:${it.sourceIndex}" else "copy:${it.copyId}"}.toSet(),root)
        extras.optJSONObject("vfx")?.optJSONArray("emitters")?.let {rows->
            val identities=entries.map {if(it.copyId.isEmpty())"source:${it.sourceIndex}" else "copy:${it.copyId}"}.toSet()
            for(i in 0 until rows.length())rows.getJSONObject(i).optJSONObject("attachment")?.let {require(it.getString("model_key") in identities) {"Detach VFX before removing its linked model"}}
        }
        ClipSequences.validate(extras,entries.map {if(it.copyId.isEmpty())"source:${it.sourceIndex}" else "copy:${it.copyId}"}.toSet())
        AnimationClips.validate(extras,entries.map {if(it.copyId.isEmpty())"source:${it.sourceIndex}" else "copy:${it.copyId}"}.toSet())
        ModelAnimation.validate(extras,entries.map {if(it.copyId.isEmpty())"source:${it.sourceIndex}" else "copy:${it.copyId}"}.toSet())
        extras.optJSONArray("physics_links")?.let {links ->
            val keys=entries.map {if(it.copyId.isEmpty())"source:${it.sourceIndex}" else "copy:${it.copyId}"}.toSet()
            for(i in 0 until links.length())require(links.getJSONObject(i).getString("model_key") in keys) {"Physics link model is missing"}
        }
        return State(entries,camera,extras.toString())
    }
    private fun change(next: State) {
        val old=serialize();val before=state
        state=next
        try { decode(serialize()); persist() } catch(error: Exception) {state=before;throw error}
        undo.addLast(old);redo.clear();trimHistory()
    }
    fun apply(position: List<Double>, rotation: List<Double>, scale: List<Double>) {
        if(selectedNode>=0) {
            val doc=extra;val rows=doc.optJSONArray("nodes") ?: JSONArray();val next=JSONArray()
            for(i in 0 until rows.length()){val r=rows.getJSONObject(i);if(r.getInt("model")!=selected || r.getInt("node")!=selectedNode)next.put(r)}
            val e=selectedEntry
            next.put(JSONObject().put("model",selected).put("node",selectedNode).put("name",selectedNodeName).put("visible",e.visible)
                .put("transform",JSONObject().put("translation",JSONArray(position)).put("rotation_deg",JSONArray(rotation)).put("scale",JSONArray(scale))))
            doc.put("nodes",next);change(state.copy(extras=doc.toString()));return
        }
        require(!hasModelAnimation()) {"Model animation controls this model. Edit its Timeline keys or mute the track first."}
        val e=state.entries[selected].copy(position=position,rotation=rotation,scale=scale)
        if(e!=state.entries[selected])change(state.copy(entries=state.entries.toMutableList().also { it[selected]=e }))
    }
    /** Value clipboard for saved offsets only; never stores object identity or draft state. */
    fun copySelectedTransform() {
        val entry=selectedEntry
        transformClipboard=TransformValues(entry.position.toList(),entry.rotation.toList(),entry.scale.toList())
        transformClipboardSource=label(selected)+if(selectedNode>=0) " • node $selectedNode: $selectedNodeName" else " • whole model"
    }
    fun pasteTransform(part: TransformPart): Boolean =
        applyTransformPart(transformClipboard ?: error("Copy a saved transform first"),part)
    fun resetTransform(part: TransformPart): Boolean =
        applyTransformPart(TransformValues(listOf(0.0,0.0,0.0),listOf(0.0,0.0,0.0),listOf(1.0,1.0,1.0)),part)
    private fun applyTransformPart(value: TransformValues,part: TransformPart): Boolean {
        val old=selectedEntry
        val position=if(part==TransformPart.ALL || part==TransformPart.POSITION)value.position else old.position
        val rotation=if(part==TransformPart.ALL || part==TransformPart.ROTATION)value.rotation else old.rotation
        val scale=if(part==TransformPart.ALL || part==TransformPart.SCALE)value.scale else old.scale
        if(position==old.position && rotation==old.rotation && scale==old.scale)return false
        apply(position,rotation,scale)
        return true
    }
    fun applyCamera(camera: Camera) {
        camera.validate()
        val doc=extra;doc.remove("camera_track");doc.remove("follow")
        if(camera!=state.camera || hasCameraTrack || extra.has("follow"))change(state.copy(camera=camera,extras=doc.toString()))
    }
    fun restoreAuthoredCamera() {
        val doc=extra;doc.remove("camera_track");doc.remove("follow")
        if(state.camera!=null || hasCameraTrack || extra.has("follow"))change(state.copy(camera=null,extras=doc.toString()))
    }
    fun toggleVisibility() {
        if(selectedNode<0)change(state.copy(entries=state.entries.toMutableList().also {it[selected]=it[selected].copy(visible=!it[selected].visible)}))
        else {
            val e=selectedEntry;val doc=extra;val rows=doc.optJSONArray("nodes") ?: JSONArray();val next=JSONArray()
            for(i in 0 until rows.length()){val row=rows.getJSONObject(i);if(row.getInt("model")!=selected || row.getInt("node")!=selectedNode)next.put(row)}
            next.put(JSONObject().put("model",selected).put("node",selectedNode).put("name",selectedNodeName).put("visible",!e.visible)
                .put("transform",JSONObject().put("translation",JSONArray(e.position)).put("rotation_deg",JSONArray(e.rotation)).put("scale",JSONArray(e.scale))))
            doc.put("nodes",next);change(state.copy(extras=doc.toString()))
        }
    }
    fun duplicate() {
        require(selectedNode<0) {"Switch to whole model to duplicate"}
        require(state.entries.size<1024) { "Editor object limit reached" }
        val copy=state.entries[selected].copy(copyId="editor_copy_"+UUID.randomUUID().toString(),visible=true)
        val doc=extra
        for(field in listOf("poses","materials")) {
            val rows=doc.studioRows(field)
            doc.putRows(field,rows+rows.filter {it.getString("model_key")==modelKey(selected)}.map {
                JSONObject(it.toString()).put("model_key","copy:${copy.copyId}")
            })
        }
        modelSequence()?.let {sequence ->
            val rows=doc.optJSONArray("clip_sequences") ?: JSONArray()
            rows.put(JSONObject(sequence.toString()).put("model_key","copy:${copy.copyId}"));doc.put("clip_sequences",rows)
        }
        modelClip()?.let {clip ->
            val rows=doc.optJSONArray("animation_clips") ?: JSONArray()
            rows.put(JSONObject(clip.toString()).put("model_key","copy:${copy.copyId}"));doc.put("animation_clips",rows)
        }
        modelTrack()?.let {track ->
            val rows=doc.optJSONArray("model_tracks") ?: JSONArray()
            rows.put(JSONObject(track.toString()).put("model_key","copy:${copy.copyId}"));doc.put("model_tracks",rows)
        }
        change(state.copy(entries=state.entries+copy,extras=doc.toString()))
        selected=state.entries.lastIndex
    }
    fun editExtra(block: (JSONObject)->Unit) {val doc=extra;block(doc);change(state.copy(extras=doc.toString()))}
    fun setPhysicsLinked(enabled: Boolean) {
        if(extra.optBoolean("physics_linked",false)!=enabled)editExtra {it.put("physics_linked",enabled)}
    }
    fun linkPhysics(kind: String,index: Int,environment: Boolean=false,motion: Boolean=false) {
        require(kind in setOf("body","collider") && index>=0)
        val key=modelKey(selected)
        editExtra {doc ->
            val old=doc.optJSONArray("physics_links") ?: JSONArray()
            val next=JSONArray()
            for(i in 0 until old.length()) {
                val row=old.getJSONObject(i)
                if(row.getString("kind")!=kind || row.getInt("index")!=index)next.put(row)
            }
            next.put(JSONObject().put("kind",kind).put("index",index).put("model_key",key).apply {
                if(kind=="body"){put("environment",environment);put("motion",motion)}
            })
            doc.put("physics_linked",true).put("physics_links",next)
        }
    }
    fun restorePhysicsLink(kind: String,index: Int) {
        val old=extra.optJSONArray("physics_links") ?: return
        val next=JSONArray()
        for(i in 0 until old.length()) {
            val row=old.getJSONObject(i)
            if(row.getString("kind")!=kind || row.getInt("index")!=index)next.put(row)
        }
        if(next.length()!=old.length())editExtra {it.put("physics_links",next)}
    }
    fun removeSelectedCopy() {
        require(selectedNode<0) {"Switch to whole model to remove a copy"}
        require(selected in sources.size until entries.size && entries[selected].copyId.isNotBlank()) {"Only editor copies can be removed; use Hide for source models"}
        val removed=selected;val doc=extra
        for(field in listOf("poses","materials"))doc.putRows(field,doc.studioRows(field).filter {it.getString("model_key")!=modelKey(removed)})
        doc.optJSONArray("clip_sequences")?.let {tracks ->
            val kept=JSONArray()
            for(i in 0 until tracks.length())if(tracks.getJSONObject(i).getString("model_key")!=modelKey(removed))kept.put(tracks.getJSONObject(i))
            if(kept.length()==0)doc.remove("clip_sequences")else doc.put("clip_sequences",kept)
        }
        doc.optJSONArray("animation_clips")?.let {clips ->
            val kept=JSONArray()
            for(i in 0 until clips.length())if(clips.getJSONObject(i).getString("model_key")!=modelKey(removed))kept.put(clips.getJSONObject(i))
            if(kept.length()==0)doc.remove("animation_clips")else doc.put("animation_clips",kept)
        }
        doc.optJSONArray("model_tracks")?.let {tracks ->
            val kept=JSONArray()
            for(i in 0 until tracks.length())if(tracks.getJSONObject(i).getString("model_key")!=modelKey(removed))kept.put(tracks.getJSONObject(i))
            if(kept.length()==0)doc.remove("model_tracks")else doc.put("model_tracks",kept)
        }
        doc.optJSONArray("physics_links")?.let {links ->
            val kept=JSONArray()
            for(i in 0 until links.length()) {
                val link=links.getJSONObject(i)
                if(link.getString("model_key")!=modelKey(removed))kept.put(link)
            }
            doc.put("physics_links",kept)
        }
        doc.optJSONArray("nodes")?.let {rows ->
            val kept=JSONArray()
            for(i in 0 until rows.length()) {
                val row=rows.getJSONObject(i);val model=row.getInt("model")
                if(model==removed)continue
                if(model>removed)row.put("model",model-1)
                kept.put(row)
            }
            if(kept.length()==0)doc.remove("nodes")else doc.put("nodes",kept)
        }
        doc.optJSONObject("follow")?.let {follow ->
            val model=follow.getInt("model")
            if(model==removed)doc.remove("follow")else if(model>removed)follow.put("model",model-1)
            Unit
        }
        change(state.copy(entries=entries.filterIndexed {index,_->index!=removed},extras=doc.toString()))
        selected=removed.coerceAtMost(entries.lastIndex)
    }
    fun setTiming(timing: Timing) {timing.validate();change(state.copy(entries=entries.toMutableList().also {it[selected]=it[selected].copy(timing=timing)}))}
    fun restoreModelTiming(): Boolean {
        if(entries[selected].timing==null)return false
        change(state.copy(entries=entries.toMutableList().also {it[selected]=it[selected].copy(timing=null)}))
        return true
    }
    fun restoreEffectTiming(index: Int): Boolean {
        require(index>=0) {"Select a particle effect"}
        val doc=extra;val rows=doc.optJSONArray("effects") ?: return false
        val kept=(0 until rows.length()).map {rows.getJSONObject(it)}.filter {it.getInt("index")!=index}
        if(kept.size==rows.length())return false
        if(kept.isEmpty())doc.remove("effects")else doc.put("effects",JSONArray(kept))
        change(state.copy(extras=doc.toString()));return true
    }
    fun follow(camera: Camera,model: Int,node: Int) {
        camera.validate();val doc=extra;doc.remove("camera_track");doc.put("follow",JSONObject().put("model",model).put("node",node))
        change(state.copy(camera=camera,extras=doc.toString()))
    }
    fun setCameraKey(time: Double,camera: Camera,easing: String) {
        camera.validate();require(time.isFinite() && time in 0.0..7200.0)
        require(easing in setOf("smooth","linear","cut"))
        editExtra {doc ->
            val rows=doc.optJSONArray("camera_track") ?: JSONArray()
            val keys=(0 until rows.length()).map {rows.getJSONObject(it)}.filter {kotlin.math.abs(it.getDouble("time")-time)>.0001}.toMutableList()
            keys.add(camera.json().put("time",time).put("easing",easing));keys.sortBy {it.getDouble("time")}
            require(keys.size<=512);doc.put("camera_track",JSONArray(keys));doc.remove("follow")
        }
    }
    fun removeCameraKey(time: Double) {editExtra {doc ->val rows=doc.optJSONArray("camera_track") ?: JSONArray();doc.put("camera_track",JSONArray((0 until rows.length()).map {rows.getJSONObject(it)}.filter {kotlin.math.abs(it.getDouble("time")-time)>.0001}))}}
    /** Move/copy a stored key without reading camera fields or replacing another shot. */
    fun relocateCameraKey(sourceTime: Double,destinationTime: Double,copy: Boolean=false) {
        require(sourceTime.isFinite() && destinationTime.isFinite() && destinationTime in 0.0..7200.0) {"Invalid camera key time"}
        val doc=extra;val rows=doc.optJSONArray("camera_track") ?: error("No camera keys")
        val keys=(0 until rows.length()).map {rows.getJSONObject(it)}.toMutableList()
        val index=keys.indexOfFirst {kotlin.math.abs(it.getDouble("time")-sourceTime)<=.0001}
        require(index>=0) {"Selected camera key no longer exists"}
        if(!copy && kotlin.math.abs(keys[index].getDouble("time")-destinationTime)<=.0001)return
        require(keys.none {kotlin.math.abs(it.getDouble("time")-destinationTime)<=.0001}) {"A camera key already exists at that time"}
        require(!copy || keys.size<512) {"Camera key limit reached"}
        val moved=JSONObject(keys[index].toString()).put("time",destinationTime)
        if(!copy)keys.removeAt(index)
        keys.add(moved);keys.sortBy {it.getDouble("time")}
        doc.put("camera_track",JSONArray(keys));change(state.copy(extras=doc.toString()))
    }
    /** Retimes a closed range as one transaction; moving keys vacate their old times. */
    fun relocateCameraRange(from: Double,until: Double,offset: Double,duration: Double,copy: Boolean=false): Int {
        require(duration.isFinite() && duration>0 && duration<=7200) {"Invalid project duration"}
        require(from.isFinite() && until.isFinite() && from>=0 && until>=from && until<=duration && offset.isFinite()) {"Enter a valid camera range and signed offset"}
        val doc=extra;val rows=doc.optJSONArray("camera_track") ?: error("No camera keys")
        val keys=(0 until rows.length()).map {rows.getJSONObject(it)}
        val picked=keys.filter {it.getDouble("time") in from..until}
        require(picked.isNotEmpty()) {"No camera keys inside range"}
        if(!copy && offset==0.0)return 0
        require(!copy || keys.size+picked.size<=512) {"Camera key limit reached"}
        val shifted=picked.map {key ->
            val time=key.getDouble("time")+offset
            require(time.isFinite() && time in 0.0..duration) {"Shifted camera keys must stay inside project duration"}
            JSONObject(key.toString()).put("time",time)
        }
        val retained=if(copy)keys else keys.filter {it.getDouble("time") !in from..until}
        val result=(retained+shifted).sortedBy {it.getDouble("time")}
        require(result.zipWithNext().all {(a,b)->b.getDouble("time")-a.getDouble("time")>.0001}) {"Camera keys would overlap (0.0001 s tolerance)"}
        doc.put("camera_track",JSONArray(result));change(state.copy(extras=doc.toString()))
        return picked.size
    }
    fun draft(position: List<Double>?=null,rotation: List<Double>?=null,scale: List<Double>?=null,camera: Camera?=null): String {
        // Draft construction is pure: use a JSON patch, never mutate disk/history.
        val doc=JSONObject(serialize()).put("_live_geometry",position!=null)
        if(camera!=null){camera.validate();doc.put("camera",camera.json());doc.remove("camera_track");doc.remove("follow")}
        if(position!=null && rotation!=null && scale!=null) {
            require(position.size==3 && rotation.size==3 && scale.size==3)
            val transform=JSONObject().put("translation",JSONArray(position)).put("rotation_deg",JSONArray(rotation)).put("scale",JSONArray(scale))
            if(selectedNode<0) {
                require(!hasModelAnimation()) {"Model animation is active. Edit Timeline keys or mute the track first."}
                doc.getJSONArray("objects").getJSONObject(selected).put("transform",transform)
            }
            else {
                val rows=doc.optJSONArray("nodes") ?: JSONArray();val next=JSONArray()
                for(i in 0 until rows.length()){val item=rows.getJSONObject(i);if(item.getInt("model")!=selected || item.getInt("node")!=selectedNode)next.put(item)}
                next.put(JSONObject().put("model",selected).put("node",selectedNode).put("name",selectedNodeName).put("visible",selectedEntry.visible).put("transform",transform));doc.put("nodes",next)
            }
        }
        decode(doc.toString());return doc.toString()
    }
    private fun trimHistory() {
        fun bytes()=(undo.sumOf {it.length.toLong()*2}+redo.sumOf {it.length.toLong()*2})
        while(undo.size+redo.size>50 || bytes()>32L*1024*1024) {
            if(undo.isNotEmpty())undo.removeFirst()else if(redo.isNotEmpty())redo.removeFirst()else break
        }
    }
    private fun restore(from: ArrayDeque<String>, to: ArrayDeque<String>) {
        if(from.isEmpty())return
        val before=serialize();val text=from.peekLast()
        val old=state;state=decode(text)
        try {persist()}catch(error:Exception){state=old;throw error}
        from.removeLast();to.addLast(before);trimHistory();selected=selected.coerceAtMost(state.entries.lastIndex)
    }
    fun undo()=restore(undo,redo)
    fun redo()=restore(redo,undo)
    fun discardSession() {
        val old=state;state=decode(initial)
        try {persist()}catch(error:Exception){state=old;throw error}
        undo.clear();redo.clear();selected=selected.coerceAtMost(state.entries.lastIndex)
    }
    fun persist() {
        val temp=File(root,"scene_edits.json.tmp")
        try {
            val data=serialize().toByteArray(Charsets.UTF_8)
            require(data.size<=4_194_304) {"Editor layer exceeds 4 MiB"}
            temp.outputStream().use { it.write(data);it.fd.sync() }
            require(temp.renameTo(layer)) { "Cannot save editor changes" }
        } finally {temp.delete()}
    }
}

