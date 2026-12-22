package com.shivakashyap.prismrender

import org.junit.Assert.*
import org.junit.Test
import org.junit.Rule
import org.junit.rules.TemporaryFolder
import org.json.JSONObject
import org.json.JSONArray
import java.io.File

class EditorSuiteTest {
    @Test fun removeCopyRemapsNodesAndFollowAndRetainsHistory() {
        val s=session();s.duplicate();val removedId=s.entries[1].copyId
        s.selectedNode=2;s.selectedNodeName="removed";s.toggleVisibility();s.selectedNode=-1
        s.duplicate();val retainedId=s.entries[2].copyId
        s.selectedNode=3;s.selectedNodeName="retained"
        s.apply(listOf(2.0,0.0,0.0),listOf(0.0,0.0,0.0),listOf(1.0,1.0,1.0));s.selectedNode=-1
        s.follow(SceneEditorSession.Camera(),2,3)
        s.editExtra {it.put("effects",JSONArray().put(JSONObject().put("index",0).put("from",0.0).put("until",1.0).put("enabled",false)))}
        val before=s.serialize();s.selected=1;s.removeSelectedCopy()
        assertEquals(2,s.entries.size);assertEquals(retainedId,s.entries[1].copyId)
        val node=s.extra.getJSONArray("nodes");assertEquals(1,node.length())
        assertEquals(1,node.getJSONObject(0).getInt("model"));assertEquals("retained",node.getJSONObject(0).getString("name"))
        assertEquals(1,s.extra.getJSONObject("follow").getInt("model"));assertTrue(s.extra.has("effects"))
        assertEquals(s.serialize(),SceneEditorSession(s.root).serialize())
        s.undo();assertEquals(before,s.serialize());assertEquals(removedId,s.entries[1].copyId)
        s.redo();assertEquals(retainedId,s.entries[1].copyId)
        s.selected=1;s.removeSelectedCopy();assertEquals(1,s.entries.size)
        assertFalse(s.extra.has("nodes"));assertFalse(s.extra.has("follow"));assertNotNull(s.camera)
        assertEquals(0,s.selected);s.undo();assertTrue(s.extra.has("follow"))
    }
    @Test fun removeCopyGuardsSourceAndNodesAndRollsBackOnWriteFailure() {
        val s=session();val initial=s.serialize()
        try{s.removeSelectedCopy();fail("Source removed")}catch(expected:IllegalArgumentException){}
        assertEquals(initial,s.serialize());assertFalse(s.canUndo)
        s.duplicate();s.selectedNode=0
        try{s.removeSelectedCopy();fail("Node removed")}catch(expected:IllegalArgumentException){}
        s.selectedNode=-1;val before=s.serialize()
        // A blocked temp path forces atomic persistence to fail before the saved layer changes.
        val blocked=File(s.root,"scene_edits.json.tmp");assertTrue(blocked.mkdir())
        File(blocked,"block").writeText("private test")
        try{s.removeSelectedCopy();fail("Write failure ignored")}catch(expected:java.io.IOException){}
        assertEquals(before,s.serialize());assertEquals(1,s.selected)
        assertEquals(before,File(s.root,"scene_edits.json").readText())
        assertTrue(File(blocked,"block").delete());assertTrue(blocked.delete())
        s.undo();assertEquals(initial,s.serialize())
    }
    @Test fun restoreTrackOverridesIsSelectivePersistentAndUndoable() {
        val s=session();val timing=SceneEditorSession.Timing(.2,1.5,.4)
        s.apply(listOf(1.0,0.0,0.0),listOf(0.0,0.0,0.0),listOf(1.0,1.0,1.0))
        s.setTiming(timing);s.duplicate();s.selected=0
        s.setCameraKey(0.0,SceneEditorSession.Camera(),"cut")
        s.editExtra {it.put("effects",JSONArray().put(JSONObject().put("index",0).put("from",.1).put("until",1.0).put("enabled",false))
            .put(JSONObject().put("index",1).put("from",.2).put("until",1.2).put("enabled",true)))}
        val before=s.serialize()
        assertTrue(s.restoreModelTiming());assertNull(s.entries[0].timing)
        assertEquals(timing,s.entries[1].timing);assertEquals(1.0,s.entries[0].position[0],0.0)
        assertTrue(s.hasCameraTrack);assertEquals(2,s.extra.getJSONArray("effects").length())
        s.undo();assertEquals(before,s.serialize());s.redo()
        assertTrue(s.restoreEffectTiming(0));val remaining=s.extra.getJSONArray("effects")
        assertEquals(1,remaining.length());assertEquals(1,remaining.getJSONObject(0).getInt("index"))
        assertEquals(s.serialize(),SceneEditorSession(s.root).serialize())
        s.undo();assertFalse(s.extra.getJSONArray("effects").getJSONObject(0).getBoolean("enabled"))
        s.redo();assertTrue(s.restoreEffectTiming(1));assertFalse(s.extra.has("effects"))
    }
    @Test fun restoreUnchangedTrackDoesNotWriteOrConsumeHistory() {
        val s=session()
        assertFalse(s.restoreModelTiming());assertFalse(s.restoreEffectTiming(0))
        assertFalse(s.canUndo);assertEquals(s.serialize(),File(s.root,"scene_edits.json").readText())
        s.setTiming(SceneEditorSession.Timing(0.0,1.0,0.0));assertTrue(s.restoreModelTiming())
        assertFalse(s.restoreModelTiming());assertFalse(s.restoreEffectTiming(99))
        s.undo();assertNotNull(s.entries[0].timing)
        val before=s.serialize()
        try{s.restoreEffectTiming(-1);fail("Negative track")}catch(expected:IllegalArgumentException){}
        assertEquals(before,s.serialize())
    }
    @Test fun cameraKeyMoveCopyPreservesStoredShotAndHistory() {
        val s=session()
        val c=SceneEditorSession.Camera(up=listOf(1.0,1.0,0.0),near=.02,far=777.0,aspect=.5625)
        s.setCameraKey(1.0,c,"linear");s.setCameraKey(4.0,c.copy(fovDeg=65.0),"cut")
        val before=s.serialize();s.relocateCameraKey(1.0,5.0)
        var rows=s.extra.getJSONArray("camera_track")
        assertEquals(2,rows.length());assertEquals(4.0,rows.getJSONObject(0).getDouble("time"),0.0)
        assertEquals(c,SceneEditorSession.Camera.fromJson(rows.getJSONObject(1)))
        assertEquals("linear",rows.getJSONObject(1).getString("easing"))
        s.undo();assertEquals(before,s.serialize());s.redo()
        s.relocateCameraKey(5.0,0.0,true);rows=s.extra.getJSONArray("camera_track")
        assertEquals(3,rows.length());assertEquals(c,SceneEditorSession.Camera.fromJson(rows.getJSONObject(0)))
        assertEquals(s.serialize(),SceneEditorSession(s.root).serialize())
        s.undo();assertEquals(2,s.extra.getJSONArray("camera_track").length())
    }
    @Test fun cameraKeyRetimingRejectsConflictsAndLimitWithoutHistoryChanges() {
        val s=session();s.setCameraKey(1.0,SceneEditorSession.Camera(),"smooth")
        s.editExtra {it.getJSONArray("camera_track").getJSONObject(0).put("cut",true).put("legacy_note","keep")}
        s.relocateCameraKey(1.0,2.0,true)
        assertTrue(s.extra.getJSONArray("camera_track").getJSONObject(1).getBoolean("cut"))
        assertEquals("keep",s.extra.getJSONArray("camera_track").getJSONObject(1).getString("legacy_note"))
        val before=s.serialize();val bytes=File(s.root,"scene_edits.json").readText()
        for((source,dest,copy) in listOf(Triple(1.0,2.0,false),Triple(1.0,2.00001,true),Triple(9.0,3.0,false),Triple(1.0,-1.0,false),Triple(1.0,Double.NaN,false))) {
            try{s.relocateCameraKey(source,dest,copy);fail("Invalid relocation accepted")}catch(expected:IllegalArgumentException){}
            assertEquals(before,s.serialize());assertEquals(bytes,File(s.root,"scene_edits.json").readText())
        }
        s.relocateCameraKey(1.0,1.0);s.undo()
        assertEquals(1,s.extra.getJSONArray("camera_track").length()) // no extra no-op/failed history
        s.editExtra {it.put("camera_track",JSONArray().apply {repeat(512){i->put(SceneEditorSession.Camera().json().put("time",i))}})}
        val full=s.serialize()
        try{s.relocateCameraKey(1.0,600.0,true);fail("Key cap exceeded")}catch(expected:IllegalArgumentException){}
        assertEquals(full,s.serialize());s.relocateCameraKey(1.0,600.0)
        assertEquals(512,s.extra.getJSONArray("camera_track").length())
    }
    @Test fun singleAxisSnapPreservesOtherValuesAndUndo() {
        val input=listOf(.26,.37,-.42,7.2,14.4,-8.8,1.08,.97,2.02)
        for(mode in listOf("Move","Rotate","Scale"))for(axis in 0..2) {
            val offset=listOf("Move","Rotate","Scale").indexOf(mode)*3
            val out=EditorPrecision.snap(input,mode,EditorPrecision.presets[1],axis)
            for(i in input.indices)if(i!=offset+axis)assertEquals(input[i],out[i],0.0)
        }
        try {EditorPrecision.snap(input,"Move",EditorPrecision.presets[0],3);fail("Invalid axis")}
        catch(expected:IllegalArgumentException){}
        val s=session();s.apply(input.take(3),input.slice(3..5),input.takeLast(3))
        val out=EditorPrecision.snap(input,"Move",EditorPrecision.presets[1],0)
        s.apply(out.take(3),out.slice(3..5),out.takeLast(3))
        assertEquals(input[1],SceneEditorSession(s.root).entries[0].position[1],0.0)
        s.undo();assertEquals(input.take(3),s.entries[0].position)
    }
    @get:Rule val temp=TemporaryFolder()
    private fun session():SceneEditorSession {
        val root=temp.newFolder();File(root,"project.json").writeText("""{"version":1,"renderAsset":"scene.glb"}""")
        return SceneEditorSession(root)
    }
    @Test fun draftIsPureAndNodeUndoIsAtomic() {
        val s=session();val initial=s.serialize();s.selectedNode=3;s.selectedNodeName="Train"
        val draft=s.draft(listOf(1.0,2.0,3.0),listOf(0.0,90.0,0.0),listOf(2.0,2.0,2.0))
        assertEquals(3,JSONObject(draft).getJSONArray("nodes").getJSONObject(0).getInt("node"))
        assertEquals(initial,s.serialize());assertFalse(s.canUndo);assertEquals(s.serialize(),File(s.root,"scene_edits.json").readText())
        s.toggleVisibility();assertFalse(s.selectedEntry.visible);s.undo();assertEquals(initial,s.serialize())
        s.apply(listOf(1.0,2.0,3.0),listOf(0.0,90.0,0.0),listOf(2.0,2.0,2.0))
        s.toggleVisibility();s.undo();assertTrue(s.selectedEntry.visible);assertEquals(1.0,s.selectedEntry.position[0],0.0)
        val reopened=SceneEditorSession(s.root);reopened.selectedNode=3
        assertEquals(s.selectedEntry,reopened.selectedEntry)
        s.undo();assertEquals(initial,s.serialize())
    }
    @Test fun cameraCaptureRetainsRollAndLensAndPanUsesViewAxes() {
        val c=SceneEditorSession.Camera(listOf(0.0,0.0,10.0),listOf(0.0,0.0,0.0),50.0,0.0,
            up=listOf(1.0,0.0,0.0),near=.01,far=1000.0,aspect=.5625)
        assertEquals(c,SceneEditorSession.Camera.fromJson(c.json()))
        val p=CameraNavigation.pan(c,.05,0.0)
        assertEquals(-.5,p.position[1],1e-9);assertEquals(c.up,p.up)
    }
    @Test fun cameraKeysSortedReplacedAndFixedCameraRestoresTrackByUndo() {
        val s=session();val c=SceneEditorSession.Camera()
        s.setCameraKey(1.0,c,"cut");s.setCameraKey(0.0,c.copy(fovDeg=60.0),"smooth")
        s.setCameraKey(1.0,c.copy(fovDeg=80.0),"linear")
        var keys=s.extra.getJSONArray("camera_track")
        assertEquals(2,keys.length());assertEquals(0.0,keys.getJSONObject(0).getDouble("time"),0.0)
        assertEquals(80.0,keys.getJSONObject(1).getDouble("fov_deg"),0.0)
        assertEquals("linear",keys.getJSONObject(1).getString("easing"))
        s.applyCamera(c);assertFalse(s.hasCameraTrack);s.undo();assertTrue(s.hasCameraTrack)
        s.removeCameraKey(0.0);assertEquals(1,s.extra.getJSONArray("camera_track").length())
        s.restoreAuthoredCamera();assertFalse(s.hasCameraTrack);s.undo();assertTrue(s.hasCameraTrack)
    }
    @Test fun precisionSnapAndPreviewGesturesAreDeterministic() {
        val values=listOf(.26,-.24,1.01,7.0,14.0,-8.0,1.08,.97,2.02)
        assertEquals(listOf(.5,0.0,1.0),EditorPrecision.snap(values,"Move",EditorPrecision.presets[1]).take(3))
        assertEquals(listOf(5.0,15.0,-10.0),EditorPrecision.snap(values,"Rotate",EditorPrecision.presets[0]).slice(3..5))
        assertEquals(listOf(1.1,1.0,2.0),EditorPrecision.snap(values,"Scale",EditorPrecision.presets[1]).takeLast(3))
        val camera=SceneEditorSession.Camera(listOf(0.0,0.0,10.0),listOf(0.0,0.0,0.0))
        val moved=CameraNavigation.gesture(camera,10.0,5.0,.1,-.05,.8)
        assertNotEquals(camera.position,moved.position);assertNotEquals(camera.target,moved.target)
        assertEquals(camera.fovDeg,moved.fovDeg,0.0);moved.validate()
    }
    @Test fun modelEffectsAndFollowShareSaveAndDiscard() {
        val s=session();val before=s.serialize()
        s.setTiming(SceneEditorSession.Timing(.2,1.5,.4))
        s.editExtra {it.put("effects",JSONArray().put(JSONObject().put("index",0).put("from",.1).put("until",1.0).put("enabled",false)))}
        s.follow(SceneEditorSession.Camera(),0,3)
        val reopened=SceneEditorSession(s.root)
        assertEquals(.2,reopened.entries[0].timing!!.from,0.0)
        assertEquals(3,reopened.extra.getJSONObject("follow").getInt("node"))
        s.undo();assertFalse(s.extra.has("follow"));assertTrue(s.extra.has("effects"))
        s.discardSession();assertEquals(before,s.serialize())
    }
    @Test fun invalidExtrasAndDraftNeverModifyPersistedState() {
        val s=session();s.applyCamera(SceneEditorSession.Camera());val before=s.serialize()
        val bytes=File(s.root,"scene_edits.json").readText()
        for(bad in listOf("""{"follow":{"model":10,"node":0}}""",
            """{"camera_track":[{"time":-1,"position":[0,1,2],"target":[0,0,0],"fov_deg":40,"ortho_height":0}]}""",
            """{"effects":[{"index":0,"from":2,"until":1}]}""")) {
            try {s.editExtra {doc ->val input=JSONObject(bad);input.keys().forEach {doc.put(it,input.get(it))}};fail("Accepted invalid edit")}
            catch(expected:IllegalArgumentException){}
            assertEquals(before,s.serialize());assertEquals(bytes,File(s.root,"scene_edits.json").readText())
        }
        try {s.draft(listOf(0.0,0.0,0.0),listOf(0.0,0.0,0.0),listOf(0.0,1.0,1.0));fail("Invalid draft scale")}
        catch(expected:IllegalArgumentException){}
        assertEquals(bytes,File(s.root,"scene_edits.json").readText())
    }
    @Test fun oversizedLayerRollsBackBeforeWritingAnUnreadableProject() {
        val s=session();s.applyCamera(SceneEditorSession.Camera());val before=s.serialize()
        val row=JSONObject().put("model",0).put("name","n".repeat(4000)).put("visible",true)
            .put("transform",JSONObject().put("translation",JSONArray(listOf(0,0,0))).put("rotation_deg",JSONArray(listOf(0,0,0))).put("scale",JSONArray(listOf(1,1,1))))
        try {
            s.editExtra {doc ->doc.put("nodes",JSONArray().apply {repeat(1280){put(JSONObject(row.toString()).put("node",it))}})}
            fail("Oversized edit layer accepted")
        } catch(expected:IllegalArgumentException) {assertTrue(expected.message!!.contains("4 MiB"))}
        assertEquals(before,s.serialize());assertEquals(before,File(s.root,"scene_edits.json").readText())
    }

}
