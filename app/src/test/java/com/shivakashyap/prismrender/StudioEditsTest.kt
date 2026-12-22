package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class StudioEditsTest {
    @get:Rule val temp=TemporaryFolder()
    private fun scene(): SceneEditorSession {
        val root=temp.newFolder()
        File(root,"project.json").writeText("""{"version":1,"renderAsset":"scene.glb"}""")
        return SceneEditorSession(root)
    }
    private fun surface()=JSONObject("""{"model_key":"source:0","slot":0,"name":"fabric",
        "color":[0.2,0.3,0.5],"emissive":[0,0,0],"metallic":0,"roughness":0.6,"opacity":1}""")
    private fun joint()=JSONObject("""{"model_key":"source:0","node":4,"name":"Hand",
        "rotation_deg":[0,0,20],"ik_chain":2,"target":[0,1,0],
        "keys":[{"time":0,"rotation_deg":[10,0,0],"target":[1,1,0]}]}""")

    @Test fun patchAndDuplicateKeepIndependentBindings() {
        val session=scene()
        val ops=JSONArray()
        for((path,value) in listOf("/materials" to surface(),"/poses" to joint()))
            ops.put(JSONObject().put("op","add").put("path",path).put("value",JSONArray().put(value)))
        val initial=session.serialize()
        val next=PrismControl.patch(initial,ops)
        session.validateControl(next)
        assertEquals(initial,session.serialize())
        session.applyControl(next)
        session.duplicate()
        val copy=session.modelKey(session.selected)
        for(section in listOf("materials","poses"))
            assertEquals(listOf("source:0",copy),session.extra.studioRows(section).map {it.getString("model_key")})
        val duplicate=session.serialize()
        session.removeSelectedCopy()
        assertEquals(1,session.extra.studioRows("materials").size)
        session.undo()
        assertEquals(duplicate,SceneEditorSession(session.root).serialize())
        session.redo()
        assertEquals(1,session.extra.studioRows("poses").size)
    }

    @Test fun rejectMalformedRowsBeforeSaving() {
        val s=scene();val before=s.serialize()
        fun rejected(field: String,vararg rows: JSONObject) {
            val text=JSONObject(before).put(field,JSONArray(rows.toList())).toString()
            assertTrue(runCatching {s.applyControl(text)}.isFailure)
            assertEquals(before,File(s.root,"scene_edits.json").readText())
            assertFalse(s.canUndo)
        }
        rejected("materials",surface(),surface())
        rejected("materials",surface().put("opacity",1.1))
        rejected("poses",joint().put("ik_chain",9))
        rejected("poses",joint().put("model_key","copy:gone"))
        rejected("poses",joint().apply {getJSONArray("keys").put(getJSONArray("keys").getJSONObject(0))})
    }

    @Test fun trailCurveAndMeshSurviveReopen() {
        val s=scene()
        val emitter=VfxEditor.preset("fire",0.0,3.0)
        val target=JSONObject("""{"model_key":"source:0","node":2,"name":"Emitter"}""")
        emitter.put("attachment",target.put("offset",JSONArray("[0,0,0]")).put("rotation_deg",JSONArray("[0,0,0]")))
        emitter.put("world_trail",true).put("collision",JSONObject("""{"model_key":"source:0","node":3,"name":"Floor","bounce":0.3}"""))
        for(age in listOf(1.0,0.0,1.0))
            emitter.updateKey(JSONObject("""{"age":$age,"tint":[1,1,1],"size":1,"opacity":1}"""),"life_curve","age",32)
        s.setVfxEmitter(emitter)
        val saved=SceneEditorSession(s.root).vfxRow(emitter.getString("key"))!!
        assertEquals(listOf(0.0,1.0),saved.studioRows("life_curve").map {it.getDouble("age")})
        assertTrue(saved.getBoolean("world_trail"))
        assertTrue(runCatching {s.setVfxEmitter(saved.apply {remove("attachment")})}.isFailure)
        s.undo()
        assertFalse(s.extra.has("vfx"))
    }
}
