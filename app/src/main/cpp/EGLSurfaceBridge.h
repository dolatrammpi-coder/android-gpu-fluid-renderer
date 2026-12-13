#pragma once
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <android/native_window.h>
#include <cstdint>

class EGLSurfaceBridge {
public:
    bool init(ANativeWindow* encoderWindow);
    void makeCurrent();
    void setPresentationTimeNs(int64_t ptsNs);
    bool swapBuffers();
    void release();

private:
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;
    PFNEGLPRESENTATIONTIMEANDROIDPROC eglPresentationTimeANDROID_ = nullptr;
};
