package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import kotlin.math.*
import kotlin.random.Random

class CameraCompositionTest {
    @get:Rule val temp=TemporaryFolder()
    private val c=SceneEditorSession.Camera(position=listOf(0.0,0.0,10.0),target=listOf(0.0,0.0,0.0),
        fovDeg=63.0,up=listOf(0.0,1.0,0.0),near=.1,far=1500.0,aspect=.5625)
    private fun near(a: List<Double>,b: List<Double>) {assertEquals(a.size,b.size);a.indices.forEach {assertEquals(a[it],b[it],1e-8)}}
    private fun lens(a: SceneEditorSession.Camera,b: SceneEditorSession.Camera) {
        assertEquals(a.fovDeg,b.fovDeg,0.0);assertEquals(a.orthoHeight,b.orthoHeight,0.0)
        assertEquals(a.near,b.near,0.0);assertEquals(a.far,b.far,0.0);assertEquals(a.aspect,b.aspect,0.0)
    }
    private fun orthogonal(camera: SceneEditorSession.Camera) {
        camera.validate();assertEquals(1.0,sqrt(camera.up.sumOf {it*it}),1e-8)
        assertEquals(0.0,(0..2).sumOf {camera.up[it]*(camera.target[it]-camera.position[it])},1e-7)
    }
    private fun rejected(block: ()->Unit) {try{block();fail("Accepted invalid composition")}catch(expected:IllegalArgumentException){}}
    @Test fun rollUsesOpticalAxisAndPreservesPoseLensAndProjection() {
        for(base in listOf(c,c.copy(orthoHeight=4.0))) {
            val rolled=CameraComposition.roll(base,90.0)
            near(listOf(1.0,0.0,0.0),rolled.up);assertEquals(base.position,rolled.position);assertEquals(base.target,rolled.target);lens(base,rolled)
            near(base.up,CameraComposition.roll(rolled,-90.0).up)
            near(base.up,CameraComposition.roll(CameraComposition.roll(base,180.0),180.0).up)
            orthogonal(rolled)
        }
        val tilted=c.copy(up=listOf(0.0,3.0,2.0))
        near(listOf(0.0,1.0,0.0),CameraComposition.roll(tilted,0.0).up)
    }
    @Test fun levelRestoresWorldHorizonAndRejectsVerticalView() {
        val rolled=CameraComposition.roll(c,73.0)
        val level=CameraComposition.level(rolled);near(c.up,level.up);assertEquals(c.position,level.position);assertEquals(c.target,level.target);lens(c,level)
        val pitched=c.copy(position=listOf(2.0,4.0,8.0))
        val leveled=CameraComposition.level(CameraComposition.roll(pitched,-35.0));orthogonal(leveled);assertTrue(leveled.up[1]>0)
        for(y in listOf(-10.0,10.0))rejected {CameraComposition.level(c.copy(position=listOf(0.0,y,0.0),up=listOf(0.0,0.0,1.0)))}
    }
    @Test fun aimTransportsScreenUpAtPolesOppositeAndArbitraryDirections() {
        for(target in listOf(listOf(5.0,0.0,10.0),listOf(0.0,5.0,10.0),listOf(0.0,0.0,20.0),listOf(.00001,0.0,20.0),listOf(-2.0,3.0,4.0))) {
            val aimed=CameraComposition.aim(c,target);assertEquals(target,aimed.target);assertEquals(c.position,aimed.position);lens(c,aimed);orthogonal(aimed)
        }
        near(c.up,CameraComposition.aim(c,listOf(0.0,0.0,20.0)).up)
        val source=CameraComposition.roll(c,40.0)
        val random=Random(739)
        repeat(200) {
            val target=List(3){random.nextDouble(-100.0,100.0)}
            val aimed=CameraComposition.aim(source,target);orthogonal(aimed)
            near(source.up,CameraComposition.aim(aimed,c.target).up)
        }
    }
    @Test fun recenterTranslatesBothEndsAndDetachesTargetValues() {
        val target=mutableListOf(3.0,-2.0,5.0)
        val rolled=CameraComposition.roll(c.copy(orthoHeight=7.0),-30.0)
        val centered=CameraComposition.recenter(rolled,target)
        near(listOf(3.0,-2.0,15.0),centered.position);assertEquals(target,centered.target)
        assertEquals(rolled.up,centered.up);lens(rolled,centered)
        near((0..2).map {rolled.position[it]-rolled.target[it]},(0..2).map {centered.position[it]-centered.target[it]})
        target[0]=99.0;assertEquals(3.0,centered.target[0],0.0)
        val aimTarget=mutableListOf(1.0,2.0,3.0);val aimed=CameraComposition.aim(c,aimTarget);aimTarget[0]=5.0;assertEquals(1.0,aimed.target[0],0.0)
    }
    private fun row(model: Int,node: Int,name: String,center: List<Double>)=JSONObject().put("model",model).put("node",node).put("name",name).put("center",JSONArray(center))
    @Test fun catalogSelectionUsesExactIdentityOrFirstMeshWithoutScreenFilter() {
        val doc=JSONObject().put("nodes",JSONArray().put(row(1,4,"other",listOf(9.0,9.0,9.0)))
            .put(row(0,7,"first",listOf(1.0,2.0,3.0)).put("visible",false))
            .put(row(0,8,"second",listOf(4.0,5.0,6.0))))
        assertEquals(listOf(1.0,2.0,3.0),CameraComposition.selectedTarget(doc,0,-1))
        assertEquals(listOf(4.0,5.0,6.0),CameraComposition.selectedTarget(doc,0,8,"second"))
        rejected {CameraComposition.selectedTarget(doc,0,8,"renamed")}
        try{CameraComposition.selectedTarget(doc,0,9);fail("Missing target accepted")}catch(expected:IllegalStateException){}
        rejected {CameraComposition.selectedTarget(doc,-1,-1)}
        doc.getJSONArray("nodes").getJSONObject(2).put("center",JSONArray(listOf(0,1)))
        rejected {CameraComposition.selectedTarget(doc,0,8)}
        doc.getJSONArray("nodes").getJSONObject(2).put("center",JSONArray(listOf("0",1,2)))
        rejected {CameraComposition.selectedTarget(doc,0,8)}
    }
    @Test fun invalidInputsAndOutOfBoundsResultsAreRejectedWithoutClamping() {
        for(bad in listOf(Double.NaN,Double.POSITIVE_INFINITY,Double.NEGATIVE_INFINITY,181.0,-181.0))rejected {CameraComposition.roll(c,bad)}
        for(target in listOf(listOf(0.0,0.0,10.0),listOf(0.0,0.0,10.001),listOf(Double.NaN,0.0,0.0),listOf(10001.0,0.0,0.0),listOf(1.0,2.0)))rejected {CameraComposition.aim(c,target)}
        rejected {CameraComposition.recenter(c,listOf(0.0,0.0,10000.0))}
        rejected {CameraComposition.recenter(c,listOf(0.0,Double.POSITIVE_INFINITY,0.0))}
        val bad=c.copy(up=listOf(0.0,0.0,0.0))
        rejected {CameraComposition.roll(bad,5.0)};rejected {CameraComposition.level(bad)}
        rejected {CameraComposition.aim(bad,c.target)};rejected {CameraComposition.recenter(bad,c.target)}
    }
    @Test fun compositionDraftIsPureAndCameraKeysKeepRollAndLensAcrossUndoAndReload() {
        val root=temp.newFolder();val project=File(root,"project.json")
        project.writeText("""{"renderAsset":"scene.glb"}""");val source=project.readText()
        val s=SceneEditorSession(root);s.setCameraKey(0.0,c,"smooth");s.setCameraKey(4.0,c,"linear")
        val before=s.serialize();val disk=File(root,"scene_edits.json").readText()
        val composed=CameraComposition.roll(CameraComposition.aim(c,listOf(3.0,2.0,1.0)),-25.0)
        val draft=JSONObject(s.draft(camera=composed))
        assertFalse(draft.has("camera_track"));near(composed.up,SceneEditorSession.Camera.fromJson(draft.getJSONObject("camera")).up)
        assertEquals(before,s.serialize());assertEquals(disk,File(root,"scene_edits.json").readText())
        s.setCameraKey(2.0,composed,"cut");val after=s.serialize();val key=SceneEditorSession(root).extra.getJSONArray("camera_track").getJSONObject(1)
        near(composed.up,SceneEditorSession.Camera.fromJson(key).up);lens(composed,SceneEditorSession.Camera.fromJson(key));assertEquals("cut",key.getString("easing"))
        s.undo();assertEquals(before,s.serialize());s.redo();assertEquals(after,s.serialize())
        s.applyCamera(composed);assertEquals(composed,SceneEditorSession(root).camera);s.undo();assertEquals(after,s.serialize());assertEquals(source,project.readText())
    }
    @Test fun rejectedCompositionNeverChangesSavedShotOrHistory() {
        val root=temp.newFolder();File(root,"project.json").writeText("""{"renderAsset":"scene.glb"}""")
        val s=SceneEditorSession(root);s.applyCamera(c);val before=s.serialize()
        rejected {s.applyCamera(CameraComposition.recenter(c,listOf(0.0,0.0,10000.0)))}
        assertEquals(before,s.serialize());assertEquals(before,File(root,"scene_edits.json").readText())
        s.undo();assertNull(s.camera);assertFalse(s.canUndo)
    }
}
