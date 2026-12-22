#include <jni.h>
#include <android/native_window_jni.h>
#include <memory>
#include <mutex>
#include <thread>
#include <cmath>
#include <string>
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
    EGLContext ownerContext = EGL_NO_CONTEXT;
    std::thread::id ownerThread = std::this_thread::get_id();
    int lastSimulationFrame = -1;
    float lastFrameDt = 0.0f;
    std::string captureSnapshot;
    bool loaded = false;
};

static std::unique_ptr<RenderSession> gPreview;
static std::unique_ptr<RenderSession> gExport;
static std::mutex gPreviewMutex, gExportMutex;
static std::string gPreviewError, gExportError;

// Delete GL objects only in their owning context. A lost context already frees its objects;
// deleting their old integer IDs in a replacement context could delete unrelated new objects.
static void releaseObjects(RenderSession& session) {
    if (session.ownerContext != EGL_NO_CONTEXT && session.ownerContext == eglGetCurrentContext()) {
        session.ssfr.release();
        session.scene.release();
        session.fluid.release();
    }
    session.loaded = false;
}

static bool initializeSession(RenderSession& session, const char* directory, int width, int height,
                              int quality, int look, bool exporting, std::string& error) {
    error.clear();
    session.ownerContext = eglGetCurrentContext();
    if (session.ownerContext == EGL_NO_CONTEXT) {
        error = "No current OpenGL ES context";
        return false;
    }
    session.caps.probe();
    if (!session.caps.supportsCompute) {
        error = "This renderer requires OpenGL ES 3.1 or newer";
        return false;
    }
    if (!session.cfg.loadFromDirectory(directory, look)) {
        error = session.cfg.getLastError();
        if (error.empty()) error = "Could not read the project configuration";
        return false;
    }
    if (!session.scene.init(session.cfg)) {
        error = session.scene.getLastError();
        if (error.empty()) error = "Could not load the GLB scene";
        return false;
    }
    session.cfg.offline = exporting;
    if (session.cfg.fluidEnabled && !session.fluid.init(session.cfg, session.caps, quality)) {
        error = session.fluid.getLastError();
        return false;
    }
    const float scale = quality == 2 ? session.cfg.presetHigh.fluidBufferScale
                      : quality == 0 ? session.cfg.presetLow.fluidBufferScale
                      : session.cfg.presetMedium.fluidBufferScale;
    if (!session.ssfr.init(session.cfg, session.caps, width, height, scale)) {
        error = session.ssfr.getLastError();
        return false;
    }
    session.loaded = true;
    return true;
}

static bool drawFrame(RenderSession& session, int frameIndex, float fps, std::string& error) {
    if (!session.loaded) return false;
    if (session.ownerContext != eglGetCurrentContext()) {
        error = "The render session does not belong to the current EGL context";
        return false;
    }
    if (frameIndex < 0 || !std::isfinite(fps) || fps < 1.0f || fps > 240.0f) {
        error = "Invalid frame number or frame rate";
        return false;
    }
    const float dt = 1.0f / fps;
    if (session.cfg.fluidEnabled) {
        if (frameIndex < session.lastSimulationFrame || std::fabs(dt - session.lastFrameDt) > 1.0e-7f) {
            session.fluid.reset();
            session.lastSimulationFrame = -1;
        }
        // Replay skipped frames from a known dry state. Jumping to a saved frame number alone
        // does not restore particle velocities, emitter counters or persistent wetness maps.
        for (int frame = session.lastSimulationFrame + 1; frame <= frameIndex; ++frame) {
            session.fluid.stepFrame(session.cfg, frame, dt);
        }
    }
    session.lastSimulationFrame = frameIndex;
    session.lastFrameDt = dt;
    if (!session.ssfr.renderFrame(session.cfg, session.fluid, session.scene, frameIndex, frameIndex * dt, 0)) {
        error = session.ssfr.getLastError();
        session.loaded = false;
        return false;
    }
    return true;
}

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeLoadPreview(
        JNIEnv* env, jobject, jstring jDir, jint width, jint height, jint qualityIdx, jint look) {
    std::lock_guard<std::mutex> lock(gPreviewMutex);
    if (gPreview) { releaseObjects(*gPreview); gPreview.reset(); }
    if (!jDir) { gPreviewError = "No project directory"; return JNI_FALSE; }
    const char* dir = env->GetStringUTFChars(jDir, nullptr);
    if (!dir) return JNI_FALSE;
    gPreview = std::make_unique<RenderSession>();
    const bool ok = initializeSession(*gPreview, dir, width, height, qualityIdx, look, false, gPreviewError);
    env->ReleaseStringUTFChars(jDir, dir);
    if (!ok) { releaseObjects(*gPreview); gPreview.reset(); }
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeStepPreviewFrame(
        JNIEnv*, jobject, jint frameIdx, jfloat fps) {
    std::lock_guard<std::mutex> lock(gPreviewMutex);
    if (!gPreview) return JNI_FALSE;
    return drawFrame(*gPreview, frameIdx, fps, gPreviewError) ? JNI_TRUE : JNI_FALSE;
}

// Render the same sampled scene into a temporary full-resolution target.
// Existing preview simulation state is reused at the exact displayed timestamp.
JNIEXPORT jbyteArray JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeCaptureFrame(
        JNIEnv* env,jobject,jint width,jint height,jint frame,jfloat fps) {
    std::lock_guard<std::mutex> lock(gPreviewMutex);
    if(!gPreview || !gPreview->loaded || width<64 || height<64 || width>1920 || height>1920 ||
            int64_t(width)*height>2073600 || fps<1 || fps>240 || !std::isfinite(fps) || frame<0 ||
            gPreview->ownerContext!=eglGetCurrentContext())return nullptr;
    auto& session=*gPreview;session.captureSnapshot.clear();
    GLint oldDraw=0,oldRead=0,viewport[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&oldDraw);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&oldRead);
    glGetIntegerv(GL_VIEWPORT,viewport);
    GLuint fbo=0,texture=0;glGenFramebuffers(1,&fbo);glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    SSFRRenderer capture;
    bool ok=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    if(ok)ok=capture.init(session.cfg,session.caps,width,height,.5f);
    if(ok)ok=capture.renderFrame(session.cfg,session.fluid,session.scene,frame,frame/fps,fbo);
    std::vector<unsigned char> pixels;
    if(ok) {
        pixels.resize(size_t(width)*height*4);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        ok=glGetError()==GL_NO_ERROR;
        if(ok)session.captureSnapshot=capture.editorSnapshot();
    }
    if(!ok)gPreviewError="Full-resolution capture failed: "+capture.getLastError();
    capture.release();glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&texture);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,GLuint(oldDraw));glBindFramebuffer(GL_READ_FRAMEBUFFER,GLuint(oldRead));
    glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    if(!ok)return nullptr;
    auto result=env->NewByteArray(jsize(pixels.size()));
    if(result)env->SetByteArrayRegion(result,0,jsize(pixels.size()),reinterpret_cast<const jbyte*>(pixels.data()));
    return result;
}
JNIEXPORT jstring JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeCaptureSnapshot(JNIEnv* env,jobject) {
    std::lock_guard<std::mutex> lock(gPreviewMutex);
    return env->NewStringUTF(gPreview?gPreview->captureSnapshot.c_str():"{}");
}

