#!/usr/bin/env python3
"""Small, redistributable fixtures. No downloaded user models are checked in."""
import json
import math
from pathlib import Path
import shutil
import struct
import sys

destination = Path(sys.argv[1])
repo = Path(__file__).resolve().parents[1]
data = bytearray()
views = []
accessors = []


def accessor(raw, component, count, kind, **extra):
    while len(data) % 4:
        data.append(0)
    index = len(views)
    views.append({"buffer": 0, "byteOffset": len(data), "byteLength": len(raw)})
    data.extend(raw)
    accessors.append({"bufferView": index, "componentType": component, "count": count, "type": kind, **extra})
    return len(accessors) - 1


def floats(values, kind, components):
    return accessor(struct.pack("<" + "f" * len(values), *values), 5126, len(values) // components, kind)


positions = floats([-.3, -.25, 0, .3, -.25, 0, 0, .3, 0], "VEC3", 3)
normals = floats([0, 0, 1] * 3, "VEC3", 3)
accessors[positions].update(min=[-.3, -.25, 0], max=[.3, .3, 0])
colors = accessor(bytes([230, 30, 15, 255] * 3), 5121, 3, "VEC4", normalized=True)
indices = accessor(bytes([0, 1, 2]), 5121, 3, "SCALAR")
morph = floats([.35, 0, 0] * 3, "VEC3", 3)
times = floats([0, 1], "SCALAR", 1)
weights = floats([0, 1], "SCALAR", 1)
camera_motion = floats([0, 0, 2.8, .15, .05, 2.8], "VEC3", 3)
joint_motion = floats([0, 0, 0, 1, 0, 0, math.sin(.3), math.cos(.3)], "VEC4", 4)
joints = accessor(bytes([0, 0, 0, 0] * 3), 5121, 3, "VEC4")
joint_weights = accessor(bytes([255, 0, 0, 0] * 3), 5121, 3, "VEC4", normalized=True)
inverse_bind = floats([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1], "MAT4", 16)
primitive = {"attributes": {"POSITION": positions, "NORMAL": normals, "COLOR_0": colors},
             "indices": indices, "material": 0, "targets": [{"POSITION": morph}]}
skin_primitive = {"attributes": {"POSITION": positions, "NORMAL": normals, "JOINTS_0": joints,
                                "WEIGHTS_0": joint_weights}, "indices": indices, "material": 1}
gltf = {
    "asset": {"version": "2.0", "generator": "renderer regression fixture"},
    "scene": 0, "scenes": [{"nodes": [0, 3, 4, 5]}],
    "nodes": [{"name": "parent", "translation": [-.45, 0, 0], "children": [1, 2]},
              {"name": "morph", "mesh": 0},
              {"name": "river_surface", "mesh": 0, "translation": [.9, .55, -.3], "scale": [.7, .7, .7]},
              {"name": "camera", "camera": 0, "translation": [0, 0, 2.8]},
              {"name": "joint"}, {"name": "skinned", "mesh": 1, "skin": 0}],
    "meshes": [{"primitives": [primitive], "weights": [0]}, {"primitives": [skin_primitive]}],
    "skins": [{"joints": [4], "inverseBindMatrices": inverse_bind}],
    "materials": [{"name":"Leaves [cloth]", "alphaMode":"MASK", "pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": .6}, "doubleSided": True},
                  {"pbrMetallicRoughness": {"baseColorFactor": [.05, .2, .9, .45], "metallicFactor": 0,
                                            "roughnessFactor": .3}, "alphaMode": "BLEND", "doubleSided": True}],
    "cameras": [{"type": "perspective", "perspective": {"yfov": .85, "znear": .05, "zfar": 20}}],
    "animations": [{"samplers": [{"input": times, "output": weights, "interpolation": "LINEAR"},
                                  {"input": times, "output": camera_motion, "interpolation": "LINEAR"},
                                  {"input": times, "output": joint_motion, "interpolation": "LINEAR"}],
                    "channels": [{"sampler": 0, "target": {"node": 1, "path": "weights"}},
                                 {"sampler": 1, "target": {"node": 3, "path": "translation"}},
                                 {"sampler": 2, "target": {"node": 4, "path": "rotation"}}]}],
    "buffers": [{"byteLength": len(data)}], "bufferViews": views, "accessors": accessors}
if "--layers" in sys.argv:
    gltf["extensionsUsed"]=gltf["extensionsRequired"]=["KHR_materials_clearcoat","KHR_materials_sheen","KHR_materials_transmission"]
    gltf["materials"][0]["extensions"]={"KHR_materials_clearcoat":{"clearcoatFactor":1,"clearcoatRoughnessFactor":0.2},
        "KHR_materials_sheen":{"sheenColorFactor":[0.85,0.15,0.25],"sheenRoughnessFactor":0.65}}
    gltf["materials"][1]["extensions"]={"KHR_materials_transmission":{"transmissionFactor":0.9}}
    gltf["materials"][1]["alphaMode"]="BLEND"
