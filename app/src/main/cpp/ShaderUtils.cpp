#include "ShaderUtils.h"
#include <android/log.h>
#include <fstream>
#include <sstream>
#include <regex>
#include <iterator>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "FluidShader", __VA_ARGS__)

namespace ShaderUtils {

std::string readTextFile(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        LOGE("Failed to open shader file: %s", path.c_str());
        return "";
    }
    std::stringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

GLuint compileShader(GLenum type, const std::string& source, const std::string& label) {
    if (source.empty()) return 0;
    GLuint shader = glCreateShader(type);
    const char* src = source.c_str();
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &len);
        std::string log(len > 0 ? len : 1, '\0');
        glGetShaderInfoLog(shader, len, nullptr, log.data());
        LOGE("Compile error in %s: %s", label.c_str(), log.c_str());
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint linkComputeProgram(const std::string& compPath) {
    GLuint cs = compileShader(GL_COMPUTE_SHADER, readTextFile(compPath), compPath);
    if (!cs) return 0;
    GLuint prog = glCreateProgram();
    glAttachShader(prog, cs);
    glLinkProgram(prog);
    glDeleteShader(cs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::string log(len > 0 ? len : 1, '\0');
        glGetProgramInfoLog(prog, len, nullptr, log.data());
        LOGE("Link error in compute %s: %s", compPath.c_str(), log.c_str());
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

GLuint linkGraphicsProgram(const std::string& vertPath, const std::string& fragPath) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, readTextFile(vertPath), vertPath);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, readTextFile(fragPath), fragPath);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::string log(len > 0 ? len : 1, '\0');
        glGetProgramInfoLog(prog, len, nullptr, log.data());
        LOGE("Link error in %s + %s: %s", vertPath.c_str(), fragPath.c_str(), log.c_str());
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}


GLuint linkPickingProgram(const std::string& vertPath,const std::string& fragPath) {
    auto fragment=readTextFile(fragPath);
    // Wrap the actual project fragment entry point. Its discards, UV transforms,
    // alpha masks and custom visibility survive; only the final colour is replaced.
    const std::regex output(R"(\bout\s+(?:(?:highp|mediump|lowp)\s+)?vec4\s+([A-Za-z_][A-Za-z0-9_]*)\s*;)");
    std::smatch match;
    if(!std::regex_search(fragment,match,output) || std::distance(std::sregex_iterator(fragment.begin(),fragment.end(),output),std::sregex_iterator())!=1) {
        LOGE("Exact picking requires one vec4 fragment output: %s",fragPath.c_str());return 0;
    }
    const auto name=match[1].str();const auto versionAt=fragment.find("#version");
    if(versionAt==std::string::npos)return 0;
    const auto versionEnd=fragment.find('\n',versionAt);if(versionEnd==std::string::npos)return 0;
    fragment.insert(versionEnd+1,"#define main prismEditorSurfaceMain\n");
    fragment+="\n#undef main\nuniform highp vec4 uPrismEditorPickColor;\nuniform highp float uPrismEditorPickAlpha;\nvoid main(){prismEditorSurfaceMain();if(!("+name+".a>=uPrismEditorPickAlpha))discard;"+name+"=uPrismEditorPickColor;}\n";
    GLuint vs=compileShader(GL_VERTEX_SHADER,readTextFile(vertPath),vertPath+" [exact picking]");
    GLuint fs=compileShader(GL_FRAGMENT_SHADER,fragment,fragPath+" [exact picking]");
    if(!vs || !fs){if(vs)glDeleteShader(vs);if(fs)glDeleteShader(fs);return 0;}
    GLuint program=glCreateProgram();glAttachShader(program,vs);glAttachShader(program,fs);glLinkProgram(program);glDeleteShader(vs);glDeleteShader(fs);
    GLint ok=0;glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(!ok){GLint size=0;glGetProgramiv(program,GL_INFO_LOG_LENGTH,&size);std::string log(size>0?size:1,'\0');glGetProgramInfoLog(program,size,nullptr,log.data());LOGE("Exact picking link failed: %s",log.c_str());glDeleteProgram(program);return 0;}
    return program;
}

} // namespace ShaderUtils
