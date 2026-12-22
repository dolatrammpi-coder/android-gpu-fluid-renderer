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

class EditorSpatialTest {
    @get:Rule val temp=TemporaryFolder()
    private val identity=List(16){if(it%5==0)1.0 else 0.0}
    private val axes=List(3){c->List(3){r->if(c==r)1.0 else 0.0}}
    private val zero=listOf(0.0,0.0,0.0)
    private val values=zero+zero+listOf(1.0,1.0,1.0)
    private fun frame(origin: List<Double> = zero,pivot: List<Double> = origin,basis: List<List<Double>> = axes,snap: Double = 0.0)=EditorSpatial.Frame(origin,pivot,basis,identity,snap)
    private fun near(a: List<Double>,b: List<Double>,tolerance: Double=1e-7) {assertEquals(a.size,b.size);a.indices.forEach {assertEquals(a[it],b[it],tolerance)}}
    private fun rejected(block: ()->Unit) {try{block();fail("Invalid tool operation accepted")}catch(expected:IllegalArgumentException){}}
    private fun row(node: Int=0,model: Int=0,lo: List<Double> = listOf(-.2,-.2,-.2),hi: List<Double> = listOf(.2,.2,.2),inverse: List<Double> = identity)=JSONObject()
        .put("node",node).put("model",model).put("name","mesh$node").put("active",true).put("pickable",true).put("editable",true)
        .put("inverse_world",JSONArray(inverse)).put("local_min",JSONArray(lo)).put("local_max",JSONArray(hi))
        .put("world_min",JSONArray(lo)).put("world_max",JSONArray(hi)).put("world_matrix",JSONArray(identity)).put("model_matrix",JSONArray(identity))
    private fun snapshot(vararg rows: JSONObject)=JSONObject().put("nodes",JSONArray(rows.toList())).put("view_projection",JSONArray(identity)).put("inverse_view_projection",JSONArray(identity))
    @Test fun raySortsNearestSurfaceRatherThanCentreDepth() {
        val broad=row(0,lo=listOf(-.5,-.5,-.8),hi=listOf(.5,.5,.9))
        val small=row(1,lo=listOf(-.1,-.1,-.4),hi=listOf(.1,.1,-.2))
        val hit=EditorSpatial.hits(snapshot(small,broad),0.0,0.0)
        assertEquals(listOf(0,1),hit.map {it.row.getInt("node")});assertEquals(.1,hit[0].distance,1e-8)
    }
    @Test fun orientedThinBoxRejectsFalseScreenRectangleHit() {
        val c=sqrt(.5)
        val inv=listOf(c,-c,0.0,0.0,c,c,0.0,0.0,0.0,0.0,1.0,0.0,0.0,0.0,0.0,1.0)
        val rotated=row(inverse=inv,lo=listOf(-.8,-.05,-.1),hi=listOf(.8,.05,.1))
        assertTrue(EditorSpatial.hits(snapshot(rotated),.5,-.5).isEmpty())
        assertEquals(1,EditorSpatial.hits(snapshot(rotated),.3,.3).size)
    }
    @Test fun clippedHiddenOffscreenMalformedAndSkinnedCandidates() {
        val hidden=row(0).put("active",false)
        val behind=row(1,lo=listOf(-1.0,-1.0,-3.0),hi=listOf(1.0,1.0,-2.0))
        val far=row(2,lo=listOf(-1.0,-1.0,2.0),hi=listOf(1.0,1.0,3.0))
        val good=row(3).put("visible",false)
        val broken=row(4).put("inverse_world",JSONArray(listOf(1,2)))
        val singular=row(5).put("pickable",false)
        val doc=snapshot(hidden,behind,far,good,broken,singular)
        assertEquals(listOf(3),EditorSpatial.hits(doc,0.0,0.0).map {it.row.getInt("node")})
        assertTrue(EditorSpatial.hits(doc,Double.NaN,0.0).isEmpty());assertTrue(EditorSpatial.hits(doc,2.0,0.0).isEmpty())
        val a=row(6).put("editable",false);val b=row(7).put("editable",false)
        assertEquals(1,EditorSpatial.hits(snapshot(a,b),0.0,0.0).size)
        assertNull(EditorSpatial.boxHit(zero,zero,listOf(1.0,1.0,1.0),listOf(2.0,2.0,2.0)))
        assertEquals(.5,EditorSpatial.boxHit(zero,listOf(0.0,0.0,2.0),listOf(-1.0,-1.0,-1.0),listOf(1.0,1.0,1.0))!!,0.0)
    }
    @Test fun perspectiveNearFarAndInfiniteFarRaysAreClippedCorrectly() {
        val inverse=listOf(1.0,0.0,0.0,0.0,0.0,1.0,0.0,0.0,0.0,0.0,0.0,-.45,0.0,0.0,-1.0,.55)
        val valid=row(0,lo=listOf(-.5,-.5,-4.0),hi=listOf(.5,.5,-3.0))
        val behind=row(1,lo=listOf(-.5,-.5,1.0),hi=listOf(.5,.5,2.0))
        val beforeNear=row(2,lo=listOf(-.5,-.5,-.5),hi=listOf(.5,.5,-.2))
        val afterFar=row(3,lo=listOf(-.5,-.5,-12.0),hi=listOf(.5,.5,-11.0))
        val doc=snapshot(valid,behind,beforeNear,afterFar).put("inverse_view_projection",JSONArray(inverse))
        val hits=EditorSpatial.hits(doc,0.0,0.0);assertEquals(listOf(0),hits.map {it.row.getInt("node")})
        assertEquals(2.0/9,hits[0].distance,1e-8)
        val infinite=inverse.toMutableList().also {it[11]=-.5;it[15]=.5}
        val distant=row(4,lo=listOf(-1.0,-1.0,-1000000.0),hi=listOf(1.0,1.0,-999999.0))
        assertEquals(1,EditorSpatial.hits(snapshot(distant).put("inverse_view_projection",JSONArray(infinite)),0.0,0.0).size)
    }
    @Test fun mirroredNonUniformParentKeepsLocalDirectionAndRayDistance() {
        val world=identity.toMutableList().also {it[0]=-2.0;it[5]=3.0;it[10]=.5}
        val inverse=identity.toMutableList().also {it[0]=-.5;it[5]=1.0/3;it[10]=2.0}
        val mirrored=row(inverse=inverse).put("world_matrix",JSONArray(world))
        val doc=snapshot(mirrored)
        val frame=EditorSpatial.frame(doc,0,0,"mesh0","Local","Origin",zero,0.0)
        near(listOf(-1.0,0.0,0.0),frame.axes[0])
        assertEquals(-1.0,EditorSpatial.transform(values,frame,"Move",0,1.0)[0],0.0)
        assertEquals(.45,EditorSpatial.hits(doc,.3,0.0).single().distance,1e-8)
        assertTrue(EditorSpatial.hits(doc,.5,0.0).isEmpty())
    }
    @Test fun overlapCycleUsesTimePositionAndCandidateIdentity() {
        val hits=EditorSpatial.hits(snapshot(row(0),row(1)),0.0,0.0);val cycle=EditorSpatial.Cycle()
        assertEquals(0,cycle.choose(hits,10.0,10.0,100,12.0));assertEquals(1,cycle.choose(hits,10.0,10.0,200,12.0))
        assertEquals(0,cycle.choose(hits,10.0,10.0,300,12.0));assertEquals(0,cycle.choose(hits,10.0,10.0,3000,12.0))
        assertEquals(0,cycle.choose(hits,30.0,10.0,3100,12.0));assertEquals(0,cycle.choose(hits.reversed(),30.0,10.0,3200,12.0))
    }
    @Test fun frameChoosesLocalAxesAggregateCentreCustomAndGuardsIdentity() {
        val m=listOf(0.0,2.0,0.0,0.0,-3.0,0.0,0.0,0.0,0.0,0.0,4.0,0.0,1.0,2.0,3.0,1.0)
        val a=row(0,lo=zero,hi=listOf(2.0,2.0,2.0)).put("world_matrix",JSONArray(m)).put("model_matrix",JSONArray(m))
        val b=row(1,lo=listOf(4.0,0.0,0.0),hi=listOf(6.0,2.0,2.0))
        val doc=snapshot(a,b)
        val local=EditorSpatial.frame(doc,0,0,"mesh0","Local","Origin",zero,0.0)
        near(listOf(1.0,2.0,3.0),local.origin);near(listOf(0.0,1.0,0.0),local.axes[0])
        near(listOf(3.0,1.0,1.0),EditorSpatial.frame(doc,0,-1,"","World","Centre",zero,0.0).pivot)
        near(listOf(1.0,1.0,1.0),EditorSpatial.frame(doc,0,0,"mesh0","World","Centre",zero,0.0).pivot)
        near(listOf(7.0,8.0,9.0),EditorSpatial.frame(doc,0,0,"mesh0","World","Custom",listOf(7.0,8.0,9.0),0.0).pivot)
        rejected {EditorSpatial.frame(doc,0,0,"wrong","World","Origin",zero,0.0)}
        rejected {EditorSpatial.frame(doc,0,0,"mesh0","World","Custom",listOf(Double.NaN,0.0,0.0),0.0)}
    }
    @Test fun localMoveAndDeltaSnapPreserveOtherTransformValues() {
        val basis=listOf(listOf(.6,.8,0.0),listOf(-.8,.6,0.0),axes[2])
        val original=listOf(.037,.019,.041,12.0,25.0,37.0,2.0,3.0,4.0)
        val moved=EditorSpatial.transform(original,frame(basis=basis,snap=.1),"Move",0,.26)
        near(listOf(.037+.18,.019+.24,.041),moved.take(3));assertEquals(original.drop(3),moved.drop(3))
        near(original,EditorSpatial.transform(original,frame(basis=basis,snap=.1),"Move",0,.01))
    }
    @Test fun originAndCustomPivotRotationCompensateTranslation() {
        val rotated=EditorSpatial.transform(values,frame(origin=listOf(2.0,0.0,0.0),pivot=zero),"Rotate",2,90.0)
        near(listOf(-2.0,2.0,0.0),rotated.take(3));near(listOf(0.0,0.0,90.0),rotated.subList(3,6))
        val origin=EditorSpatial.transform(values,frame(origin=listOf(2.0,0.0,0.0)),"Rotate",2,90.0)
        near(zero,origin.take(3))
        val snapped=EditorSpatial.transform(values,frame(snap=15.0),"Rotate",2,23.0)
        assertEquals(30.0,snapped[5],1e-8)
    }
    @Test fun rotatedLocalRotationAndGimbalAnglesStayEquivalent() {
        val initial=listOf(0.0,0.0,0.0,0.0,0.0,90.0,1.0,1.0,1.0)
        val local=frame(basis=listOf(axes[1],listOf(-1.0,0.0,0.0),axes[2]))
        val result=EditorSpatial.transform(initial,local,"Rotate",0,90.0)
        val restored=EditorSpatial.transform(result,local,"Rotate",0,-90.0)
        near(initial,restored)
        for(y in listOf(-90.0,90.0)) {
            val gimbal=listOf(0.0,0.0,0.0,0.0,y,0.0,1.0,1.0,1.0)
            val transformed=EditorSpatial.transform(gimbal,frame(),"Rotate",2,10.0)
            // A second opposite world rotation must recover the same orientation.
            val back=EditorSpatial.transform(transformed,frame(),"Rotate",2,-10.0)
            assertEquals(y,back[4],1e-6)
        }
    }
    @Test fun axisScaleKeepsPivotAndRejectsUnrepresentableShear() {
        val result=EditorSpatial.transform(values,frame(origin=listOf(2.0,3.0,0.0),pivot=zero),"Scale",0,2.0)
        near(listOf(2.0,0.0,0.0),result.take(3));near(listOf(2.0,1.0,1.0),result.takeLast(3))
        val a=sqrt(.5);val diagonal=frame(basis=listOf(listOf(a,a,0.0),axes[1],axes[2]))
        rejected {EditorSpatial.transform(values,diagonal,"Scale",0,2.0)}
        val rotated=listOf(0.0,0.0,0.0,0.0,0.0,45.0,1.0,1.0,1.0)
        rejected {EditorSpatial.transform(rotated,frame(),"Scale",0,2.0)}
        val aligned=EditorSpatial.transform(rotated,diagonal,"Scale",0,2.0)
        near(listOf(2.0,1.0,1.0),aligned.takeLast(3));assertEquals(45.0,aligned[5],1e-8)
        rejected {EditorSpatial.transform(values,frame(),"Scale",0,0.0)}
    }
    @Test fun invalidDeltasAndLimitsDoNotMutateInputOrSession() {
        val before=values.toList()
        for(mode in listOf("Move","Rotate","Scale"))rejected {EditorSpatial.transform(values,frame(),mode,0,Double.NaN)}
        rejected {EditorSpatial.transform(values,frame(),"Move",3,1.0)}
        rejected {EditorSpatial.transform(values,frame(),"Scale",0,1001.0)}
        rejected {EditorSpatial.transform(values,frame(origin=listOf(1e6,0.0,0.0),pivot=listOf(-1e6,0.0,0.0)),"Rotate",2,180.0)}
        assertEquals(before,values)
    }
    @Test fun spatialResultDraftSaveUndoAndReloadShareExistingHistory() {
        val root=temp.newFolder();File(root,"project.json").writeText("""{"renderAsset":"scene.glb"}""")
        val s=SceneEditorSession(root);val before=s.serialize()
        val transformed=EditorSpatial.transform(values,frame(origin=listOf(2.0,0.0,0.0),pivot=zero),"Rotate",2,90.0)
        s.draft(transformed.take(3),transformed.subList(3,6),transformed.takeLast(3))
        assertEquals(before,s.serialize());assertEquals(before,File(root,"scene_edits.json").readText());assertFalse(s.canUndo)
        s.apply(transformed.take(3),transformed.subList(3,6),transformed.takeLast(3));val after=s.serialize()
        assertEquals(after,SceneEditorSession(root).serialize());s.undo();assertEquals(before,s.serialize());s.redo();assertEquals(after,s.serialize())
    }
}
