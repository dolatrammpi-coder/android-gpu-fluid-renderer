package com.fluidrenderer.app

import android.view.Surface

object NativeFluidRenderer {
    init {
        System.loadLibrary("fluid_engine")
    }

    external fun nativeLoadPreview(projectDir: String, width: Int, height: Int, qualityIdx: Int): Boolean
    external fun nativeStepPreviewFrame(frameIdx: Int, fps: Float)
    external fun nativeGetTimings(isExport: Boolean): FloatArray
    external fun nativeStartExport(surface: Surface, projectDir: String, width: Int, height: Int, qualityIdx: Int): Boolean
    external fun nativeRenderExportFrame(frameIdx: Int, fps: Float, ptsNs: Long): Boolean
    external fun nativeStopExport()
    external fun nativeReleasePreview()
}
