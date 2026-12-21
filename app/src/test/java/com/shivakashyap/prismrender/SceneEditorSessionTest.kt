package com.shivakashyap.prismrender
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import org.json.JSONObject

class SceneEditorSessionTest {
    @get:Rule val temp=TemporaryFolder()
    private fun project():File {
        val root=temp.newFolder()
        File(root,"project.json").writeText("""{"version":1,"renderAsset":"assets/bed.glb","models":[{"id":"wood","path":"assets/wood.glb","transform":{"translation":[2,0,0]}}]}""")
        return root
    }
    @Test fun copyNamePreservesProjectSettings() {
        val old="""{"version":1,"name":"old","renderAsset":"scene.glb","physics":{"a":1}}"""
        val result=JSONObject(SceneEditorSession.namedManifest(old,true,"New Copy"))
        assertEquals("New Copy",result.getString("name"))
        assertEquals("scene.glb",result.getString("renderAsset"))
        assertEquals(1,result.getJSONObject("physics").getInt("a"))
        assertEquals("old",JSONObject(old).getString("name"))
    }
    @Test fun transformsHistoryAndCopyIds() {
        val root=project();val before=File(root,"project.json").readBytes()
        val s=SceneEditorSession(root);assertEquals(2,s.entries.size);s.selected=1
        s.apply(listOf(1.0,2.0,3.0),listOf(10.0,20.0,30.0),listOf(2.0,2.0,2.0))
        s.toggleVisibility();assertFalse(s.entries[1].visible)
        s.duplicate();assertEquals(3,s.entries.size);assertTrue(s.entries[2].visible)
        val id=s.entries[2].copyId;assertTrue(id.startsWith("editor_copy_"))
        s.undo();assertEquals(2,s.entries.size)
        s.redo();assertEquals(id,s.entries[2].copyId)
        val restored=SceneEditorSession(root)
        assertEquals(s.entries,restored.entries)
        assertArrayEquals(before,File(root,"project.json").readBytes())
        s.discardSession();assertEquals(2,s.entries.size);assertEquals(0.0,s.entries[1].position[0],0.0)
    }
    @Test fun rejectsInvalidTransformsWithoutBreakingHistory() {
        val s=SceneEditorSession(project());val before=s.serialize()
        for(scale in listOf(0.0,-1.0,Double.NaN,1001.0)) {
            try {s.apply(listOf(0.0,0.0,0.0),listOf(0.0,0.0,0.0),listOf(scale,1.0,1.0));fail("Accepted invalid scale")}
            catch(expected:Exception) {}
            assertEquals(before,s.serialize());assertFalse(s.canUndo)
        }
        s.apply(listOf(1.0,0.0,0.0),listOf(0.0,0.0,0.0),listOf(1.0,1.0,1.0))
        s.undo();s.toggleVisibility();assertFalse(s.canRedo)
    }
    @Test fun rejectsMalformedSidecarsAndReadsModernManifest() {
        val root=project()
        File(root,"scene_edits.json").writeText("""{"version":1,"objects":[]}""")
        try {SceneEditorSession(root);fail("Accepted truncated layer")}catch(expected:IllegalArgumentException){}
        File(root,"scene_edits.json").delete();File(root,"project.json").delete()
        File(root,"manifest.json").writeText("""{"entry_files":{"scene":"scene.json"}}""")
        File(root,"scene.json").writeText("""{"models":[{"id":"oak","path":"oak.glb"}]}""")
        assertEquals("oak",SceneEditorSession(root).sources[0].label)
    }
    @Test fun cameraAndModelsShareHistoryAndReloadWithoutChangingSource() {
        val root=project();val source=File(root,"project.json").readText()
        val s=SceneEditorSession(root)
        assertNull(s.camera)
        val c=SceneEditorSession.Camera(listOf(0.0,2.0,6.0),listOf(0.0,.5,0.0),40.0,7.0)
        s.applyCamera(c);s.duplicate();s.toggleVisibility()
        assertEquals(c,SceneEditorSession(root).camera)
        s.restoreAuthoredCamera();assertNull(s.camera)
        s.undo();assertEquals(c,s.camera);assertFalse(s.entries.last().visible)
        s.undo();assertTrue(s.entries.last().visible)
        s.undo();assertEquals(2,s.entries.size);assertEquals(c,s.camera)
        s.undo();assertNull(s.camera)
        s.redo();assertEquals(c,s.camera)
        s.applyCamera(c.copy(orthoHeight=0.0));assertFalse(s.canRedo)
        s.discardSession();assertNull(s.camera);assertFalse(s.canUndo)
        assertEquals(source,File(root,"project.json").readText())
        val layer=JSONObject(s.serialize());layer.remove("camera")
        File(root,"scene_edits.json").writeText(layer.toString())
        assertNull(SceneEditorSession(root).camera) // Existing 1.6 sidecar
    }
    @Test fun invalidCameraAndFailedWritesPreserveCameraAndHistory() {
        val root=project();val s=SceneEditorSession(root);val c=SceneEditorSession.Camera()
        for(bad in listOf(c.copy(position=c.target),c.copy(target=listOf(.6,2.0,1.5)),
            c.copy(fovDeg=Double.NaN),c.copy(fovDeg=179.0),c.copy(orthoHeight=-1.0),
            c.copy(orthoHeight=.001),c.copy(position=listOf(0.0,0.0,10001.0)))) {
            try {s.applyCamera(bad);fail("Accepted invalid camera")}catch(expected:IllegalArgumentException){}
            assertNull(s.camera);assertFalse(s.canUndo)
        }
        s.applyCamera(c)
        // A destination directory forces the atomic rename to fail on every platform.
        File(root,"scene_edits.json").delete();File(root,"scene_edits.json").mkdir()
        try {s.restoreAuthoredCamera();fail("Save should fail")}catch(expected:Exception){}
        assertEquals(c,s.camera);assertTrue(s.canUndo);assertFalse(s.canRedo)
        assertFalse(File(root,"scene_edits.json.tmp").exists())
        File(root,"scene_edits.json").delete();s.persist()
        val layer=JSONObject(s.serialize())
        layer.getJSONObject("camera").put("fov_deg","42")
        File(root,"scene_edits.json").writeText(layer.toString())
        try {SceneEditorSession(root);fail("Accepted a string lens")}catch(expected:IllegalArgumentException){}
    }
}
