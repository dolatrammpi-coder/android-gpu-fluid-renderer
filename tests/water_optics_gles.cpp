#include "WaterWaves.h"
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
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
    const auto first=source.find("// PRISM_WATER_OPTICS_BEGIN"),last=source.find("// PRISM_WATER_OPTICS_END");
    assert(first!=std::string::npos && last>first);
    const auto kernels=source.substr(first,last-first);
    const auto vertex=compile(GL_VERTEX_SHADER,std::string(R"(#version 310 es
precision highp float;
precision highp int;
uniform highp sampler2D uBankDepth,uBankColor;
uniform mat4 uProjection,uInvProj;
uniform int uPro;
uniform vec3 uOrigin,uRay,uPlaneNormal;
uniform vec2 uScreenUV,uOffset;
out vec4 opticsResult;
)")+kernels+R"(
void main(){
 vec3 hit=waterTrace(uOrigin,uRay);
 vec2 refracted=waterRefractUV(uScreenUV,uOffset,uOrigin,uPlaneNormal);
 opticsResult=vec4(hit.z,refracted,0);
 gl_Position=vec4(0,0,0,1);
})");
    const auto fragment = compile(GL_FRAGMENT_SHADER,"#version 310 es\nprecision highp float;out vec4 color;void main(){color=vec4(1);}");
    const GLuint program = glCreateProgram(); glAttachShader(program,vertex); glAttachShader(program,fragment);
    const char* varyings[]={"opticsResult"};
    glTransformFeedbackVaryings(program,1,varyings,GL_INTERLEAVED_ATTRIBS);glLinkProgram(program);
    GLint linked=0;glGetProgramiv(program,GL_LINK_STATUS,&linked);
    if(!linked){char log[4096];glGetProgramInfoLog(program,4096,nullptr,log);std::cerr<<log;}
    assert(linked);glUseProgram(program);
    auto loc=[&](const char* n){return glGetUniformLocation(program,n);};
    GLuint vao,buffer,texture;glGenVertexArrays(1,&vao);glBindVertexArray(vao);
    glGenBuffers(1,&buffer);glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buffer);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER,4*sizeof(float),nullptr,GL_DYNAMIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,buffer);glEnable(GL_RASTERIZER_DISCARD);
    glGenTextures(1,&texture);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glUniform1i(loc("uBankDepth"),0);glUniform1i(loc("uBankColor"),0);
    auto measure=[&](glm::vec3 origin,glm::vec3 ray,glm::vec2 offset) {
        glUniform3f(loc("uOrigin"),origin.x,origin.y,origin.z);
        glUniform3f(loc("uRay"),ray.x,ray.y,ray.z);
        glUniform2f(loc("uScreenUV"),.5,.5);glUniform2f(loc("uOffset"),offset.x,offset.y);
        glUniform3f(loc("uPlaneNormal"),0,0,1);
        glBeginTransformFeedback(GL_POINTS);glDrawArrays(GL_POINTS,0,1);glEndTransformFeedback();glFinish();
        glm::vec4 out;
        auto p=glMapBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,0,sizeof(out),GL_MAP_READ_BIT);
        assert(p);std::memcpy(&out,p,sizeof(out));glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER);
        assert(glGetError()==GL_NO_ERROR);return out;
    };
    for(bool ortho:{false,true}) {
        const auto projection=ortho?glm::ortho(-2.f,2.f,-2.f,2.f,.1f,10.f):glm::perspective(glm::radians(60.f),1.f,.1f,10.f);
        const auto inverse=glm::inverse(projection);
        glUniformMatrix4fv(loc("uProjection"),1,GL_FALSE,&projection[0][0]);
        glUniformMatrix4fv(loc("uInvProj"),1,GL_FALSE,&inverse[0][0]);
        auto depth=[&](float z){auto v=projection*glm::vec4(0,0,z,1);return (v.z/v.w+1)*.5f;};
        std::vector<float> pixels(64*64,depth(-2));
        auto upload=[&]{glTexImage2D(GL_TEXTURE_2D,0,GL_R32F,64,64,0,GL_RED,GL_FLOAT,pixels.data());};
        upload();
        assert(measure({0,0,-1},{0,0,-1},{.2f,0}).x>.95f);
        assert(measure({0,0,-3},{0,0,-1},{.2f,0}).x==0); // self/inside rejection
        assert(measure({0,0,-1},{1,0,0},{.2f,0}).x==0); // offscreen
        auto clear=measure({0,0,-1},{0,0,-1},{.2f,0});
        assert(std::fabs(clear.y-.7f)<1e-5f);
        // A foreground wall starts just right of centre. A refracted ray must
        // shorten its screen offset instead of sampling this above-water wall.
        for(int y=0;y<64;++y)for(int x=38;x<64;++x)pixels[y*64+x]=depth(-.5f);
        upload();
        auto blocked=measure({0,0,-1},{0,0,-1},{.2f,0});
        assert(blocked.y>=.5f && blocked.y<.6f && std::fabs(blocked.z-.5f)<1e-6f);
        pixels.assign(64*64,1);upload();
        assert(measure({0,0,-1},{0,0,-1},{.2f,0}).x==0); // no sky-depth hit
    }
    glDeleteTextures(1,&texture);
    glDeleteBuffers(1,&buffer); glDeleteVertexArrays(1,&vao); glDeleteProgram(program);
    glDeleteShader(vertex); glDeleteShader(fragment);
    eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroySurface(display,surface); eglDestroyContext(display,context); eglTerminate(display);
    std::cout << "PASS: reflection depth crossing, self/sky/edge rejection and foreground-safe refraction in perspective and orthographic views\n";
}