JNIEXPORT void JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeSelectPreviewModel(
        JNIEnv*,jobject,jint index,jint node,jboolean inspect) {
    std::lock_guard<std::mutex> lock(gPreviewMutex);
    if(gPreview){gPreview->scene.selectEditorModel(index,node);gPreview->cfg.editorInspect=inspect;}
}

JNIEXPORT jstring JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeEditorSnapshot(JNIEnv* env,jobject) {
    std::lock_guard<std::mutex> lock(gPreviewMutex);
    return env->NewStringUTF(gPreview?gPreview->ssfr.editorSnapshot().c_str():"{}");
}
JNIEXPORT jstring JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativePickPreview(JNIEnv* env,jobject,jfloat x,jfloat y,jstring excluded,jfloat alpha,jboolean opaqueOnly) {
    std::lock_guard<std::mutex> lock(gPreviewMutex);
    if(!gPreview || !gPreview->loaded || gPreview->ownerContext!=eglGetCurrentContext() || gPreview->ownerThread!=std::this_thread::get_id())
        return env->NewStringUTF("{\"error\":\"Preview context is not ready\"}");
    if(!excluded || env->GetStringUTFLength(excluded)>16384)return env->NewStringUTF("{\"error\":\"Invalid surface-cycle request\"}");
    const char* bytes=env->GetStringUTFChars(excluded,nullptr);if(!bytes)return nullptr;
    const auto result=gPreview->ssfr.pickSurface(gPreview->cfg,gPreview->scene,x,y,bytes,alpha,opaqueOnly==JNI_TRUE);
    env->ReleaseStringUTFChars(excluded,bytes);return env->NewStringUTF(result.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeValidateControl(JNIEnv* env,jobject,jstring root,jstring layer,jint look) {
    if(!root || !layer || env->GetStringUTFLength(layer)>4194304)return env->NewStringUTF("Invalid control layer");
    const char* dir=env->GetStringUTFChars(root,nullptr);if(!dir)return nullptr;
    const char* bytes=env->GetStringUTFChars(layer,nullptr);if(!bytes){env->ReleaseStringUTFChars(root,dir);return nullptr;}
    ProjectConfig config;const bool ok=config.loadFromDirectory(dir,look,bytes);
    env->ReleaseStringUTFChars(root,dir);env->ReleaseStringUTFChars(layer,bytes);
    return env->NewStringUTF(ok?"":config.getLastError().c_str());
}

JNIEXPORT jboolean JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativePreviewLayer(JNIEnv* env,jobject,jstring layer) {
    std::lock_guard<std::mutex> lock(gPreviewMutex);
    if(!gPreview || !layer)return JNI_FALSE;
    const char* bytes=env->GetStringUTFChars(layer,nullptr);if(!bytes)return JNI_FALSE;
    ProjectConfig next;const bool ok=next.loadFromDirectory(gPreview->cfg.rootDir,gPreview->cfg.look,bytes);
    env->ReleaseStringUTFChars(layer,bytes);
    if(!ok){gPreviewError=next.getLastError();return JNI_FALSE;}
    if(!gPreview->scene.prepareDraft(gPreview->cfg,next)){gPreviewError=gPreview->scene.getLastError();return JNI_FALSE;}
    gPreview->ssfr.invalidateEditorPick();
    next.editorInspect=true;if(next.editorLive)gPreview->scene.editorGeometryChanged();gPreview->cfg=std::move(next);return JNI_TRUE;
}

JNIEXPORT jstring JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeLastError(JNIEnv* env, jobject, jboolean isExport) {
    std::lock_guard<std::mutex> lock(isExport ? gExportMutex : gPreviewMutex);
    return env->NewStringUTF((isExport ? gExportError : gPreviewError).c_str());
}

JNIEXPORT jfloatArray JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeGetTimings(JNIEnv* env, jobject, jboolean isExport) {
    std::lock_guard<std::mutex> lock(isExport ? gExportMutex : gPreviewMutex);
    auto* s = isExport ? gExport.get() : gPreview.get();
    const jfloat values[2] = {s ? s->fluid.getLastSimMs() : 0.0f, s ? s->ssfr.getLastGpuMs() : 0.0f};
    jfloatArray result = env->NewFloatArray(2);
    if (result) env->SetFloatArrayRegion(result, 0, 2, values);
    return result;
}

JNIEXPORT jboolean JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeStartExport(
        JNIEnv* env, jobject, jobject surface, jstring jDir, jint width, jint height, jint qualityIdx, jint look) {
    std::lock_guard<std::mutex> lock(gExportMutex);
    // Native sessions outlive an Activity while its export worker finishes cancelling.
    // A replacement Activity must not release a context still current on that worker.
    if (gExport && gExport->ownerThread != std::this_thread::get_id()) {
        gExportError = "Another render is still finishing. Wait for it to stop, then retry.";
        return JNI_FALSE;
    }
    if (gExport) {
        gExport->egl.makeCurrent();
        releaseObjects(*gExport);
        gExport->egl.release();
        gExport.reset();
    }
    gExportError.clear();
    if (!surface || !jDir) { gExportError = "Missing encoder surface or project directory"; return JNI_FALSE; }
    ANativeWindow* window = ANativeWindow_fromSurface(env, surface);
    if (!window) { gExportError = "Could not acquire the hardware encoder surface"; return JNI_FALSE; }
    gExport = std::make_unique<RenderSession>();
    const bool eglReady = gExport->egl.init(window);
    ANativeWindow_release(window);
    if (!eglReady) {
        gExportError = "Could not initialize an EGL context on the encoder surface";
        gExport->egl.release();
        gExport.reset();
        return JNI_FALSE;
    }
    const char* dir = env->GetStringUTFChars(jDir, nullptr);
    bool ok = false;
    if (dir) {
        ok = initializeSession(*gExport, dir, width, height, qualityIdx, look, true, gExportError);
        env->ReleaseStringUTFChars(jDir, dir);
    }
    if (!ok) {
        releaseObjects(*gExport);
        gExport->egl.release();
        gExport.reset();
    }
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeRenderExportFrame(
        JNIEnv*, jobject, jint frameIdx, jfloat fps, jlong ptsNs) {
    std::lock_guard<std::mutex> lock(gExportMutex);
    if (!gExport || !gExport->loaded) return JNI_FALSE;
    if (gExport->ownerThread != std::this_thread::get_id()) {
        gExportError = "This export belongs to another render task";
        return JNI_FALSE;
    }
    if (!gExport->egl.makeCurrent()) {
        gExportError = "EGL context was lost while exporting";
        return JNI_FALSE;
    }
    if (!drawFrame(*gExport, frameIdx, fps, gExportError)) return JNI_FALSE;
    if (!gExport->egl.setPresentationTimeNs(ptsNs) || !gExport->egl.swapBuffers()) {
        gExportError = "Could not submit a frame to the hardware encoder";
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeStopExport(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(gExportMutex);
    // A rejected start also reaches Kotlin's finally block. It may close only its own
    // encoder resources, never another Activity's still-running native export session.
    if (gExport && gExport->ownerThread != std::this_thread::get_id()) return;
    if (gExport) {
        gExport->egl.makeCurrent();
        releaseObjects(*gExport);
        gExport->egl.release();
        gExport.reset();
    }
}

JNIEXPORT void JNICALL
Java_com_shivakashyap_prismrender_NativeFluidRenderer_nativeReleasePreview(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(gPreviewMutex);
    if (gPreview) {
        releaseObjects(*gPreview);
        gPreview.reset();
    }
}

} // extern "C"
