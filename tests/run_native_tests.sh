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
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/scene_editor_config_test.cpp "$CPP/ProjectConfig.cpp" -o "$RENDERER_TEST_BUILD/scene_editor_config_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/editor_suite_config_test.cpp "$CPP/ProjectConfig.cpp" -o "$RENDERER_TEST_BUILD/editor_suite_config_test"
"$RENDERER_TEST_BUILD/editor_suite_config_test"
"$RENDERER_TEST_BUILD/scene_editor_config_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/water_splash_motion_test.cpp -o "$RENDERER_TEST_BUILD/water_splash_motion_test"
"$RENDERER_TEST_BUILD/water_splash_motion_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/gltf_runtime_test.cpp -o "$RENDERER_TEST_BUILD/gltf_runtime_test"
"$RENDERER_TEST_BUILD/gltf_runtime_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/scene_physics_test.cpp -o "$RENDERER_TEST_BUILD/scene_physics_test"
"$RENDERER_TEST_BUILD/scene_physics_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/static_collision_test.cpp -o "$RENDERER_TEST_BUILD/static_collision_test"
"$RENDERER_TEST_BUILD/static_collision_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/rigid_water_effects_test.cpp -o "$RENDERER_TEST_BUILD/rigid_water_effects_test"
"$RENDERER_TEST_BUILD/rigid_water_effects_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/surface_wave_grid_test.cpp -o "$RENDERER_TEST_BUILD/surface_wave_grid_test"
"$RENDERER_TEST_BUILD/surface_wave_grid_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/coupled_water_test.cpp -o "$RENDERER_TEST_BUILD/coupled_water_test"
"$RENDERER_TEST_BUILD/coupled_water_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/directional_ripple_test.cpp -o "$RENDERER_TEST_BUILD/directional_ripple_test"
"$RENDERER_TEST_BUILD/directional_ripple_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/water_optics_gles.cpp "${LIBS[@]}" -o "$RENDERER_TEST_BUILD/water_optics_gles"
LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/water_optics_gles" "$RENDERER_REPO_ROOT/app/src/main/assets/shaders/pbr_scene.frag"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/water_surface_mesh_test.cpp -o "$RENDERER_TEST_BUILD/water_surface_mesh_test"
"$RENDERER_TEST_BUILD/water_surface_mesh_test"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/water_surface_gles.cpp "${LIBS[@]}" -o "$RENDERER_TEST_BUILD/water_surface_gles"
LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/water_surface_gles" "$RENDERER_REPO_ROOT/app/src/main/assets/shaders/pbr_scene.vert"
g++ "${FLAGS[@]}" "${INCLUDES[@]}" tests/water_wave_gles.cpp "${LIBS[@]}" -o "$RENDERER_TEST_BUILD/water_wave_gles"
LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/water_wave_gles" "$RENDERER_REPO_ROOT/app/src/main/assets/shaders/pbr_scene.frag"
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
python3 tests/generate_buoyancy_test.py "$RENDERER_TEST_BUILD/buoyancy" --suite
for variant in enabled disabled; do
  PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/buoyancy/$variant" "$RENDERER_TEST_BUILD/buoyancy/$variant" 0 1.25 4
done
python3 - "$RENDERER_TEST_BUILD/buoyancy" <<'PYBUOYANCY'
import sys
from pathlib import Path
root = Path(sys.argv[1])
def image(variant, frame):
    return (root / f"{variant}_{frame}.ppm").read_bytes().split(b"\n", 3)[3]
assert image("enabled", 0) == image("disabled", 0), "Initial-pose control mismatch"
for frame in (1, 2):
    a, b = image("enabled", frame), image("disabled", frame)
    changed = sum(a[i:i+3] != b[i:i+3] for i in range(0, len(a), 3))
    assert changed > 30, ("Water forces must visibly move bodies", frame, changed)
