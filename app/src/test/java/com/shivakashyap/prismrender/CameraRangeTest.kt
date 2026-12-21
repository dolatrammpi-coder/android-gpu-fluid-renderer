package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class CameraRangeTest {
    @get:Rule val temp=TemporaryFolder()
    private fun session(): SceneEditorSession {
        val root=temp.newFolder()
        File(root,"project.json").writeText("""{"renderAsset":"scene.glb"}""")
        return SceneEditorSession(root)
    }
    private fun keys(s: SceneEditorSession)=s.extra.getJSONArray("camera_track")
    private fun times(s: SceneEditorSession)=(0 until keys(s).length()).map {keys(s).getJSONObject(it).getDouble("time")}
    private fun rejected(s: SceneEditorSession,block: ()->Unit) {
        val before=s.serialize();val disk=File(s.root,"scene_edits.json").takeIf {it.exists()}?.readText()
        val undo=s.canUndo;val redo=s.canRedo
        try {block();fail("Invalid range accepted")}catch(expected:IllegalArgumentException){}
        assertEquals(before,s.serialize());assertEquals(disk,File(s.root,"scene_edits.json").takeIf {it.exists()}?.readText())
        assertEquals(undo,s.canUndo);assertEquals(redo,s.canRedo)
    }
    @Test fun moveOverlappingSourceRangePreservesShotsAndOtherTracksAsOneUndo() {
        val s=session()
        s.applyCamera(SceneEditorSession.Camera())
        s.setTiming(SceneEditorSession.Timing(0.0,10.0,2.0))
        s.editExtra {it.put("effects",JSONArray().put(JSONObject().put("index",0).put("from",1.0).put("until",8.0).put("enabled",false)))}
        for(i in 1..3)s.setCameraKey(i.toDouble(),SceneEditorSession.Camera(position=listOf(i.toDouble(),2.0,4.0),up=listOf(.2,1.0,.1),near=.1,far=500.0,aspect=1.7),listOf("smooth","linear","cut")[i-1])
        val oldKeys=keys(s);val before=s.serialize()
        assertEquals(3,s.relocateCameraRange(1.0,3.0,1.0,10.0))
        assertEquals(listOf(2.0,3.0,4.0),times(s))
        for(i in 0..2)assertEquals(oldKeys.getJSONObject(i).put("time",i+2.0).toString(),keys(s).getJSONObject(i).toString())
        assertEquals(2.0,s.entries[0].timing!!.animationStart,0.0);assertNotNull(s.camera)
        assertFalse(s.extra.getJSONArray("effects").getJSONObject(0).getBoolean("enabled"))
        val after=s.serialize();assertEquals(after,SceneEditorSession(s.root).serialize())
        s.undo();assertEquals(before,s.serialize());s.redo();assertEquals(after,s.serialize())
        assertEquals("""{"renderAsset":"scene.glb"}""",File(s.root,"project.json").readText())
    }
    @Test fun copyRangeAndLegacyMetadataPreserveOriginalsAndBoundaries() {
        val s=session();s.setCameraKey(2.0,SceneEditorSession.Camera(),"linear");s.setCameraKey(3.0,SceneEditorSession.Camera(fovDeg=65.0),"smooth")
        s.editExtra {it.getJSONArray("camera_track").getJSONObject(1).put("cut",true)}
        val before=s.serialize()
        assertEquals(2,s.relocateCameraRange(2.0,3.0,-2.0,10.0,true))
        assertEquals(listOf(0.0,1.0,2.0,3.0),times(s));assertTrue(keys(s).getJSONObject(1).getBoolean("cut"))
        assertEquals(65.0,keys(s).getJSONObject(1).getDouble("fov_deg"),0.0)
        s.undo();assertEquals(before,s.serialize())
        assertEquals(1,s.relocateCameraRange(3.0,3.0,7.0,10.0))
        assertEquals(listOf(2.0,10.0),times(s))
    }
    @Test fun collisionsAndInvalidRangesDoNotTouchDiskOrHistory() {
        val s=session();for(t in listOf(1.0,2.0,4.0))s.setCameraKey(t,SceneEditorSession.Camera(),"smooth")
        rejected(s){s.relocateCameraRange(1.0,2.0,2.0,10.0)}
        rejected(s){s.relocateCameraRange(1.0,2.0,1.0,10.0,true)}
        rejected(s){s.relocateCameraRange(1.0,1.0,2.99995,10.0)}
        rejected(s){s.relocateCameraRange(1.0,2.0,-1.1,10.0)}
        rejected(s){s.relocateCameraRange(1.0,2.0,9.0,10.0)}
        rejected(s){s.relocateCameraRange(2.0,1.0,1.0,10.0)}
        rejected(s){s.relocateCameraRange(5.0,6.0,1.0,10.0)}
        rejected(s){s.relocateCameraRange(-1.0,2.0,1.0,10.0)}
        rejected(s){s.relocateCameraRange(0.0,11.0,1.0,10.0)}
        for(bad in listOf(Double.NaN,Double.POSITIVE_INFINITY,Double.NEGATIVE_INFINITY)) {
            rejected(s){s.relocateCameraRange(bad,2.0,1.0,10.0)}
            rejected(s){s.relocateCameraRange(1.0,bad,1.0,10.0)}
            rejected(s){s.relocateCameraRange(1.0,2.0,bad,10.0)}
            rejected(s){s.relocateCameraRange(1.0,2.0,1.0,bad)}
        }
        rejected(s){s.relocateCameraRange(1.0,2.0,1.0,0.0)}
        rejected(s){s.relocateCameraRange(1.0,2.0,1.0,7201.0)}
    }
    @Test fun zeroMoveKeepsRedoAndZeroCopyIsRejected() {
        val s=session();s.setCameraKey(1.0,SceneEditorSession.Camera(),"smooth")
        s.setCameraKey(2.0,SceneEditorSession.Camera(),"linear");s.undo()
        val before=s.serialize();assertTrue(s.canRedo)
        assertEquals(0,s.relocateCameraRange(0.0,1.0,0.0,10.0))
        assertEquals(before,s.serialize());assertTrue(s.canRedo)
        rejected(s){s.relocateCameraRange(0.0,1.0,0.0,10.0,true)}
        s.redo();assertEquals(listOf(1.0,2.0),times(s))
    }
    @Test fun keyCapRejectsCopyButAllowsMove() {
        val s=session()
        s.editExtra {doc ->doc.put("camera_track",JSONArray().apply {repeat(512){put(SceneEditorSession.Camera().json().put("time",it.toDouble()))}})}
        rejected(s){s.relocateCameraRange(0.0,0.0,600.0,7200.0,true)}
        assertEquals(512,s.relocateCameraRange(0.0,511.0,1.0,7200.0))
        assertEquals(512,keys(s).length());assertEquals(1.0,times(s).first(),0.0)
    }
    @Test fun failedPersistenceRollsBackWholeRangeAndRetainsRedo() {
        val s=session();s.setCameraKey(1.0,SceneEditorSession.Camera(),"smooth")
        s.setCameraKey(2.0,SceneEditorSession.Camera(),"linear");s.undo();val before=s.serialize()
        val blocked=File(s.root,"scene_edits.json.tmp");assertTrue(blocked.mkdir());File(blocked,"block").writeText("test")
        try {s.relocateCameraRange(0.0,1.0,2.0,10.0);fail("Write failure ignored")}catch(expected:java.io.IOException){}
        assertEquals(before,s.serialize());assertEquals(before,File(s.root,"scene_edits.json").readText());assertTrue(s.canRedo)
        File(blocked,"block").delete();blocked.delete();s.redo();assertEquals(listOf(1.0,2.0),times(s))
    }
}
