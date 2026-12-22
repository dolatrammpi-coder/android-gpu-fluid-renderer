package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class TransformClipboardTest {
    @get:Rule val temp=TemporaryFolder()
    private val position=listOf(1.123456789,-2.0,3.0)
    private val rotation=listOf(12.0,-24.0,36.0)
    private val scale=listOf(.001,2.0,1000.0)
    private val zero=listOf(0.0,0.0,0.0)
    private val one=listOf(1.0,1.0,1.0)
    private fun session(): SceneEditorSession {
        val root=temp.newFolder()
        File(root,"project.json").writeText("""{"renderAsset":"scene.glb","models":[{"path":"other.glb"}]}""")
        return SceneEditorSession(root)
    }
    private fun values(s: SceneEditorSession)=s.selectedEntry.let {it.position+it.rotation+it.scale}
    private fun copy(s: SceneEditorSession) {s.apply(position,rotation,scale);s.copySelectedTransform()}
    @Test fun copyIsDetachedAndDoesNotSaveOrCreateHistory() {
        val s=session();val before=s.serialize()
        s.copySelectedTransform();assertTrue(s.canPasteTransform);assertFalse(s.canUndo)
        assertEquals(before,s.serialize());assertEquals(before,File(s.root,"scene_edits.json").readText())
        copy(s);val copied=s.transformClipboardSource
        s.apply(zero,zero,one);s.selected=1
        assertTrue(s.pasteTransform(SceneEditorSession.TransformPart.ALL))
        assertEquals(position+rotation+scale,values(s));assertEquals(copied,s.transformClipboardSource)
        assertEquals(zero,s.entries[0].position)
        assertFalse(s.serialize().contains("clipboard"))
        assertFalse(SceneEditorSession(s.root).canPasteTransform)
    }
    @Test fun partialPastePreservesOtherComponentsIdentityAndTracks() {
        for(part in SceneEditorSession.TransformPart.values()) {
            val s=session();copy(s);s.selected=1;s.duplicate();val id=s.selectedEntry.copyId
            s.toggleVisibility();s.setTiming(SceneEditorSession.Timing(1.0,8.0,2.0))
            s.applyCamera(SceneEditorSession.Camera());s.setCameraKey(1.0,SceneEditorSession.Camera(),"cut")
            s.editExtra {it.put("effects",JSONArray().put(JSONObject().put("index",0).put("from",1).put("until",4).put("enabled",false)))}
            val extras=s.extra.toString();val before=s.serialize();val old=s.selectedEntry
            assertTrue(s.pasteTransform(part));val next=s.selectedEntry
            assertEquals(if(part==SceneEditorSession.TransformPart.ALL || part==SceneEditorSession.TransformPart.POSITION)position else old.position,next.position)
            assertEquals(if(part==SceneEditorSession.TransformPart.ALL || part==SceneEditorSession.TransformPart.ROTATION)rotation else old.rotation,next.rotation)
            assertEquals(if(part==SceneEditorSession.TransformPart.ALL || part==SceneEditorSession.TransformPart.SCALE)scale else old.scale,next.scale)
            assertEquals(id,next.copyId);assertEquals(old.sourceIndex,next.sourceIndex);assertFalse(next.visible);assertEquals(old.timing,next.timing)
            assertEquals(extras,s.extra.toString());assertNotNull(s.camera)
            val after=s.serialize();assertEquals(after,SceneEditorSession(s.root).serialize())
            s.undo();assertEquals(before,s.serialize());s.redo();assertEquals(after,s.serialize())
        }
    }
    @Test fun nodeAndModelTransfersPreserveNodeIdentityVisibilityAndNeighbours() {
        val s=session();s.selectedNode=7;s.selectedNodeName="source mesh";copy(s);s.toggleVisibility()
        s.selected=1;s.selectedNode=9;s.selectedNodeName="target mesh";s.toggleVisibility()
        val before=s.serialize();assertTrue(s.pasteTransform(SceneEditorSession.TransformPart.ALL))
        assertEquals(position+rotation+scale,values(s));assertFalse(s.selectedEntry.visible)
        val rows=s.extra.getJSONArray("nodes");assertEquals(2,rows.length())
        assertEquals(9,rows.getJSONObject(1).getInt("node"));assertEquals("target mesh",rows.getJSONObject(1).getString("name"))
        s.undo();assertEquals(before,s.serialize());s.redo()
        s.copySelectedTransform();s.selectedNode=-1
        assertTrue(s.pasteTransform(SceneEditorSession.TransformPart.POSITION));assertEquals(position,s.selectedEntry.position)
        assertEquals(zero,s.selectedEntry.rotation);assertTrue(s.selectedEntry.visible)
        s.selected=0;s.copySelectedTransform();s.selected=1;s.selectedNode=9;s.selectedNodeName="target mesh"
        assertTrue(s.pasteTransform(SceneEditorSession.TransformPart.ROTATION));assertEquals(zero,s.selectedEntry.rotation)
        assertEquals(position,s.selectedEntry.position);assertFalse(s.selectedEntry.visible)
    }
    @Test fun partialAndFullResetAreSingleUndoStepsAndPreserveHiddenNode() {
        for(node in listOf(-1,4))for(part in SceneEditorSession.TransformPart.values()) {
            val s=session();s.selectedNode=node;s.selectedNodeName="mesh";copy(s);s.toggleVisibility()
            val before=s.serialize();assertTrue(s.resetTransform(part))
            val e=s.selectedEntry
            assertEquals(if(part==SceneEditorSession.TransformPart.ALL || part==SceneEditorSession.TransformPart.POSITION)zero else position,e.position)
            assertEquals(if(part==SceneEditorSession.TransformPart.ALL || part==SceneEditorSession.TransformPart.ROTATION)zero else rotation,e.rotation)
            assertEquals(if(part==SceneEditorSession.TransformPart.ALL || part==SceneEditorSession.TransformPart.SCALE)one else scale,e.scale)
            assertFalse(e.visible);val after=s.serialize()
            s.undo();assertEquals(before,s.serialize());s.redo();assertEquals(after,s.serialize())
        }
    }
    @Test fun emptyClipboardAndNoOpsLeaveDiskAndRedoIntact() {
        val s=session();val initial=s.serialize()
        try{s.pasteTransform(SceneEditorSession.TransformPart.ALL);fail("Empty clipboard accepted")}catch(expected:IllegalStateException){}
        assertEquals(initial,s.serialize());assertFalse(s.canUndo);assertEquals(initial,File(s.root,"scene_edits.json").readText())
        s.copySelectedTransform();s.apply(position,rotation,scale);s.undo();assertTrue(s.canRedo)
        s.selectedNode=12;s.selectedNodeName="untouched"
        val before=s.serialize();val disk=File(s.root,"scene_edits.json").readText()
        for(part in SceneEditorSession.TransformPart.values()) {
            assertFalse(s.pasteTransform(part));assertFalse(s.resetTransform(part))
        }
        assertEquals(before,s.serialize());assertFalse(s.extra.has("nodes"));assertEquals(disk,File(s.root,"scene_edits.json").readText());assertTrue(s.canRedo)
        s.selectedNode=-1;s.redo();assertEquals(position+rotation+scale,values(s))
    }
    @Test fun failedPasteAndResetPreserveStateDiskHistoryAndClipboard() {
        val s=session();copy(s);s.selected=1;s.apply(position,rotation,scale);s.undo()
        val before=s.serialize();val source=s.transformClipboardSource
        val blocked=File(s.root,"scene_edits.json.tmp");assertTrue(blocked.mkdir());File(blocked,"block").writeText("test")
        try{s.pasteTransform(SceneEditorSession.TransformPart.ALL);fail("Write failure ignored")}catch(expected:java.io.IOException){}
        assertEquals(before,s.serialize());assertEquals(before,File(s.root,"scene_edits.json").readText());assertTrue(s.canRedo)
        s.selected=0
        try{s.resetTransform(SceneEditorSession.TransformPart.ALL);fail("Reset failure ignored")}catch(expected:java.io.IOException){}
        assertEquals(before,s.serialize());assertEquals(source,s.transformClipboardSource);assertTrue(s.canPasteTransform);assertTrue(s.canRedo)
        File(blocked,"block").delete();blocked.delete();s.selected=1;s.redo();assertEquals(position+rotation+scale,values(s))
    }
    @Test fun clipboardSurvivesSourceRemovalUndoAndDiscardWithinSession() {
        val s=session();s.duplicate();copy(s);s.removeSelectedCopy()
        assertTrue(s.canPasteTransform);s.selected=1
        assertTrue(s.pasteTransform(SceneEditorSession.TransformPart.ALL));assertEquals(position+rotation+scale,values(s))
        s.discardSession();assertTrue(s.canPasteTransform);assertEquals(zero,s.entries[1].position)
        assertTrue(s.pasteTransform(SceneEditorSession.TransformPart.ALL));s.undo();assertEquals(zero,s.entries[1].position)
        assertFalse(SceneEditorSession(s.root).canPasteTransform)
    }
}