print("PASS: water-body integration changes rendered body positions")
PYBUOYANCY
python3 tests/generate_buoyancy_test.py "$RENDERER_TEST_BUILD/wave_response" --waves --suite
python3 - "$RENDERER_TEST_BUILD/wave_response" <<'PYWAVESETUP'
import json, shutil, sys
from pathlib import Path
root = Path(sys.argv[1])
shutil.copytree(root / "enabled", root / "tilt_off", dirs_exist_ok=True)
path = root / "tilt_off/project.json"
project = json.loads(path.read_text())
project["physics"]["rigid_bodies"][0]["buoyancy"]["wave_tilt_strength"] = 0
path.write_text(json.dumps(project))
PYWAVESETUP
for variant in enabled disabled tilt_off; do
  PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/wave_response/$variant" "$RENDERER_TEST_BUILD/wave_response/$variant" 0 4 4.4 8 8.4 10
done
python3 - "$RENDERER_TEST_BUILD/wave_response" <<'PYWAVERENDER'
import sys
from pathlib import Path
root = Path(sys.argv[1])
def image(variant, frame):
    return (root / f"{variant}_{frame}.ppm").read_bytes().split(b"\n", 3)[3]
assert image("enabled", 0) == image("disabled", 0) == image("tilt_off", 0)
for frame in range(1, 6):
    a = image("enabled", frame)
    for control in ("disabled", "tilt_off"):
        b = image(control, frame)
        changed = sum(a[3*(y*180+x):3*(y*180+x)+3] != b[3*(y*180+x):3*(y*180+x)+3]
                      for y in range(70, 220) for x in range(5, 76))
        assert changed > 5, ("Wood must visibly respond to waves/tilt", frame, control, changed)
print("PASS: wave heave and isolated tilt both change the floating board render")
PYWAVERENDER
python3 tests/generate_buoyancy_test.py "$RENDERER_TEST_BUILD/current_response" --current --suite
for variant in enabled disabled; do
  PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/current_response/$variant" "$RENDERER_TEST_BUILD/current_response/$variant" 0 6 12
done
python3 - "$RENDERER_TEST_BUILD/current_response" <<'PYCURRENT'
import sys
from pathlib import Path
root = Path(sys.argv[1])
def image(variant, frame):
    return (root / f"{variant}_{frame}.ppm").read_bytes().split(b"\n", 3)[3]
assert image("enabled",0) == image("disabled",0), "Initial current-control poses differ"
for frame in (1,2):
    a,b = image("enabled",frame),image("disabled",frame)
    count = sum(a[i:i+3] != b[i:i+3] for i in range(0,len(a),3))
    assert count > 30, ("Drag must visibly transport the floating board",frame,count)
print("PASS: shared-current rendered drift versus zero-drag control")
PYCURRENT
python3 tests/generate_static_collision_test.py "$RENDERER_TEST_BUILD/static_collision" --suite
for variant in enabled disabled manual; do
  PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/static_collision/$variant" "$RENDERER_TEST_BUILD/static_collision/$variant" 0 4 8 12 15
done
python3 - "$RENDERER_TEST_BUILD/static_collision" <<'PYSTATIC'
import sys
from pathlib import Path
root = Path(sys.argv[1])
def image(variant,frame):
    return (root/f"{variant}_{frame}.ppm").read_bytes().split(b"\n",3)[3]
assert image("disabled",0)==image("manual",0)
# Node-bound colliders add wet shading at the bank and rock. All initial
# wood poses (left half of the frame) must remain identical.
a,b=image("enabled",0),image("manual",0)
assert all(a[y*540:y*540+225]==b[y*540:y*540+225] for y in range(320))
assert a!=b, "Node-bound wet materials should change the bank and rock"
for frame in (2,3,4):
    a,b=image("manual",frame),image("disabled",frame)
    count=sum(a[i:i+3]!=b[i:i+3] for i in range(0,len(a),3))
    assert count>30,("Bank/rock collision must change the rendered motion",frame,count)
print("PASS: bank/rock collision changes render versus no-collision control")
PYSTATIC
python3 tests/generate_static_collision_test.py "$RENDERER_TEST_BUILD/water_response" --water-response --suite
python3 - "$RENDERER_TEST_BUILD/water_response" <<'PYRESPONSESETUP'
import json, shutil, sys
from pathlib import Path
root=Path(sys.argv[1])
shutil.copytree(root/"enabled",root/"effects_off",dirs_exist_ok=True)
p=root/"effects_off/project.json"
cfg=json.loads(p.read_text())
for body in cfg["physics"]["rigid_bodies"]:
    body["buoyancy"]["surface_effects"]=False
