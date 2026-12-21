package com.shivakashyap.prismrender

import org.junit.Assert.*
import org.junit.Test
import org.junit.Rule
import org.junit.rules.TemporaryFolder
import java.io.File
import kotlin.math.*

class CameraNavigationTest {
    @get:Rule val temp=TemporaryFolder()
    private val c=SceneEditorSession.Camera(listOf(0.0,0.0,10.0),listOf(0.0,0.0,0.0),40.0)
    private fun near(a: List<Double>,b: List<Double>) {a.indices.forEach {assertEquals(a[it],b[it],1e-8)}}
    @Test fun orbitKeepsTargetAndRadiusAndClampsPoles() {
        val right=CameraNavigation.orbit(c,90.0,0.0)
        near(listOf(10.0,0.0,0.0),right.position);assertEquals(c.target,right.target)
        near(c.position,CameraNavigation.orbit(right,-90.0,0.0).position)
        var p=c
        repeat(40) {p=CameraNavigation.orbit(p,5.0,5.0);p.validate()}
        assertEquals(10.0,sqrt(p.position.sumOf {it*it}),1e-8)
        assertEquals(10*sin(Math.toRadians(85.0)),p.position[1],1e-8)
    }
    @Test fun panUsesViewAxesAndPreservesDirectionAndLens() {
        val p=CameraNavigation.pan(c,.05,.05)
        near(listOf(.5,.5,10.0),p.position);near(listOf(.5,.5,0.0),p.target)
        val rotated=CameraNavigation.orbit(c,90.0,30.0)
        val next=CameraNavigation.pan(rotated,.05,.05)
        near((0..2).map {rotated.position[it]-rotated.target[it]},(0..2).map {next.position[it]-next.target[it]})
        near(rotated.position,CameraNavigation.pan(next,-.05,-.05).position)
        val ortho=CameraNavigation.pan(c.copy(orthoHeight=2.0),.05,0.0)
        assertEquals(.1,ortho.position[0],1e-9);assertEquals(c.fovDeg,ortho.fovDeg,0.0)
    }
    @Test fun zoomDolliesPerspectiveButChangesOnlyOrthoLens() {
        val close=CameraNavigation.zoom(c,.9)
        near(listOf(0.0,0.0,9.0),close.position);assertEquals(c.target,close.target)
        near(c.position,CameraNavigation.zoom(close,1/.9).position)
        val ortho=c.copy(orthoHeight=5.0)
        val zoom=CameraNavigation.zoom(ortho,.9)
        assertEquals(ortho.position,zoom.position);assertEquals(ortho.target,zoom.target)
        assertEquals(4.5,zoom.orthoHeight,1e-9)
        var tiny=c
        repeat(100) {tiny=CameraNavigation.zoom(tiny,.5)}
        assertEquals(.02,tiny.position[2],1e-9);tiny.validate()
        assertEquals(.01,CameraNavigation.zoom(c.copy(orthoHeight=.01),.5).orthoHeight,0.0)
    }
    @Test fun rejectsInvalidNavigationAndOutOfBoundsResult() {
        val invalid=listOf<()->Unit>(
            {CameraNavigation.orbit(c,Double.NaN,0.0)}, {CameraNavigation.pan(c,2.0,0.0)},
            {CameraNavigation.zoom(c,0.0)}, {CameraNavigation.zoom(c,Double.POSITIVE_INFINITY)},
            {CameraNavigation.pan(c.copy(position=listOf(10000.0,0.0,10.0),target=listOf(10000.0,0.0,0.0)),1.0,0.0)})
        invalid.forEach {try {it();fail("Accepted invalid navigation")}catch(expected:IllegalArgumentException){}}
    }
    @Test fun navigationPersistsAsOneUndoStepAndRestoresAuthoredCamera() {
        val root=temp.newFolder();val source=File(root,"project.json")
        source.writeText("""{"version":1,"renderAsset":"scene.glb"}""")
        val original=source.readText();val s=SceneEditorSession(root)
        s.applyCamera(c)
        val orbit=CameraNavigation.orbit(c,5.0,0.0);s.applyCamera(orbit)
        assertEquals(orbit,SceneEditorSession(root).camera)
        s.undo();assertEquals(c,s.camera);s.redo();assertEquals(orbit,s.camera)
        s.restoreAuthoredCamera();assertNull(s.camera);s.undo();assertEquals(orbit,s.camera)
        assertEquals(original,source.readText())
    }
}
