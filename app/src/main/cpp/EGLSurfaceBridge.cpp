#include "EGLSurfaceBridge.h"
#include <android/log.h>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "EGLBridge", __VA_ARGS__)

bool EGLSurfaceBridge::init(ANativeWindow* encoderWindow) {
    release();
    display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display_ == EGL_NO_DISPLAY) return false;
    EGLint maj = 0, min = 0;
    if (!eglInitialize(display_, &maj, &min)) return false;

    const EGLint configAttribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24,
        EGL_RECORDABLE_ANDROID, 1,
        EGL_NONE
    };
    EGLConfig config = nullptr;
    EGLint numConfigs = 0;
    if (!eglChooseConfig(display_, configAttribs, &config, 1, &numConfigs) || numConfigs < 1) {
        LOGE("eglChooseConfig failed for recordable GLES3 surface");
        return false;
    }

    const EGLint ctxAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, ctxAttribs);
    if (context_ == EGL_NO_CONTEXT) return false;

    surface_ = eglCreateWindowSurface(display_, config, encoderWindow, nullptr);
    if (surface_ == EGL_NO_SURFACE) return false;

    eglPresentationTimeANDROID_ = reinterpret_cast<PFNEGLPRESENTATIONTIMEANDROIDPROC>(
        eglGetProcAddress("eglPresentationTimeANDROID"));

    return eglPresentationTimeANDROID_ && makeCurrent();
}

bool EGLSurfaceBridge::makeCurrent() {
    if (display_ != EGL_NO_DISPLAY && surface_ != EGL_NO_SURFACE && context_ != EGL_NO_CONTEXT) {
        return eglMakeCurrent(display_, surface_, surface_, context_) == EGL_TRUE;
    }
    return false;
}

bool EGLSurfaceBridge::setPresentationTimeNs(int64_t ptsNs) {
    if (eglPresentationTimeANDROID_ && display_ != EGL_NO_DISPLAY && surface_ != EGL_NO_SURFACE) {
        return eglPresentationTimeANDROID_(display_, surface_, ptsNs) == EGL_TRUE;
    }
    return false;
}

bool EGLSurfaceBridge::swapBuffers() {
    return eglSwapBuffers(display_, surface_) == EGL_TRUE;
}

void EGLSurfaceBridge::release() {
    if (display_ != EGL_NO_DISPLAY) {
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
        if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
        eglTerminate(display_);
    }
    display_ = EGL_NO_DISPLAY;
    context_ = EGL_NO_CONTEXT;
    surface_ = EGL_NO_SURFACE;
    eglPresentationTimeANDROID_ = nullptr;
}
