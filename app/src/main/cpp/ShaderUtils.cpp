#include "ShaderUtils.h"
#include <android/log.h>
#include <fstream>
#include <sstream>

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

} // namespace ShaderUtils
