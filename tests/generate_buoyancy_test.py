#!/usr/bin/env python3
"""Create an importable, multi-GLB float/sink/drag comparison for Prism."""
import argparse
import json
from pathlib import Path
import shutil

from generate_water_contact_test import glb


def create(folder, fps=60, enabled=True):
    assets = folder / "assets"
    assets.mkdir(parents=True, exist_ok=True)
    quad = (0, 1, 2, 2, 1, 3)
    def plane(y):
        return ((-3., y, -3.), (-3., y, 3.), (3., y, -3.), (3., y, 3.))
    glb(assets / "bed.glb", "Bed", plane(-3), quad, [0.32, 0.35, 0.3, 1])
    glb(assets / "water.glb", "river_surface", plane(0), quad, [0.1, 0.36, 0.45, 1])
    r = .4
    sphere = ((0,r,0),(r,0,0),(0,0,r),(-r,0,0),(0,0,-r),(0,-r,0))
    faces = (0,2,1,0,3,2,0,4,3,0,1,4,5,1,2,5,2,3,5,3,4,5,4,1)
    bodies = [
        ("Wood", -1.4, 450, 1.5, .8, [0.65, .27, .08, 1]),
        ("StoneDrag", 0, 2600, 1.5, .8, [.45, .48, .5, 1]),
        ("StoneNoDrag", 1.4, 2600, 0, 0, [.25, .28, .32, 1]),
    ]
    models = [{"id": "river", "path": "assets/water.glb"}]
    rigid = []
    for name, x, density, linear, quadratic, color in bodies:
        glb(assets / (name + ".glb"), name, sphere, faces, color)
        models.append({"id": name, "path": "assets/" + name + ".glb",
                       "transform": {"translation": [x, 1.6, 0]}})
        rigid.append({"node": name, "radius": r, "detach_at": 0,
                      "floor_y": -3, "restitution": .05,
                      "buoyancy": {"enabled": enabled, "density_kg_m3": density,
                                   "water_density_kg_m3": 1000, "linear_drag": linear,
                                   "drag_coefficient": quadratic, "angular_drag": 2}})
    project = {
        "version": 1, "name": "Prism Float Sink Drag Test",
        "renderAsset": "assets/bed.glb", "use_embedded_camera": False,
        "models": models, "timeline": "timeline.json",
        "output": {"width": 720, "height": 1280, "fps": fps, "seconds": 16},
        "environment": {"sun_direction": [.3, 1, .3], "fog_density": 0},
        "physics": {"ambient_pollen": 0, "rigid_bodies": rigid}
    }
    (folder / "project.json").write_text(json.dumps(project, indent=2) + "\n")
    (folder / "timeline.json").write_text(json.dumps({"camera_keyframes": [
        {"time": 0, "position": [0, 4.5, 8], "target": [0, -.3, 0],
         "fov_deg": 40, "ortho_height": 10}
    ]}, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--fps", type=int, choices=[24, 30, 60, 120], default=60)
    parser.add_argument("--suite", action="store_true", help="Include native-test shader copies and disabled-force control")
    parser.add_argument("--zip", action="store_true", help="Also create DESTINATION.zip for the phone")
    args = parser.parse_args()
    if args.suite:
        for name, enabled in [("enabled", True), ("disabled", False)]:
            folder = args.destination / name
            create(folder, args.fps, enabled)
            shutil.copytree(Path(__file__).resolve().parents[1] / "app/src/main/assets/shaders",
                            folder / "shaders", dirs_exist_ok=True)
    else:
        create(args.destination, args.fps)
        if args.zip:
            shutil.make_archive(str(args.destination), "zip", root_dir=args.destination)
