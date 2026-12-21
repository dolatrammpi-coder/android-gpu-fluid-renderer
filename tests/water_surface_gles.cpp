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
    const auto vertex=compile(GL_VERTEX_SHADER,source);
    const auto fragment = compile(GL_FRAGMENT_SHADER,"#version 310 es\nprecision highp float;out vec4 color;void main(){color=vec4(1);}");
    const GLuint program = glCreateProgram(); glAttachShader(program,vertex); glAttachShader(program,fragment);
    const char* varyings[]={"vWorldPos"};
    glTransformFeedbackVaryings(program,1,varyings,GL_INTERLEAVED_ATTRIBS);glLinkProgram(program);
    GLint linked=0;glGetProgramiv(program,GL_LINK_STATUS,&linked);
    if(!linked){char log[4096];glGetProgramInfoLog(program,4096,nullptr,log);std::cerr<<log;}
    assert(linked);glUseProgram(program);
    auto loc=[&](const char* n){return glGetUniformLocation(program,n);};
    const glm::mat4 identity(1);const glm::mat3 normal(1);
    for(const char* n:{"uModel","uView","uProjection","uLightSpaceMatrix"})
        glUniformMatrix4fv(loc(n),1,GL_FALSE,&identity[0][0]);
    glUniformMatrix3fv(loc("uNormalMatrix"),1,GL_FALSE,&normal[0][0]);
    GLuint texture;glGenTextures(1,&texture);glActiveTexture(GL_TEXTURE7);glBindTexture(GL_TEXTURE_2D,texture);
    const float pixels[]={.08f,0,0,0,.08f,0,0,0,.08f,0,0,0,.08f,0,0,0};
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,2,2,0,GL_RGBA,GL_FLOAT,pixels);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glUniform1i(loc("uWetMudAlbedoTex"),7);
    glUniform1i(loc("uWetnessTex"),7);
    glUniform4f(loc("uWaveBounds"),-1,-1,2,2);
    glUniform4f(loc("uShorelineBounds"),-1,-1,2,2);
    GLuint vao,buffer;glGenVertexArrays(1,&vao);glBindVertexArray(vao);
    glGenBuffers(1,&buffer);glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buffer);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER,3*sizeof(float),nullptr,GL_DYNAMIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,buffer);glEnable(GL_RASTERIZER_DISCARD);
    for(int i=0;i<24;++i) {
        WaterWaveConfig cfg;cfg.amplitude=.04f;cfg.wavelength=1.2f;cfg.speed=.7f;
        cfg.direction={1,0,0};const glm::vec2 p(.2f,-.1f),flow(.1f,0);
        const float t=i*.1f;const bool enabled=i%3!=0,shore=i%3==2;
        glUniform1i(loc("uDisplaceWater"),enabled);glUniform1i(loc("uFitShoreline"),shore);
        glUniform4f(loc("uWaterWaveParams"),cfg.amplitude,cfg.wavelength,cfg.speed,0);
        glUniform2f(loc("uWaterWaveDirection"),1,0);glUniform2f(loc("uWaterCurrentVelocity"),flow.x,flow.y);
        glUniform1f(loc("uSceneTime"),t);
        glVertexAttrib3f(0,p.x,0,p.y);
        glBeginTransformFeedback(GL_POINTS);glDrawArrays(GL_POINTS,0,1);glEndTransformFeedback();glFinish();
        float result[3];auto mapped=glMapBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,0,sizeof(result),GL_MAP_READ_BIT);
        assert(mapped);std::memcpy(result,mapped,sizeof(result));glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER);
        const float mask=shore?glm::smoothstep(.015f,.20f,.08f):1.f;
        const float height=enabled?(.08f+scenephysics::ambientWaterWave(cfg,p,t,flow).height)*mask:0;
        assert(std::fabs(result[1]-height)<.0001f && std::fabs(result[0]-p.x)<1e-6f && std::fabs(result[2]-p.y)<1e-6f);
        assert(glGetError()==GL_NO_ERROR);
    }
    glDeleteTextures(1,&texture);
    glDeleteBuffers(1,&buffer); glDeleteVertexArrays(1,&vao); glDeleteProgram(program);
    glDeleteShader(vertex); glDeleteShader(fragment);
    eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroySurface(display,surface); eglDestroyContext(display,context); eglTerminate(display);
    std::cout << "PASS: actual water vertex height, shared swell, shore taper and geometry-off control\n";
}
