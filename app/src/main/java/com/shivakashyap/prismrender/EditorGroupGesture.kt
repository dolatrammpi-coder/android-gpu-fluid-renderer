package com.shivakashyap.prismrender

import org.json.JSONObject
import kotlin.math.abs

/** Frozen, hierarchy-normalized group. No state/disk writes until session.applyGroup. */
class EditorGroupGesture(private val session: SceneEditorSession,snapshot: JSONObject,
    space: String,pivotMode: String,custom: List<Double>,snap: Double) {
    private data class Root(val target: SceneEditorSession.Target,val values: List<Double>,val frame: EditorSpatial.Frame)
    private val roots: List<Root>
    private val descendants: List<Pair<SceneEditorSession.Target,List<Double>>>
    val frame: EditorSpatial.Frame
    val primaryValues: List<Double>
    init {
        val selected=session.groupSelection.toList();require(selected.isNotEmpty() && selected.size<=128) {"Select 1–128 objects"}
        val rows=snapshot.getJSONArray("nodes")
        fun row(target: SceneEditorSession.Target): JSONObject {
            val model=session.resolve(target)
            return (0 until rows.length()).map {rows.getJSONObject(it)}.firstOrNull {
                it.getInt("model")==model && it.optBoolean("active") && (target.node<0 || it.getInt("node")==target.node && it.optString("name")==target.name)
            } ?: error("Group member is hidden/unloaded or changed; reload preview/reselect")
        }
        val catalog=selected.associateWith {row(it)}
        val normalized=selected.filter {target->
            val ancestors=if(target.node<0)emptyList() else catalog.getValue(target).getJSONArray("ancestors").let {a->(0 until a.length()).map {a.getInt(it)}}
            selected.none {other->other!=target && other.modelKey==target.modelKey && (other.node<0 || other.node in ancestors)}
        }
        val frames=normalized.map {target->EditorSpatial.frame(snapshot,session.resolve(target),target.node,target.name,space,"Origin",custom,snap)}
        val primary=frames.first()
        val shared=when(pivotMode) {
            "Custom"->custom.toList().also {require(it.size==3 && it.all {v->v.isFinite() && abs(v)<=1e6})}
            "Origin"->primary.origin
            "Centre"->{
                val included=(0 until rows.length()).map {rows.getJSONObject(it)}.filter {r->r.optBoolean("active") && normalized.any {t->
                    r.getInt("model")==session.resolve(t) && (t.node<0 || r.getInt("node")==t.node || r.getJSONArray("ancestors").let {a->(0 until a.length()).any {a.getInt(it)==t.node}})
                }}
                require(included.isNotEmpty())
                (0..2).map {axis->(included.minOf {EditorSpatial.vector(it,"world_min")[axis]}+included.maxOf {EditorSpatial.vector(it,"world_max")[axis]})*.5}
            }
            else->error("Choose a group pivot")
        }
        frame=primary.copy(pivot=shared)
        roots=normalized.mapIndexed {i,t->val entry=session.groupEntry(t);Root(t,entry.position+entry.rotation+entry.scale,frames[i].copy(pivot=shared,axes=primary.axes))}
        primaryValues=roots.first().values
        val overrides=session.extra.optJSONArray("nodes")
        descendants=if(overrides==null)emptyList() else (0 until overrides.length()).mapNotNull {i->
            val edit=overrides.getJSONObject(i);val model=edit.getInt("model");val node=edit.getInt("node")
            val target=session.target(model,node,edit.getString("name"))
            if(normalized.any {it==target})null else {
                val candidates=normalized.filter {session.resolve(it)==model}
                if(candidates.isEmpty())null else {
                    val catalogRow=(0 until rows.length()).map {rows.getJSONObject(it)}.firstOrNull {it.getInt("model")==model && it.getInt("node")==node}
                    if(catalogRow!=null)require(catalogRow.optString("name")==target.name) {"Descendant identity changed"}
                    val inherited=if(candidates.any {it.node<0})true else {
                        require(catalogRow!=null) {"Descendant is outside catalog; use whole-model selection"}
                        val ancestors=catalogRow.getJSONArray("ancestors")
                        candidates.any {candidate->(0 until ancestors.length()).any {ancestors.getInt(it)==candidate.node}}
                    }
                    if(!inherited)null else session.groupEntry(target).let {entry->target to (entry.position+entry.rotation+entry.scale)}
                }
            }
        }

    }
    val size get()=roots.size
    fun edits(mode: String,axis: Int,amount: Double): List<SceneEditorSession.GroupEdit> = roots.map {root->
        val v=if(mode=="Uniform") {
            require(amount.isFinite() && amount>0) {"Enter a positive scale factor"}
            val out=root.values.toMutableList()
            for(i in 0..2){out[i]+=(root.frame.origin[i]-frame.pivot[i])*(amount-1);out[6+i]*=amount}
            require(out.take(6).all {it.isFinite() && abs(it)<=1e6} && out.takeLast(3).all {it.isFinite() && it in .001..1000.0}) {"Group transform exceeds editor limits"}
            out
        } else EditorSpatial.transform(root.values,root.frame,mode,axis,amount)
        SceneEditorSession.GroupEdit(root.target,v)
    } + descendants.map {(target,values)->SceneEditorSession.GroupEdit(target,EditorSpatial.rebaseInherited(values,frame,mode,axis,amount))}
}
