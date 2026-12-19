#!/usr/bin/env bash
set -euo pipefail
RENDERER_REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$RENDERER_REPO_ROOT"
RENDERER_TEST_BUILD="${RENDERER_TEST_BUILD:-$(mktemp -d)}"
mkdir -p "$RENDERER_TEST_BUILD"
CPP=app/src/main/cpp
INCLUDES=(-Itests/support -I"$CPP" -I"$CPP/third_party/glm" -I"$CPP/third_party/tinygltf")
if [[ -n "${RENDERER_GLES_INCLUDE:-}" ]]; then INCLUDES+=(-I"$RENDERER_GLES_INCLUDE"); fi
FLAGS=(-std=c++17 -O1 -fno-exceptions -DTINYGLTF_NOEXCEPTION -DJSON_NOEXCEPTION)
LIBS=(-l:libEGL.so.1 -l:libGLESv2.so.2)

g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/project_config_test.cpp "$CPP/ProjectConfig.cpp" -o "$RENDERER_TEST_BUILD/project_config_test"
"$RENDERER_TEST_BUILD/project_config_test" "$@"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/gltf_runtime_test.cpp -o "$RENDERER_TEST_BUILD/gltf_runtime_test"
"$RENDERER_TEST_BUILD/gltf_runtime_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/water_state_gles.cpp "$CPP/ProjectConfig.cpp" "$CPP/FluidEngine.cpp" "$CPP/GpuCapabilities.cpp" "$CPP/ShaderUtils.cpp" "${LIBS[@]}" -o "$RENDERER_TEST_BUILD/water_state_gles"
LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/water_state_gles" "$RENDERER_REPO_ROOT/app/src/main/assets"

g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/smoke_gles.cpp \
  "$CPP/GltfSceneRenderer.cpp" "$CPP/ProjectConfig.cpp" "$CPP/GpuCapabilities.cpp" \
  "$CPP/ShaderUtils.cpp" "$CPP/FluidEngine.cpp" "$CPP/SSFRRenderer.cpp" \
  "${LIBS[@]}" -o "$RENDERER_TEST_BUILD/smoke_gles"
python3 tests/generate_smoke_projects.py "$RENDERER_TEST_BUILD/projects"
LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" "$RENDERER_TEST_BUILD/projects/scene_only"
LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" "$RENDERER_TEST_BUILD/projects/with_water"
PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" "$RENDERER_TEST_BUILD/projects/scene_only"
PRISM_STYLE=1 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" "$RENDERER_TEST_BUILD/projects/with_water"
python3 tests/generate_smoke_projects.py "$RENDERER_TEST_BUILD/layers" --layers
for style in 0 1; do
  export PRISM_STYLE="$style" LIBGL_ALWAYS_SOFTWARE=1
  "$RENDERER_TEST_BUILD/smoke_gles" "$RENDERER_TEST_BUILD/layers/scene_only" "$RENDERER_TEST_BUILD/layer" 0.5
  "$RENDERER_TEST_BUILD/smoke_gles" "$RENDERER_TEST_BUILD/projects/scene_only" "$RENDERER_TEST_BUILD/plain" 0.5
  if cmp -s "$RENDERER_TEST_BUILD/layer_0.ppm" "$RENDERER_TEST_BUILD/plain_0.ppm"; then
    echo 'Material layer fixture did not change the image'
    exit 1
  fi
done
python3 tests/generate_smoke_projects.py "$RENDERER_TEST_BUILD/shoreline" --shoreline
for variant in original fitted; do
  PRISM_STYLE=1 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/shoreline/shoreline_$variant" "$RENDERER_TEST_BUILD/shoreline_$variant" 0.5
done
if cmp -s "$RENDERER_TEST_BUILD/shoreline_original_0.ppm" "$RENDERER_TEST_BUILD/shoreline_fitted_0.ppm"; then
  echo 'Terrain shoreline fitting did not change the image'
  exit 1
fi
printf 'Native regressions passed. Test binaries: %s\n' "$RENDERER_TEST_BUILD"
