package com.shivakashyap.prismrender

import android.view.Surface

object NativeFluidRenderer {
    init { System.loadLibrary("fluid_engine") }

    external fun nativeLoadPreview(projectDir: String, width: Int, height: Int, qualityIdx: Int, look: Int): Boolean
    external fun nativeSelectPreviewModel(modelIndex: Int,node: Int=-1,inspect: Boolean=false)
    external fun nativeCaptureFrame(width: Int,height: Int,frame: Int,fps: Float): ByteArray?
    external fun nativeCaptureSnapshot(): String
    external fun nativeEditorSnapshot(): String
    external fun nativePickPreview(x: Float,y: Float,excluded: String,alpha: Float,opaqueOnly: Boolean): String
    external fun nativeValidateControl(root: String,layer: String,look: Int): String
    external fun nativePreviewLayer(layer: String): Boolean
    external fun nativeStepPreviewFrame(frameIdx: Int, fps: Float): Boolean
    external fun nativeGetTimings(isExport: Boolean): FloatArray
    external fun nativeLastError(isExport: Boolean): String
    external fun nativeStartExport(surface: Surface, projectDir: String, width: Int, height: Int, qualityIdx: Int, look: Int): Boolean
    external fun nativeRenderExportFrame(frameIdx: Int, fps: Float, ptsNs: Long): Boolean
    external fun nativeStopExport()
    external fun nativeReleasePreview()
}
