#!/usr/bin/env python3
"""Create direct Prism folders for a single pulse, full-width wall and floating receiver."""
import argparse
import json
import math
import struct
import shutil
from pathlib import Path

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


def create(folder, variant="closed", fps=120, bundle_shaders=False):
    if folder.exists():
        raise SystemExit("Destination already exists. Choose a new directory to preserve the previous test.")
    assets=folder/"assets"
    assets.mkdir(parents=True)
    quad=(0,1,2,2,1,3)
    def plane(y,span):
        return ((-span,y,-span),(-span,y,span),(span,y,-span),(span,y,span))
    glb(assets/"bed.glb","Bed",plane(-.75,20),quad,[.24,.29,.27,1])
    glb(assets/"water.glb","river_surface",plane(0,2.3),quad,[.06,.38,.47,1])
    box=tuple((x,y,z) for x in (-.06,.06) for y in (-.6,.6) for z in (-3,3))
    faces=(0,1,3,0,3,2,4,6,7,4,7,5,0,4,5,0,5,1,2,3,7,2,7,6,0,2,6,0,6,4,1,5,7,1,7,3)
    glb(assets/"wall.glb","ReturnWall",box,faces,[.55,.46,.28,1])
    # One source animation descends once and stays submerged.
    stone=((0,.35,0),(.35,0,0),(0,0,.35),(-.35,0,0),(0,0,-.35),(0,-.35,0))
    triangles=(0,2,1,0,3,2,0,4,3,0,1,4,5,1,2,5,2,3,5,3,4,5,4,1)
    glb(assets/"pulse.glb","Pulse",stone,triangles,[.22,.24,.26,1],
        [("Pulse [water_interactor]",0,[(0,1.1),(.7,1.1),(1.1,-.45),(10,-.45)])])
    radius,half=.105,.24
    rings=[]
    for i in range(7):
        a=-math.pi/2+i*math.pi/12
        rings.append((-half+radius*math.sin(a),max(0,radius*math.cos(a))))
    rings.append((half,radius))
    for i in range(1,7):
        a=i*math.pi/12
        rings.append((half+radius*math.sin(a),max(0,radius*math.cos(a))))
    vertices=tuple((x,r*math.cos(j*math.tau/16),r*math.sin(j*math.tau/16)) for x,r in rings for j in range(16))
    elements=[]
    for i in range(len(rings)-1):
        for j in range(16):
            a,b=i*16+j,i*16+(j+1)%16
            elements.extend((a,a+16,b,b,a+16,b+16))
    glb(assets/"receiver.glb","Receiver",vertices,elements,[.9,.57,.08,1])
    models=[dict(id="water",path="assets/water.glb"),
        dict(id="wall",path="assets/wall.glb",transform=dict(translation=[.85,-.05,0])),
        dict(id="source",path="assets/pulse.glb"),
        dict(id="receiver",path="assets/receiver.glb",transform=dict(translation=[-.8,-.01,0]))]
    body=dict(node="Receiver",radius=.18,floor_y=-.65,
        collision=dict(shape="capsule",radius_m=radius,half_length_m=half,axis=[1,0,0]),
        buoyancy=dict(enabled=True,density_kg_m3=450,linear_drag=1.6,drag_coefficient=.8,
                      wave_follow=variant!="no_response",surface_effects=False))
    collider=dict(shape="box",center=[.85,3 if variant=="open" else -.05,0],half_extents=[.06,.6,3])
    project=dict(version=1,name="Prism Wave Return "+variant.replace("_"," ").title(),
        renderAsset="assets/bed.glb",models=models,use_embedded_camera=False,timeline="timeline.json",
        output=dict(width=1080,height=1920,fps=fps,seconds=10),
        environment=dict(sun_direction=[-.2,1,.5],fog_density=0),
        physics=dict(ambient_pollen=0,water_waves=dict(amplitude_m=0,geometry_enabled=variant!="flat"),
            water_current=dict(speed_m_s=0),rigid_bodies=[body],static_colliders=[collider]))
    (folder/"project.json").write_text(json.dumps(project,indent=2)+"\n")
    camera=dict(time=0,position=[-3.2,2.4,5.8],target=[-.25,0,0],ortho_height=4.6,fov_deg=40)
    (folder/"timeline.json").write_text(json.dumps(dict(camera_keyframes=[camera]),indent=2)+"\n")
    (folder/"README.md").write_text("""# Single-pulse wave return test

Render in Natural Pro with Prism 1.4.0 or later.
The grey source crosses the water once near 0.8 seconds.
The amber receiver has no current or initial horizontal velocity.
Watch its first response and its later response as the wave returns from the wall.
The wall spans the entire wet domain, so waves have no route around its ends.
The oversized bed removes the old rectangular colour edge.

Compare closed and open with equal visible geometry. Open raises only the invisible wall proxy above water.
No_response keeps the wall and wave simulation while disabling the receiver's wave following.
Flat keeps the physics and shading while disabling vertex displacement.
Receiver wakes are disabled to isolate the single source.
The receiver stays more than its collision extent away from the wall at release.
Do not infer a physical effect from foam alone. Compare the receiver's actual pose in matching frames.
""")
    if bundle_shaders:
        shutil.copytree(Path(__file__).resolve().parents[1]/"app/src/main/assets/shaders",folder/"shaders")

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination",type=Path)
    parser.add_argument("--suite",action="store_true")
    parser.add_argument("--check",action="store_true")
    parser.add_argument("--variant",choices=["closed","open","no_response","flat"],default="closed")
    parser.add_argument("--fps",type=int,choices=[24,30,60,120],default=120)
    args=parser.parse_args()
    if args.check:
        folder=args.destination
        project=json.loads((folder/"project.json").read_text())
        json.loads((folder/"timeline.json").read_text())
        for name in ("bed","water","wall","pulse","receiver"):
            raw=(folder/"assets"/(name+".glb")).read_bytes()
            magic,version,size=struct.unpack_from("<III",raw)
            assert magic==0x46546c67 and version==2 and size==len(raw),name
            length,kind=struct.unpack_from("<II",raw,12)
            assert kind==0x4e4f534a
            doc=json.loads(raw[20:20+length])
            assert doc["asset"]["version"]=="2.0"
        print("Verified project, timeline and 5 GLBs",project["name"])
        raise SystemExit(0)
    if args.suite:
        for variant in ("closed","open","no_response","flat"):
            create(args.destination/variant,variant,args.fps,True)
    else:
        create(args.destination,variant=args.variant,fps=args.fps)
    print("Direct project folders created at",args.destination)
