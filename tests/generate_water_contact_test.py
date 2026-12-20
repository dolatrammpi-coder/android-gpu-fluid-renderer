#!/usr/bin/env python3
"""Generate a fixed-camera GLB water-contact comparison."""
import argparse
import json
from pathlib import Path
import struct
import shutil


def glb(path, name, vertices, triangles, color, tracks=()):
    data = bytearray()
    views, accessors = [], []

    def add(fmt, values, component, kind, count, **bounds):
        start = len(data)
        data.extend(struct.pack("<" + fmt * len(values), *values))
        views.append({"buffer": 0, "byteOffset": start, "byteLength": len(data) - start})
        data.extend(bytes(-len(data) % 4))
        accessors.append({"bufferView": len(views) - 1, "componentType": component,
                          "count": count, "type": kind, **bounds})
        return len(accessors) - 1

    coords = list(zip(*vertices))
    pos = add("f", sum(vertices, ()), 5126, "VEC3", len(vertices),
              min=list(map(min, coords)), max=list(map(max, coords)))
    idx = add("H", triangles, 5123, "SCALAR", len(triangles))
    nodes = []
    doc = {
        "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": list(range(max(1, len(tracks))))}],
        "nodes": nodes, "meshes": [{"primitives": [{"attributes": {"POSITION": pos},
                                                    "material": 0, "indices": idx}]}],
        "materials": [{"doubleSided": True, "pbrMetallicRoughness": {
            "baseColorFactor": color, "metallicFactor": 0.0, "roughnessFactor": 0.9}}]
    }
    if tracks:
        animation = {"samplers": [], "channels": []}
        for i, (label, x, keys) in enumerate(tracks):
            nodes.append({"mesh": 0, "name": label, "translation": [x, keys[0][1], 0]})
            times = [key[0] for key in keys]
            ts = add("f", times, 5126, "SCALAR", len(times), min=[times[0]], max=[times[-1]])
            ys = [value for _, y in keys for value in (x, y, 0)]
            xyz = add("f", ys, 5126, "VEC3", len(times))
            animation["samplers"].append({"input": ts, "output": xyz, "interpolation": "LINEAR"})
            animation["channels"].append({"sampler": i, "target": {"node": i, "path": "translation"}})
        doc["animations"] = [animation]
    else:
        nodes.append({"mesh": 0, "name": name})
    doc.update(buffers=[{"byteLength": len(data)}], bufferViews=views, accessors=accessors)
    raw = json.dumps(doc, separators=(",", ":")).encode()
    raw += b" " * (-len(raw) % 4)
    path.write_bytes(struct.pack("<5I", 0x46546c67, 2, 28 + len(raw) + len(data), len(raw), 0x4e4f534a)
                     + raw + struct.pack("<2I", len(data), 0x004e4942) + data)


def create(folder, mode):
    folder.mkdir(parents=True, exist_ok=True)
    assets = folder / "assets"
    assets.mkdir(exist_ok=True)
    quad = (0, 1, 2, 2, 1, 3)
    def plane(y):
        return ((-8., y, -7.), (-8., y, 7.), (8., y, -7.), (8., y, 7.))
    glb(assets / "pool_bed.glb", "Pool bed", plane(-1.0), quad, [0.15, 0.22, 0.20, 1])
    glb(assets / "water.glb", "river_surface", plane(0.0), quad, [0.1, 0.36, 0.45, 1])
    size = 0.5
    stone = ((0,size,0),(size,0,0),(0,0,size),(-size,0,0),(0,0,-size),(0,-size,0))
    faces = (0,2,1,0,3,2,0,4,3,0,1,4,5,1,2,5,2,3,5,3,4,5,4,1)
    # The app's contact sphere has radius sqrt(3) / 4 (~0.433).
    # Both strikes cross it near 1.05 s and reach the same pose at 1.25 s.
    slow = [(0,1.42),(.7,.79),(1.03,.45),(1.06,.42),(1.25,.20),(5,.20)]
    fast = [(0,1.42),(.9,1.42),(1.03,.55),(1.06,.36),(1.25,.20),(5,.20)]
    miss = [(0,1.42),(.9,1.42),(1.05,.78),(1.27,1.18),(5,1.18)]
    if mode == "phone":
        tracks = [("Miss [water_interactor]", -3.2, miss),
                  ("Slow [water_interactor]", 0, slow),
                  ("Fast [water_interactor]", 3.2, fast)]
    elif mode.startswith("pair-"):
        active = mode.removeprefix("pair-")
        tracks = [("Left" + (" [water_interactor]" if active in ("left", "both") else ""), -1.2, slow),
                  ("Right" + (" [water_interactor]" if active in ("right", "both") else ""), 1.2, slow)]
    else:
        motion, tagged = mode.split("-")
        keys = {"slow": slow, "fast": fast, "miss": miss}[motion]
        tracks = [("Test stone" + (" [water_interactor]" if tagged == "tagged" else ""), 0, keys)]
    glb(assets / "stones.glb", "Stone", stone, faces, [0.55, 0.36, 0.23, 1], tracks)
    manifest = {
        "version": 1, "name": "Prism Water Interaction Test",
        "renderAsset": "assets/pool_bed.glb", "use_embedded_camera": False,
        "models": [{"id": "river", "path": "assets/water.glb"},
                   {"id": "stones", "path": "assets/stones.glb"}],
        "timeline": "timeline.json", "output": {"width": 720, "height": 1280, "fps": 30, "seconds": 5},
        "environment": {"sun_direction": [0.3, 1.0, 0.3], "fog_density": 0},
        "physics": {"ambient_pollen": 0}
    }
    (folder / "project.json").write_text(json.dumps(manifest, indent=2) + "\n")
    timeline = {"camera_keyframes": [{"time": 0, "position": [0, 7, 7.8],
                                      "target": [0, 0.25, 0], "fov_deg": 39,
                                      "ortho_height": 14.0}]}
    (folder / "timeline.json").write_text(json.dumps(timeline, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--suite", action="store_true")
    args = parser.parse_args()
    if args.suite:
        single = [f"{motion}-{flag}" for motion in ("miss", "slow", "fast") for flag in ("plain", "tagged")]
        pair = ["pair-none", "pair-left", "pair-right", "pair-both"]
        shaders = Path(__file__).resolve().parents[1] / "app/src/main/assets/shaders"
        for mode in single + pair:
            folder = args.destination / mode
            create(folder, mode)
            shutil.copytree(shaders, folder / "shaders", dirs_exist_ok=True)
    else:
        create(args.destination, "phone")
