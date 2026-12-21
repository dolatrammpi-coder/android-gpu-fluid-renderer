package com.shivakashyap.prismrender

import java.io.File
import org.json.JSONObject
import org.json.JSONArray

/** Invoked by run_spatial_interop.sh after native fixture rendering and JVM compilation. */
object EditorSpatialInterop {
    @JvmStatic fun main(args: Array<String>) {
        val root=File(args[0]);val snapshot=JSONObject(File(root,"suite_base_0.json").readText())
        val rows=snapshot.getJSONArray("nodes")
        val target=(0 until rows.length()).map {rows.getJSONObject(it)}.first {it.getInt("node")==1 && it.optBoolean("editable")}
        for(node in listOf(-1,1))for(operation in listOf("origin_rotate","centre_rotate","custom_rotate","centre_scale","local_move")) {
            val name="spatial_${node}_$operation";val dest=File(root,name)
            File(root,"suite_base").copyRecursively(dest,overwrite=true)
            File(dest,"scene_edits.json").delete()
            val session=SceneEditorSession(dest);session.selectedNode=node;session.selectedNodeName=if(node<0)"" else target.getString("name")
            val frame=EditorSpatial.frame(snapshot,0,node,session.selectedNodeName,if(operation=="local_move")"Local" else "World",
                if(operation.startsWith("centre_"))"Centre" else if(operation=="custom_rotate")"Custom" else "Origin",listOf(1.3,-.7,.4),0.0)
            val initial=session.selectedEntry.let {it.position+it.rotation+it.scale}
            val next=EditorSpatial.transform(initial,frame,if(operation=="local_move")"Move" else if(operation=="centre_scale")"Scale" else "Rotate",if(operation in listOf("local_move","centre_scale"))0 else 2,if(operation=="local_move").5 else if(operation=="centre_scale")2.0 else 90.0)
            session.apply(next.take(3),next.subList(3,6),next.takeLast(3))
            val old=EditorSpatial.vector(target,"world_matrix",16)
            // Independent expected world transform: translate in the captured local direction,
            // or rotate each world point by 90 degrees about the captured world pivot.
            val expected=old.toMutableList()
            for(c in 0..3) {
                val x=old[c*4];val y=old[c*4+1];val w=old[c*4+3]
                if(operation=="local_move")for(r in 0..2)expected[c*4+r]=old[c*4+r]+frame.axes[0][r]*.5*w
                else if(operation=="centre_scale")expected[c*4]=frame.pivot[0]*w+2*(x-frame.pivot[0]*w)
                else {
                    expected[c*4]=frame.pivot[0]*w-(y-frame.pivot[1]*w)
                    expected[c*4+1]=frame.pivot[1]*w+(x-frame.pivot[0]*w)
                }
            }
            File(root,"${name}_expected.json").writeText(JSONObject().put("matrix",JSONArray(expected)).toString())
            // Actual catalog-derived ray picking and pivot projection must agree at the fixture centre.
            val screen=EditorSpatial.project(frame.projection,EditorSpatial.vector(target,"center"))
            check(EditorSpatial.hits(snapshot,screen[0],screen[1]).isNotEmpty())
        }
        println("PASS: real-catalog ray hits and ten Kotlin spatial sidecars generated")
    }
}
