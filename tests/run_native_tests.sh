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
python3 tests/generate_water_contact_test.py "$RENDERER_TEST_BUILD/contact" --suite
for motion in miss slow fast; do
  for flag in plain tagged; do
    variant="$motion-$flag"
    PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
      "$RENDERER_TEST_BUILD/contact/$variant" "$RENDERER_TEST_BUILD/contact/$variant" \
      0.7 1.03 1.06 1.25 1.55 4.4
  done
done
for flag in none left right both; do
  variant="pair-$flag"
  PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/contact/$variant" "$RENDERER_TEST_BUILD/contact/$variant" \
    0.7 1.03 1.06 1.25 1.55 1.75
done
python3 - "$RENDERER_TEST_BUILD/contact" <<'PYCONTACT'
import sys
from pathlib import Path
folder = Path(sys.argv[1])
def pixels(motion, flag, frame):
    return (folder / f"{motion}-{flag}_{frame}.ppm").read_bytes().split(b"\n", 3)[3]
def count_effect(motion, frame):
    plain = pixels(motion, "plain", frame)
    tagged = pixels(motion, "tagged", frame)
    return sum(plain[i:i+3] != tagged[i:i+3] for i in range(0, len(plain), 3))
for motion in ("miss", "slow", "fast"):
    counts = [count_effect(motion, f) for f in range(6)]
    print(f"Water contact pixels {motion} before/entry/peak/late: {counts}")
    assert counts[0] == 0 and counts[1] == 0 and counts[-1] == 0, (motion, counts)
    if motion == "miss":
        assert not any(counts), counts
    else:
        assert counts[3] > 0 and counts[4] > 0, (motion, counts)
assert pixels("slow", "plain", 3) == pixels("fast", "plain", 3), "Equal-pose control mismatch"
def effect_energy(motion):
    normal = pixels(motion, "plain", 3)
    contact = pixels(motion, "tagged", 3)
    return sum(abs(a - b) for a, b in zip(normal, contact))
slow, fast = effect_energy("slow"), effect_energy("fast")
print(f"Equal-pose, contact-only image difference at 1.25s: slow={slow}, fast={fast}")
assert fast > slow, (slow, fast)
# At 1.55s both wave packets reach the area between the stones.
pair = {flag: pixels("pair", flag, 4) for flag in ("none", "left", "right", "both")}
overlap = 0
for y in range(139, 182):
    for x in range(81, 99):
        i = 3 * (y * 180 + x)
        none, left, right, both = (pair[k][i:i+3] for k in ("none", "left", "right", "both"))
        if left != none and right != none and both != left and both != right:
            overlap += 1
print(f"Pixels affected by both impacts between the stones: {overlap}")
assert overlap > 5, "Both wave packets must affect the common water surface"
PYCONTACT
printf 'Native regressions passed. Test binaries: %s\n' "$RENDERER_TEST_BUILD"
