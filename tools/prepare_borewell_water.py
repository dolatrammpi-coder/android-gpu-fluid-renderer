#!/usr/bin/env python3
"""Adapt the corrected 60s Borewell GLB plus the existing V7 water package.

Usage: python3 tools/prepare_borewell_water.py EXTRACTED_BOREWELL EXTRACTED_V7 OUTPUT
Requires Pillow. User models/textures are deliberately not included in this repo.
"""
import hashlib
import json
from pathlib import Path
import shutil
import struct
import sys
from PIL import Image

borewell, water, output = map(Path, sys.argv[1:4])
if output.exists():
    raise SystemExit("Output already exists; use a fresh directory to preserve earlier packages")
project = json.loads((borewell / "project.json").read_text())
asset = borewell / project["renderAsset"]
glb = asset.read_bytes()
magic, version, total = struct.unpack_from("<III", glb)
if magic != 0x46546C67 or version != 2 or total != len(glb):
    raise SystemExit("Invalid source GLB")
json_bytes, chunk_type = struct.unpack_from("<II", glb, 12)
if chunk_type != 0x4E4F534A:
    raise SystemExit("Missing GLB JSON chunk")
model = json.loads(glb[20:20+json_bytes])
names = [node.get("name", "") for node in model["nodes"]]
disabled = ["Surface outlet water - continuous 3D mesh", "Ballistic impact droplet",
            "Continuously spreading hydraulic runoff", "Continuously wetting soil",
            "Localized landing agitation"]
terrain = ["Rear field relief", "Surface foreground", "Ground remaining under surface discharge in final cutaway"]
for name in disabled + terrain:
    if name not in names:
        raise SystemExit("This is not the expected corrected Borewell asset; missing node: " + name)
if not model.get("animations") or not model.get("cameras"):
    raise SystemExit("The source must contain its authored animation and camera")


def copy(source_root, relative):
    target = output / relative
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source_root / relative, target)


output.mkdir(parents=True)
copy(borewell, project["renderAsset"])
for relative in project.get("environment", {}).values():
    if isinstance(relative, str):
        copy(borewell, relative)
for relative in ("fluid/emitter.json", "fluid/simulation.json", "fluid/collision.json",
                 "fluid/water_material.json", "fluid/wetness.json", "textures/soil/wet_mud/albedo.jpg"):
    copy(water, relative)
shutil.copytree(water / "shaders", output / "shaders")

# The corrected GLB's actual terrain was built using image-top = positive Z.
# GLES texture upload maps image-top to v=0, while these compute shaders use
# v=(worldZ-minZ)/sizeZ. Flip this package's data, not every user's heightfield.
heightfield = json.loads((water / "fluid/collision.json").read_text())["terrain_heightfield"]["texture"]
(output / heightfield).parent.mkdir(parents=True, exist_ok=True)
with Image.open(water / heightfield) as image:
    image.transpose(Image.Transpose.FLIP_TOP_BOTTOM).save(output / heightfield)

timeline = json.loads((water / "timeline.json").read_text())
timeline.pop("camera_keyframes", None)
timeline.pop("segments", None)
timeline.update(duration_seconds=18, fps=30, total_frames=540)
timeline["emitter_keyframes"][-1]["time"] = 18
(output / "water_timeline.json").write_text(json.dumps(timeline, indent=2) + "\n")

project["name"] = "Borewell 60s - Animated Scene + V7 GPU Water"
project["use_embedded_camera"] = True
project["animation_index"] = 0
project["loop_animation"] = False
project["output"]["profile"] = 1
project["water"] = {
    "enabled": True, "start_seconds": 42, "end_seconds": 60, "time_offset_seconds": 42,
    "timeline": "water_timeline.json", "config_dir": "fluid",
    "disable_baked_nodes": disabled, "terrain_nodes": terrain,
    "wet_mud_albedo": "textures/soil/wet_mud/albedo.jpg"
}
(output / "project.json").write_text(json.dumps(project, indent=2) + "\n")
metadata = {
    "source_glb_sha256": hashlib.sha256(glb).hexdigest(),
    "glb_bytes_unchanged": True,
    "duration_seconds": 60, "fps": 30, "total_frames": 1800,
    "animation_channels": len(model["animations"][0]["channels"]),
    "disabled_baked_node_instances": sum(name in disabled for name in names),
    "retained_authored_camera": True,
    "fluid_initialization_scene_seconds": 42,
    "outlet_starts_scene_seconds": 43,
    "heightfield_operation": "vertical flip to match corrected GLB terrain",
    "water_model": "Existing V7 hybrid analytic gravity jet + GPU PBF/splash/wetness; not CFD"
}
(output / "documentation").mkdir()
(output / "documentation/adapter_validation.json").write_text(json.dumps(metadata, indent=2) + "\n")
(output / "README.txt").write_text("""BOREWELL 60s - ANIMATED SCENE + GPU WATER

Import into GPU Scene & Water Renderer 1.1.0 (unified build).
Start with 720x1280, 30 FPS, MEDIUM. Final MP4 is rendered and encoded on Android.

The original corrected GLB, authored animation and camera are preserved byte for
byte. Underground water and internal explanatory flow remain authored GLB effects.
Only the exterior baked jet, spray, landing patch and runoff are disabled by name.
The existing V7 GPU water starts discharging at scene second 43 and continues to
the final overview. Its local simulation clock starts at scene second 42.
The terrain collision heightmap is flipped vertically to match the GLB's ground.

This uses a scene-specific analytic gravity jet plus GPU particles, splash and
wetness. It is an artistic engineering visualization, not a validated CFD solver.
Read the accompanying validation report for the exact tests performed. Phone
performance, encoder compatibility and final appearance depend on the device.

Do not import this package into the older Filament-only app expecting the GPU
water settings to work; this package requires the unified renderer above.
""")
print(json.dumps(metadata, indent=2))
print(output)