p.write_text(json.dumps(cfg))
PYRESPONSESETUP
for variant in enabled effects_off; do
  PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/water_response/$variant" "$RENDERER_TEST_BUILD/water_response/$variant" 0 .4 .75 1.2 7 8 12
done
python3 - "$RENDERER_TEST_BUILD/water_response" <<'PYRESPONSE'
import sys
from pathlib import Path
root=Path(sys.argv[1])
def image(variant,frame):
    return (root/f"{variant}_{frame}.ppm").read_bytes().split(b"\n",3)[3]
assert image("enabled",0)==image("effects_off",0)
# Body/collider inputs match. Disabling emitted waves also removes their later feedback.
for frame in range(1,7):
    a,b=image("enabled",frame),image("effects_off",frame)
    visible=sum(max(abs(a[i+j]-b[i+j]) for j in range(3))>=8 for i in range(0,len(a),3))
    assert visible>=30,("Rigid-body water response must survive 8-bit output",frame,visible)
print("PASS: motion-driven wake/impact response visibly changes GLES output")
PYRESPONSE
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

# Require visible contrast in a featureless water region, away from stones.
# These are 8-bit final tone-mapped pixels, making a one-code-value change fail.
visible = 0
reinforced = 0
cancelled = 0
maximum = 0
for frame in (4, 5):
    images = {flag: pixels("pair", flag, frame) for flag in ("none", "left", "right", "both")}
    for y in range(139, 182):
        for x in range(81, 99):
            i = 3 * (y * 180 + x)
            values = {flag: sum(image[i:i+3]) / 3.0 for flag, image in images.items()}
            left = values["left"] - values["none"]
            right = values["right"] - values["none"]
            both = values["both"] - values["none"]
            maximum = max(maximum, abs(both))
            if abs(left) >= 1 and abs(right) >= 1 and abs(both) >= 6:
                visible += 1
            if left * right > 0 and abs(both) > max(abs(left), abs(right)) + 0.5:
                reinforced += 1
            if left * right < 0 and abs(both) + 0.5 < max(abs(left), abs(right)):
                cancelled += 1
print(f"Overlap visibility: pixels>=6/255={visible}, peak={maximum:.2f}/255, "
      f"reinforcement={reinforced}, cancellation={cancelled}")
assert visible >= 10, "Wave overlap is too faint in flat lighting"
assert reinforced > 0 and cancelled > 0, "Signed wave interference must remain visible"

PYCONTACT
# Identical geometry and source in both runs. Move only the invisible proxy
# vertically to isolate reflection from shading, spray and body motion.
python3 - "$RENDERER_TEST_BUILD/contact" <<'PYWALLSETUP'
import json, shutil, sys
from pathlib import Path
root=Path(sys.argv[1])
for name,height in [('open',3),('wall',0)]:
    dest=root/name
    shutil.copytree(root/'pair-left',dest,dirs_exist_ok=True)
    path=dest/'project.json'
    cfg=json.loads(path.read_text())
    cfg['physics']['static_colliders']=[dict(shape='box',center=[0,height,0],half_extents=[.02,1,12])]
    path.write_text(json.dumps(cfg))
PYWALLSETUP
for style in 0 1; do
  for variant in open wall; do
    PRISM_STYLE="$style" LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
      "$RENDERER_TEST_BUILD/contact/$variant" "$RENDERER_TEST_BUILD/contact/$variant$style" \
      .7 1.03 1.06 1.25 1.55 1.75 1.92 2.1 2.28
  done
done
python3 - "$RENDERER_TEST_BUILD/contact" <<'PYWALL'
import sys
from pathlib import Path
root=Path(sys.argv[1])
for style in (0,1):
    returned=blocked=0
    for frame in range(9):
        a,b=[(root/f"{v}{style}_{frame}.ppm").read_bytes().split(b"\n",3)[3] for v in ('open','wall')]
        def measure(x0,x1):
            values=[max(abs(a[i+j]-b[i+j]) for j in range(3)) for y in range(139,182)
                    for x in range(x0,x1) for i in [3*(y*180+x)]]
            return (sum(d>=4 for d in values),max(values))
        if frame<=2:
            assert a==b, "The invisible wall must not affect the initial view"
        if frame>=5:
            returned=max(returned,measure(65,84)[0])
            blocked=max(blocked,measure(94,117)[0])
    print(f"Style {style} reflected pixels={returned}, shielded pixels={blocked}")
    assert returned>=30 and blocked>=30, "Wall must affect both sides after travel time"
