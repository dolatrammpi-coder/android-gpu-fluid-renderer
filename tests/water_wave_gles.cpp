#include "WaterWaves.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>

static GLuint compile(GLenum type, const std::string& source) {
    GLuint shader = glCreateShader(type); const char* p = source.c_str();
    glShaderSource(shader, 1, &p, nullptr); glCompileShader(shader);
    GLint ok = 0; glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[4096]; glGetShaderInfoLog(shader, sizeof(log), nullptr, log); std::cerr << log; }
    assert(ok); return shader;
}
int main(int argc, char** argv) {
    assert(argc == 2);
    auto platform = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay display = platform ? platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major, minor; assert(eglInitialize(display, &major, &minor));
    assert(eglBindAPI(EGL_OPENGL_ES_API));
    const EGLint configAttrs[] = {EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_NONE};
    EGLConfig config; EGLint count; assert(eglChooseConfig(display,configAttrs,&config,1,&count) && count);
    const EGLint contextAttrs[] = {EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    const EGLint surfaceAttrs[] = {EGL_WIDTH,1,EGL_HEIGHT,1,EGL_NONE};
    auto context = eglCreateContext(display,config,EGL_NO_CONTEXT,contextAttrs);
    auto surface = eglCreatePbufferSurface(display,config,surfaceAttrs);
    assert(eglMakeCurrent(display,surface,surface,context));
    std::ifstream file(argv[1]); std::stringstream text; text << file.rdbuf(); const auto source = text.str();
    const auto first = source.find("// PRISM_WAVE_KERNELS_BEGIN"), last = source.find("// PRISM_WAVE_KERNELS_END");
    assert(first != std::string::npos && last > first);
    const auto kernels = source.substr(first,last-first);
    const auto vertex = compile(GL_VERTEX_SHADER, std::string(R"(#version 310 es
precision highp float;
layout(location=0) in vec3 aData;
uniform vec4 uWaterWaveParams, uHit;
uniform vec2 uWaterWaveDirection;
uniform vec2 uWaterCurrentVelocity;
uniform float uAge;
out vec4 ambientResult, impactResult;
out vec2 currentResult;
)") + kernels + R"(
void main() {
    ambientResult = prismAmbientWave(aData.xz,aData.y);
    impactResult = vec4(prismImpactWave(uHit,uAge,aData.xz),0.0);
    currentResult = prismCurrentCoordinates(aData.xz,aData.y);
    gl_Position = vec4(0,0,0,1);
})");
    const auto fragment = compile(GL_FRAGMENT_SHADER,"#version 310 es\nprecision highp float;out vec4 color;void main(){color=vec4(1);}");
    const GLuint program = glCreateProgram(); glAttachShader(program,vertex); glAttachShader(program,fragment);
    const char* varyings[] = {"ambientResult","impactResult","currentResult"};
    glTransformFeedbackVaryings(program,3,varyings,GL_INTERLEAVED_ATTRIBS); glLinkProgram(program);
    GLint linked = 0; glGetProgramiv(program,GL_LINK_STATUS,&linked); assert(linked); glUseProgram(program);
    GLuint vao, buffer; glGenVertexArrays(1,&vao); glBindVertexArray(vao);
    glGenBuffers(1,&buffer); glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buffer);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER,10*sizeof(float),nullptr,GL_DYNAMIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,buffer); glEnable(GL_RASTERIZER_DISCARD);
    for (int i = 0; i < 120; ++i) {
        WaterWaveConfig cfg; cfg.amplitude = i % 5 ? .12f : 0;
        cfg.wavelength = 2.5f + (i % 7); cfg.speed = (i % 4) * .5f;
        cfg.direction = glm::normalize(glm::vec3(.2f+(i%3),0,.6f));
        const glm::vec2 point((i % 13) * .23f, (i % 17) * -.18f);
        const float time = i * .17f, age = (i % 15) * .22f - .1f;
        const glm::vec4 hit(.1f,-.4f,.1f+(i%5)*.15f,.65f);
        const glm::vec2 currents[] = {{0,0},{0,.3f},{.4f,0},{-.2f,.1f},{0,-.5f},{.1f,-.4f}};
        const auto current = currents[i % 6];
        glUniform4f(glGetUniformLocation(program,"uWaterWaveParams"),cfg.amplitude,cfg.wavelength,cfg.speed,0);
        glUniform2f(glGetUniformLocation(program,"uWaterWaveDirection"),cfg.direction.x,cfg.direction.z);
        glUniform2f(glGetUniformLocation(program,"uWaterCurrentVelocity"),current.x,current.y);
        glUniform4f(glGetUniformLocation(program,"uHit"),hit.x,hit.y,hit.z,hit.w);
        glUniform1f(glGetUniformLocation(program,"uAge"),age);
        glVertexAttrib3f(0,point.x,time,point.y);
        glBeginTransformFeedback(GL_POINTS); glDrawArrays(GL_POINTS,0,1); glEndTransformFeedback(); glFinish();
        float result[10]; const void* mapped = glMapBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,0,sizeof(result),GL_MAP_READ_BIT);
        assert(mapped); std::memcpy(result,mapped,sizeof(result)); glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER);
        const auto ambient = scenephysics::ambientWaterWave(cfg,point,time,current);
        const auto impact = scenephysics::impactWaterWave(hit,age,point,current);
        const auto uv = scenephysics::currentTextureCoordinates(point,time,current);
        const float expected[] = {ambient.height,ambient.slope.x,ambient.slope.y,ambient.verticalVelocity,
                                  impact.height,impact.slope.x,impact.slope.y,0,uv.x,uv.y};
        for (int j = 0; j < 10; ++j) {
            if (std::fabs(result[j]-expected[j]) > 0.0005f) {
                std::cerr << "Wave CPU/GPU mismatch " << i << ':' << j << " GPU=" << result[j] << " CPU=" << expected[j] << '\n';
                return 1;
            }
        }
        assert(glGetError()==GL_NO_ERROR);
    }
    glDeleteBuffers(1,&buffer); glDeleteVertexArrays(1,&vao); glDeleteProgram(program);
    glDeleteShader(vertex); glDeleteShader(fragment);
    eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroySurface(display,surface); eglDestroyContext(display,context); eglTerminate(display);
    std::cout << "PASS: 120 CPU/GPU advected wave and current-coordinate comparisons\n";
}