json_chunk = json.dumps(gltf, separators=(",", ":")).encode()
json_chunk += b" " * (-len(json_chunk) % 4)
data += b"\0" * (-len(data) % 4)
glb = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(json_chunk) + 8 + len(data))
glb += struct.pack("<II", len(json_chunk), 0x4E4F534A) + json_chunk
glb += struct.pack("<II", len(data), 0x004E4942) + data


def write(folder, name, value):
    path = folder / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n")


for variant in ("scene_only", "with_water"):
    folder = destination / variant
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "fixture.glb").write_bytes(glb)
    shutil.copytree(repo / "app/src/main/assets/shaders", folder / "shaders", dirs_exist_ok=True)
    for stage in ("vert", "frag"):
        shutil.copy2(folder / "shaders" / ("pbr_scene." + stage), folder / "shaders" / ("_engine_pbr_scene." + stage))
    project = {"version": 1, "renderAsset": "fixture.glb", "output": {"width": 180, "height": 320, "fps": 30, "seconds": 2}}
    project["environment"] = {"local_lights": [
        {"type":"point","position":[0,2,1],"intensity":1.2,"range":4},
        {"type":"spot","position":[1,3,1],"direction":[0,-1,0],"cone_degrees":30}]}
    if variant == "with_water":
        project["water"] = {"enabled": True, "start_seconds": 0, "end_seconds": 2}
        write(folder, "timeline.json", {"emitter_keyframes": [{"time": 0, "active": True, "flow_scale": 1}]})
        write(folder, "fluid/emitter.json", {"position": [0, .5, 0], "direction": [1, -.2, 0],
                                             "inner_radius_m": .04, "particle_emission_rate_per_sec": 80,
                                             "discharge_velocity_ms": .8})
        write(folder, "fluid/simulation.json", {"domain_min": [-1, -.5, -1], "domain_max": [1, 1, 1],
                  "grid_cell_size_m": .1, "smoothing_radius_h_m": .1,
                  "quality_presets": {"LOW": {"primary_particles": 128, "secondary_splash_particles": 32,
                        "fluid_buffer_scale": .5, "solver_iterations": 2, "substeps_per_frame": 2}}})
        write(folder, "fluid/collision.json", {})
        write(folder, "fluid/water_material.json", {})
        write(folder, "fluid/wetness.json", {"resolution": [16, 16]})
    write(folder, "project.json", project)

if "--shoreline" in sys.argv:
    def surface(folder, name, vertices, color):
        mesh_data = struct.pack("<12f6H", *vertices, 0, 1, 2, 2, 1, 3)
        model = {
            "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
            "nodes": [{"name": name, "mesh": 0}],
            "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1, "material": 0}]}],
            "materials": [{"doubleSided": True, "pbrMetallicRoughness": {
                "baseColorFactor": color, "metallicFactor": 0, "roughnessFactor": 0.8}}],
            "buffers": [{"byteLength": len(mesh_data)}],
            "bufferViews": [{"buffer": 0, "byteLength": 48},
                            {"buffer": 0, "byteOffset": 48, "byteLength": 12}],
            "accessors": [{"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3",
                           "min": [min(vertices[i::3]) for i in range(3)],
                           "max": [max(vertices[i::3]) for i in range(3)]},
                          {"bufferView": 1, "componentType": 5123, "count": 6, "type": "SCALAR"}]}
        body = json.dumps(model).encode()
        body += b" " * (-len(body) % 4)
        (folder / (name + ".glb")).write_bytes(
            struct.pack("<5I", 0x46546C67, 2, 28 + len(body) + len(mesh_data), len(body), 0x4E4F534A)
            + body + struct.pack("<2I", len(mesh_data), 0x004E4942) + mesh_data)

    for fitted in (False, True):
        folder = destination / ("shoreline_fitted" if fitted else "shoreline_original")
        folder.mkdir(parents=True, exist_ok=True)
        shutil.copytree(repo / "app/src/main/assets/shaders", folder / "shaders", dirs_exist_ok=True)
        surface(folder, "bank", [-2, -.6, -2, -2, -.6, 2, 2, .6, -2, 2, .6, 2], [.3, .15, .08, 1])
        surface(folder, "river_surface", [-.9, 0, -.9, -.9, 0, .9, .9, 0, -.9, .9, 0, .9], [.08, .3, .7, 1])
        write(folder, "project.json", {
            "version": 1, "renderAsset": "bank.glb", "disabled_node_names": ["bank"], "use_embedded_camera": False,
            "models": [{"id": "bank", "path": "bank.glb", "shoreline_terrain": fitted},
                       {"id": "river", "path": "river_surface.glb", "fit_shoreline": fitted}],
            "output": {"width": 180, "height": 320, "fps": 30, "seconds": 2},
            "camera_keyframes": [{"time": 0, "position": [1, 3, 3], "target": [0, 0, 0], "fov_deg": 44}]})
print(destination)
