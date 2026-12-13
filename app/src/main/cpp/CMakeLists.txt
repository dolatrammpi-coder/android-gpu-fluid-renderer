cmake_minimum_required(VERSION 3.22.1)
project(fluid_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(fluid_engine SHARED
    GpuCapabilities.cpp
    ShaderUtils.cpp
    ProjectConfig.cpp
    FluidEngine.cpp
    GltfSceneRenderer.cpp
    SSFRRenderer.cpp
    EGLSurfaceBridge.cpp
    NativeBridge.cpp
)

target_include_directories(fluid_engine PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/glm
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/tinygltf
)

target_compile_definitions(fluid_engine PRIVATE
    GLM_FORCE_RADIANS
    GLM_FORCE_DEPTH_ZERO_TO_ONE=0
    TINYGLTF_NOEXCEPTION
    JSON_NOEXCEPTION
)

find_library(GLES3_LIB GLESv3)
find_library(EGL_LIB EGL)
find_library(ANDROID_LIB android)
find_library(LOG_LIB log)

target_link_libraries(fluid_engine
    ${GLES3_LIB}
    ${EGL_LIB}
    ${ANDROID_LIB}
    ${LOG_LIB}
)
