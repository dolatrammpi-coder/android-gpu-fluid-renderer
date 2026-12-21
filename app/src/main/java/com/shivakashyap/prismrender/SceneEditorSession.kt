package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.UUID
import java.util.ArrayDeque

/** A model-level edit layer. Source GLBs, cameras and physics JSON stay intact. */
class SceneEditorSession(val root: File) {
    companion object {
        fun namedManifest(text: String, legacy: Boolean, name: String): String =
            JSONObject(text).put(if(legacy) "name" else "project_name",name).toString(2)
    }
    data class Source(val label: String, val path: String)
    data class Entry(val sourceIndex: Int, val copyId: String = "", val visible: Boolean = true,
                     val position: List<Double> = listOf(0.0,0.0,0.0),
                     val rotation: List<Double> = listOf(0.0,0.0,0.0),
                     val scale: List<Double> = listOf(1.0,1.0,1.0))
    val sources: List<Source>
    private var state: List<Entry>
    private val undo = ArrayDeque<String>()
    private val redo = ArrayDeque<String>()
    private val initial: String
    var selected: Int = 0
    val entries: List<Entry> get() = state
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
        state=if(layer.exists()) decode(read(layer).toString()) else sources.indices.map { Entry(it) }
        initial=serialize()
    }
    fun label(i: Int): String {
        val e=state[i];val source=sources[e.sourceIndex]
        return "${i+1}. ${source.label}${if(e.copyId.isNotEmpty()) " copy" else ""}${if(!e.visible) " (hidden)" else ""}"
    }
    fun serialize(): String = JSONObject().put("version",1).put("objects",JSONArray().apply {
        state.forEach { e -> put(JSONObject().put("source_index",e.sourceIndex).put("copy_id",e.copyId)
            .put("visible",e.visible).put("transform",JSONObject()
                .put("translation",JSONArray(e.position)).put("rotation_deg",JSONArray(e.rotation)).put("scale",JSONArray(e.scale)))) }
    }).toString(2)
    private fun decode(text: String): List<Entry> {
        val doc=JSONObject(text)
        require(doc.getInt("version")==1) { "Unsupported scene editor version" }
        val rows=doc.getJSONArray("objects")
        require(rows.length() in sources.size..1024) { "Invalid editor object count" }
        val ids=mutableSetOf<String>()
        return (0 until rows.length()).map { i ->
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
            Entry(source,id,row.optBoolean("visible",true),vector("translation"),vector("rotation_deg"),vector("scale",true))
        }
    }
    private fun change(next: List<Entry>) {
        val old=serialize();val before=state
        state=next
        try { decode(serialize()); persist() } catch(error: Exception) {state=before;throw error}
        undo.addLast(old);while(undo.size>50)undo.removeFirst();redo.clear()
    }
    fun apply(position: List<Double>, rotation: List<Double>, scale: List<Double>) {
        val e=state[selected].copy(position=position,rotation=rotation,scale=scale)
        if(e!=state[selected])change(state.toMutableList().also { it[selected]=e })
    }
    fun toggleVisibility() = change(state.toMutableList().also { it[selected]=it[selected].copy(visible=!it[selected].visible) })
    fun duplicate() {
        require(state.size<1024) { "Editor object limit reached" }
        change(state+state[selected].copy(copyId="editor_copy_"+UUID.randomUUID().toString(),visible=true))
        selected=state.lastIndex
    }
    private fun restore(from: ArrayDeque<String>, to: ArrayDeque<String>) {
        if(from.isEmpty())return
        val before=serialize();val text=from.peekLast()
        val old=state;state=decode(text)
        try {persist()}catch(error:Exception){state=old;throw error}
        from.removeLast();to.addLast(before);selected=selected.coerceAtMost(state.lastIndex)
    }
    fun undo()=restore(undo,redo)
    fun redo()=restore(redo,undo)
    fun discardSession() {
        val old=state;state=decode(initial)
        try {persist()}catch(error:Exception){state=old;throw error}
        undo.clear();redo.clear();selected=selected.coerceAtMost(state.lastIndex)
    }
    fun persist() {
        val temp=File(root,"scene_edits.json.tmp")
        try {
            temp.outputStream().use { it.write(serialize().toByteArray(Charsets.UTF_8));it.fd.sync() }
            require(temp.renameTo(layer)) { "Cannot save editor changes" }
        } finally {temp.delete()}
    }
}
