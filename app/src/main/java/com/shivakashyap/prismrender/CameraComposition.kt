package com.shivakashyap.prismrender

import org.json.JSONObject
import kotlin.math.*

/** Pure camera composition on evaluated catalog centres; no persistence or tracking. */
object CameraComposition {
    private fun subtract(a: List<Double>,b: List<Double>)=(0..2).map {a[it]-b[it]}
    private fun dot(a: List<Double>,b: List<Double>)=(0..2).sumOf {a[it]*b[it]}
    private fun cross(a: List<Double>,b: List<Double>)=listOf(a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
    private fun unit(a: List<Double>): List<Double> {
        val length=sqrt(dot(a,a));require(length.isFinite() && length>1e-10) {"Cannot construct camera orientation"}
        return a.map {it/length}
    }
    private fun direction(c: SceneEditorSession.Camera)=unit(subtract(c.target,c.position))
    private fun perpendicular(up: List<Double>,forward: List<Double>)=unit((0..2).map {up[it]-forward[it]*dot(up,forward)})
    private fun point(value: List<Double>) {
        require(value.size==3 && value.all {it.isFinite() && abs(it)<=10000}) {"Target must be finite XYZ within ±10000 metres"}
    }
    private fun checked(c: SceneEditorSession.Camera)=c.also {it.validate()}
    fun roll(c: SceneEditorSession.Camera,degrees: Double): SceneEditorSession.Camera {
        c.validate();require(degrees.isFinite() && degrees in -180.0..180.0) {"Roll delta must be −180 to 180 degrees"}
        val forward=direction(c);val up=perpendicular(c.up,forward);val right=cross(forward,up)
        val angle=Math.toRadians(degrees)
        return checked(c.copy(up=(0..2).map {up[it]*cos(angle)+right[it]*sin(angle)}))
    }
    fun level(c: SceneEditorSession.Camera): SceneEditorSession.Camera {
        c.validate();val forward=direction(c);val worldUp=listOf(0.0,1.0,0.0)
        require(1-forward[1]*forward[1]>1e-8) {"Vertical view has no horizon; orbit slightly before Level horizon"}
        return checked(c.copy(up=perpendicular(worldUp,forward)))
    }
    /** Minimal rotation transports screen-up, including a deterministic opposite-view case. */
    fun aim(c: SceneEditorSession.Camera,target: List<Double>): SceneEditorSession.Camera {
        c.validate();point(target)
        val delta=subtract(target,c.position)
        require(dot(delta,delta)>=.0001) {"Target is too close to camera"}
        val forward=direction(c);val next=unit(delta);val up=perpendicular(c.up,forward)
        val axis=cross(forward,next);val cosine=dot(forward,next).coerceIn(-1.0,1.0)
        val turned=if(cosine< -1+1e-8)up else {
            val first=cross(axis,up);val second=cross(axis,first)
            (0..2).map {up[it]+first[it]+second[it]/(1+cosine)}
        }
        return checked(c.copy(target=target.toList(),up=perpendicular(turned,next)))
    }
    /** Moves camera and target together; keeps the existing orientation and lens. */
    fun recenter(c: SceneEditorSession.Camera,target: List<Double>): SceneEditorSession.Camera {
        c.validate();point(target);val shift=subtract(target,c.target)
        return checked(c.copy(position=(0..2).map {c.position[it]+shift[it]},target=target.toList()))
    }
    fun selectedTarget(snapshot: JSONObject,model: Int,node: Int,name: String?=null): List<Double> {
        require(model>=0 && node>= -1) {"Select an object in Objects first"}
        val rows=snapshot.optJSONArray("nodes") ?: error("Preview catalog is not ready")
        val row=(0 until rows.length()).map {rows.getJSONObject(it)}.firstOrNull {
            it.getInt("model")==model && (node<0 || it.getInt("node")==node)
        } ?: error("Selected mesh is not in the preview catalog; wait for preview reload")
        require(node<0 || name==null || row.optString("name")==name) {"Selection changed; select the mesh again"}
        val center=row.getJSONArray("center");require(center.length()==3)
        return (0..2).map {require(center.get(it) is Number);center.getDouble(it)}.also {point(it)}
    }
}