PYWALL
# Exercise the actual renderer at different preview/video sample schedules.
for style in 0 1; do
  for fps in 30 60 120; do
    PRISM_STYLE="$style" PRISM_SCENE_PREROLL_FPS="$fps" LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
      "$RENDERER_TEST_BUILD/water_response/enabled" "$RENDERER_TEST_BUILD/replay$style-$fps" \
      .75 1.2 7 12
  done
  for fps in 60 120; do
    for i in 0 1 2 3; do
      cmp "$RENDERER_TEST_BUILD/replay${style}-30_$i.ppm" "$RENDERER_TEST_BUILD/replay${style}-${fps}_$i.ppm"
    done
  done
done
echo 'PASS: coupled renderer output matches at 30/60/120 FPS sampling'
python3 tests/generate_reflected_wave_test.py "$RENDERER_TEST_BUILD/wave_return" --suite
for variant in closed open no_response flat; do
  PRISM_STYLE=1 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/wave_return/$variant" "$RENDERER_TEST_BUILD/wave_return/$variant" \
    0 1.3 1.8 2.3 2.8 3.5
done
python3 - "$RENDERER_TEST_BUILD/wave_return" <<'PYRETURNSURFACE'
from pathlib import Path
import sys
root=Path(sys.argv[1])
def image(v,i):
    return (root/f"{v}_{i}.ppm").read_bytes().split(b"\n",3)[3]
for v in ("open","no_response","flat"):
    a,b=image(v,0),image("closed",0)
    # Refining a flat triangle can change a rounded 8-bit pixel by one code.
    # Wave-on differences below still have to exceed three codes.
    assert max(abs(x-y) for x,y in zip(a,b)) <= (1 if v=="flat" else 0),("Initial comparison mismatch",v)
maximum={"open":0,"no_response":0,"flat":0}
for frame in range(1,6):
    a=image("closed",frame)
    for v in maximum:
        b=image(v,frame)
        # The fixed camera frames the receiver here, away from the wall.
        region=(range(30,80),range(145,175)) if v=="no_response" else (range(180),range(320))
        count=sum(max(abs(a[i+j]-b[i+j]) for j in range(3))>=3
                  for x in region[0] for y in region[1] for i in [3*(y*180+x)])
        maximum[v]=max(maximum[v],count)
assert maximum["open"]>100 and maximum["flat"]>30 and maximum["no_response"]>5,maximum
print("PASS: single-pulse reflection, receiver response and geometry controls",maximum)
PYRETURNSURFACE
# Before the source moves, only water shading changes in this wall ROI.
PRISM_STYLE=1 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
  "$RENDERER_TEST_BUILD/wave_return/closed" "$RENDERER_TEST_BUILD/calm_wall" 0 .2 .4
python3 - "$RENDERER_TEST_BUILD" <<'PYCALMWALL'
from pathlib import Path
import sys
root=Path(sys.argv[1])
def image(i):
    return (root/f"calm_wall_{i}.ppm").read_bytes().split(b"\n",3)[3]
a=image(0)
for frame in (1,2):
    b=image(frame)
    values=[max(abs(a[i+j]-b[i+j]) for j in range(3))
            for y in range(125,185) for x in range(112,175) for i in [3*(y*180+x)]]
    flicker=sum(v>=4 for v in values)
    assert flicker<100,("Calm water wall-reflection instability",frame,flicker)
print("PASS: calm-water reflection stability near the wall")
PYCALMWALL
RENDERER_TEST_BUILD="$RENDERER_TEST_BUILD" bash tests/run_scene_editor_gles.sh
RENDERER_TEST_BUILD="$RENDERER_TEST_BUILD" bash tests/run_editor_suite_gles.sh
printf 'Native regressions passed. Test binaries: %s\n' "$RENDERER_TEST_BUILD"
