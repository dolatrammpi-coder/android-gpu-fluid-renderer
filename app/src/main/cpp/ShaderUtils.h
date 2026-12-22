#pragma once
#include <GLES3/gl32.h>
#include <string>

namespace ShaderUtils {
    std::string readTextFile(const std::string& path);
    GLuint compileShader(GLenum type, const std::string& source, const std::string& label);
    GLuint linkComputeProgram(const std::string& compPath);
    GLuint linkPickingProgram(const std::string& vertPath, const std::string& fragPath);
    GLuint linkGraphicsProgram(const std::string& vertPath, const std::string& fragPath);
}
