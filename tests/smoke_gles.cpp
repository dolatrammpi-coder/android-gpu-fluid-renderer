#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include "ProjectConfig.h"
#include "GpuCapabilities.h"
#include "FluidEngine.h"
#include "GltfSceneRenderer.h"
#include "SSFRRenderer.h"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

// Exercise the real GLES shaders and render passes without JNI/MediaCodec.
// Software Mesa in CI is a correctness check, never a phone performance claim.
int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: smoke_gles PROJECT [PPM_PREFIX] [SECONDS ...]\n"; return 2; }
    constexpr int width = 180, height = 320;
    auto platformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay display = platformDisplay ? platformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                                         : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major, minor;
    if (!eglInitialize(display, &major, &minor)) { std::cerr << "EGL init failed\n"; return 3; }
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint configAttrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
    EGLConfig config;
    EGLint count;
    if (!eglChooseConfig(display, configAttrs, &config, 1, &count) || count == 0) return 4;
    const EGLint contextAttrs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    const EGLint surfaceAttrs[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttrs);
    EGLSurface surface = eglCreatePbufferSurface(display, config, surfaceAttrs);
    if (!eglMakeCurrent(display, surface, surface, context)) { std::cerr << "GLES 3.2 unavailable\n"; return 5; }
    std::cout << "GLES: " << glGetString(GL_VERSION) << " | " << glGetString(GL_RENDERER) << '\n';
    ProjectConfig cfg;
    const char* style = std::getenv("PRISM_STYLE");
    if (!cfg.loadFromDirectory(argv[1], style ? std::atoi(style) : 2)) { std::cerr << cfg.getLastError() << '\n'; return 6; }
    cfg.offline = cfg.look == 1;
    cfg.editorInspect=std::getenv("PRISM_EDITOR_DUMP")!=nullptr;
    GpuCapabilities caps;
    caps.probe();
    FluidEngine fluid;
    GltfSceneRenderer scene;
    SSFRRenderer renderer;
    if (cfg.fluidEnabled && !fluid.init(cfg, caps, 0)) { std::cerr << fluid.getLastError() << '\n'; return 7; }
    if (!scene.init(cfg)) { std::cerr << scene.getLastError() << '\n'; return 8; }
    if(const char* selection=std::getenv("PRISM_EDITOR_SELECT"))scene.selectEditorModel(std::atoi(selection));
    if (!renderer.init(cfg, caps, width, height, cfg.presetLow.fluidBufferScale)) { std::cerr << renderer.getLastError() << '\n'; return 9; }
    if (glGetError() != GL_NO_ERROR) { std::cerr << "GL error after initialization\n"; return 10; }
    std::vector<float> times;
    for (int i = 3; i < argc; ++i) times.push_back(std::strtof(argv[i], nullptr));
    if (times.empty()) times = {0.0f, 0.5f, 1.0f};
    int simulatedFrame = -1;
    int imageNumber = 0;
    const char* preRoll=std::getenv("PRISM_SCENE_PREROLL_FPS");
    const int sampleFps=preRoll?std::atoi(preRoll):0;
    int sceneSample=-1;
    for (float seconds : times) {
        if(imageNumber==1)if(const char* path=std::getenv("PRISM_EDITOR_LIVE_LAYER")) {
            std::ifstream in(path);const std::string layer((std::istreambuf_iterator<char>(in)),{});
            if(!cfg.loadFromDirectory(argv[1],style?std::atoi(style):2,layer)){std::cerr<<cfg.getLastError();return 17;}
            cfg.editorInspect=std::getenv("PRISM_EDITOR_DUMP")!=nullptr;
        }
        const int frame = int(std::lround(seconds * cfg.defaultFps));
        if(sampleFps>0) {
            for(int i=sceneSample+1;i<=int(seconds*sampleFps+1e-4);++i)
                if(!scene.updateAnimation(cfg,float(i)/sampleFps))return 15;
            sceneSample=int(seconds*sampleFps+1e-4);
        }
        if (cfg.fluidEnabled) {
            // Pre-roll is deterministic. No simulation time is skipped in this validation.
            for (int f = simulatedFrame + 1; f <= frame; ++f) fluid.stepFrame(cfg, f, 1.0f / cfg.defaultFps);
            simulatedFrame = frame;
        }
        if (!renderer.renderFrame(cfg, fluid, scene, frame, seconds)) { std::cerr << renderer.getLastError() << '\n'; return 11; }
        if(std::getenv("PRISM_EDITOR_DUMP") && argc>=3)std::ofstream(std::string(argv[2])+"_"+std::to_string(imageNumber)+".json")<<renderer.editorSnapshot();
        glFinish();
        std::vector<unsigned char> rgba(width * height * 4);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        const GLenum error = glGetError();
        if (error != GL_NO_ERROR) { std::cerr << "GL error " << error << " at t=" << seconds << '\n'; return 12; }
        unsigned long long checksum = 1469598103934665603ULL;
        size_t nonBlack = 0;
        for (size_t p = 0; p < rgba.size(); p += 4) {
            if (rgba[p] || rgba[p+1] || rgba[p+2]) ++nonBlack;
            for (int c = 0; c < 3; ++c) checksum = (checksum ^ rgba[p+c]) * 1099511628211ULL;
        }
        if (nonBlack == 0) { std::cerr << "Empty frame\n"; return 13; }
        std::cout << "t=" << seconds << " nonBlack=" << nonBlack << " checksum=" << checksum << '\n';
        if (argc >= 3 && std::string(argv[2]) != "-") {
            std::ofstream out(std::string(argv[2]) + "_" + std::to_string(imageNumber++) + ".ppm", std::ios::binary);
            out << "P6\n" << width << " " << height << "\n255\n";
            for (int y = height - 1; y >= 0; --y) for (int x = 0; x < width; ++x)
                out.write(reinterpret_cast<const char*>(&rgba[(y * width + x) * 4]), 3);
        }
    }
    renderer.release(); scene.release(); fluid.release();
    if (glGetError() != GL_NO_ERROR) return 14;
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(display, surface); eglDestroyContext(display, context); eglTerminate(display);
    return 0;
}
