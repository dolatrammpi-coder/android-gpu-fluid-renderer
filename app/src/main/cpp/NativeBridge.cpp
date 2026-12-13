#include <jni.h>
#include <android/native_window_jni.h>
#include <memory>
#include "GpuCapabilities.h"
#include "ProjectConfig.h"
#include "FluidEngine.h"
#include "GltfSceneRenderer.h"
#include "SSFRRenderer.h"
#include "EGLSurfaceBridge.h"

struct RenderSession {
    GpuCapabilities caps;
    ProjectConfig cfg;
    FluidEngine fluid;
    GltfSceneRenderer scene;
    SSFRRenderer ssfr;
    EGLSurfaceBridge egl;
    bool loaded = false;
};

static std::unique_ptr<RenderSession> gPreview;
static std::unique_ptr<RenderSession> gExport;

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_fluidrenderer_app_NativeFluidRenderer_nativeLoadPreview(
        JNIEnv* env, jobject, jstring jDir, jint width, jint height, jint qualityIdx) {
    const char* dir = env->GetStringUTFChars(jDir, nullptr);
    gPreview = std::make_unique<RenderSession>();
    gPreview->caps.probe();
    bool ok = gPreview->cfg.loadFromDirectory(dir);
    env->ReleaseStringUTFChars(jDir, dir);
    if (!ok) return JNI_FALSE;

    float scale = (qualityIdx == 2) ? gPreview->cfg.presetHigh.fluidBufferScale
                : (qualityIdx == 0) ? gPreview->cfg.presetLow.fluidBufferScale
                : gPreview->cfg.presetMedium.fluidBufferScale;
    ok = gPreview->fluid.init(gPreview->cfg, gPreview->caps, qualityIdx)
      && gPreview->scene.init(gPreview->cfg)
      && gPreview->ssfr.init(gPreview->cfg, gPreview->caps, width, height, scale);
    gPreview->loaded = ok;
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_fluidrenderer_app_NativeFluidRenderer_nativeStepPreviewFrame(
        JNIEnv*, jobject, jint frameIdx, jfloat fps) {
    if (!gPreview || !gPreview->loaded) return;
    float dt = 1.0f / (fps > 1.0f ? fps : 30.0f);
    gPreview->fluid.stepFrame(gPreview->cfg, frameIdx, dt);
    gPreview->ssfr.renderFrame(gPreview->cfg, gPreview->fluid, gPreview->scene, frameIdx, frameIdx * dt, 0);
}

JNIEXPORT jfloatArray JNICALL
Java_com_fluidrenderer_app_NativeFluidRenderer_nativeGetTimings(JNIEnv* env, jobject, jboolean isExport) {
    auto* s = isExport ? gExport.get() : gPreview.get();
    jfloat vals[2] = { s ? s->fluid.getLastSimMs() : 0.0f, s ? s->ssfr.getLastGpuMs() : 0.0f };
    jfloatArray arr = env->NewFloatArray(2);
    env->SetFloatArrayRegion(arr, 0, 2, vals);
    return arr;
}

JNIEXPORT jboolean JNICALL
Java_com_fluidrenderer_app_NativeFluidRenderer_nativeStartExport(
        JNIEnv* env, jobject, jobject surface, jstring jDir, jint width, jint height, jint qualityIdx) {
    ANativeWindow* win = ANativeWindow_fromSurface(env, surface);
    if (!win) return JNI_FALSE;

    const char* dir = env->GetStringUTFChars(jDir, nullptr);
    gExport = std::make_unique<RenderSession>();
    bool ok = gExport->egl.init(win);
    ANativeWindow_release(win);
    if (!ok) {
        env->ReleaseStringUTFChars(jDir, dir);
        return JNI_FALSE;
    }

    gExport->caps.probe();
    ok = gExport->cfg.loadFromDirectory(dir);
    env->ReleaseStringUTFChars(jDir, dir);
    if (!ok) return JNI_FALSE;

    float scale = (qualityIdx == 2) ? gExport->cfg.presetHigh.fluidBufferScale
                : (qualityIdx == 0) ? gExport->cfg.presetLow.fluidBufferScale
                : gExport->cfg.presetMedium.fluidBufferScale;
    ok = gExport->fluid.init(gExport->cfg, gExport->caps, qualityIdx)
      && gExport->scene.init(gExport->cfg)
      && gExport->ssfr.init(gExport->cfg, gExport->caps, width, height, scale);
    gExport->loaded = ok;
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_fluidrenderer_app_NativeFluidRenderer_nativeRenderExportFrame(
        JNIEnv*, jobject, jint frameIdx, jfloat fps, jlong ptsNs) {
    if (!gExport || !gExport->loaded) return JNI_FALSE;
    gExport->egl.makeCurrent();
    float dt = 1.0f / (fps > 1.0f ? fps : 30.0f);
    gExport->fluid.stepFrame(gExport->cfg, frameIdx, dt);
    gExport->ssfr.renderFrame(gExport->cfg, gExport->fluid, gExport->scene, frameIdx, frameIdx * dt, 0);
    gExport->egl.setPresentationTimeNs(ptsNs);
    return gExport->egl.swapBuffers() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_fluidrenderer_app_NativeFluidRenderer_nativeStopExport(JNIEnv*, jobject) {
    if (gExport) {
        gExport->egl.makeCurrent();
        gExport->ssfr.release();
        gExport->scene.release();
        gExport->fluid.release();
        gExport->egl.release();
        gExport.reset();
    }
}

JNIEXPORT void JNICALL
Java_com_fluidrenderer_app_NativeFluidRenderer_nativeReleasePreview(JNIEnv*, jobject) {
    if (gPreview) {
        gPreview->ssfr.release();
        gPreview->scene.release();
        gPreview->fluid.release();
        gPreview.reset();
    }
}

} // extern "C"
