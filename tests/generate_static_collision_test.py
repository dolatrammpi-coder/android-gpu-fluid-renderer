#!/usr/bin/env python3
"""Direct-folder river collision comparison; standard-library Python only."""
import argparse
import json
import math
from pathlib import Path
import shutil
from generate_water_contact_test import glb


def create(folder, fps=60, enabled=True, manual=False, water_response=False):
    assets = folder / "assets"
    assets.mkdir(parents=True, exist_ok=True)
    quad = (0,1,2,2,1,3)
    for name,y,color,node in [("bed",-3,[.3,.34,.28,1],"Bed"),("water",0,[.1,.36,.45,1],"river_surface")]:
        glb(assets/(name+".glb"),node,((-4.5,y,-3.5),(-4.5,y,3.5),(4.5,y,-3.5),(4.5,y,3.5)),quad,color)
    # Capsule geometry matches the collision proxy: no box corners extending
    # outside the rounded collision shape in this focused test.
    radius, half = .18, .65
    rings = []
    for i in range(7):
        angle=-math.pi/2+i*math.pi/12
        rings.append((-half+radius*math.sin(angle),max(0,radius*math.cos(angle))))
    rings.append((half,radius))
    for i in range(1,7):
        angle=i*math.pi/12
        rings.append((half+radius*math.sin(angle),max(0,radius*math.cos(angle))))
    vertices=tuple((x,r*math.cos(j*math.tau/16),r*math.sin(j*math.tau/16)) for x,r in rings for j in range(16))
    triangles=[]
    for row in range(len(rings)-1):
        for j in range(16):
            a,b=row*16+j,row*16+(j+1)%16
            c,d=a+16,b+16
            triangles.extend((a,c,b,b,c,d))
    models=[{"id":"water","path":"assets/water.glb"}]
    bodies=[]
    logs = [("BankWood",-1.3,[.75,.3,.06,1]),("RockWood",.3,[.2,.65,.22,1]),("FreeWood",1.8,[.08,.35,.7,1])]
    if water_response:
        logs.append(("FastWood",-2.7,[.65,.10,.65,1]))
    for name,z,color in logs:
        glb(assets/(name+".glb"),name,vertices,triangles,color)
        models.append({"id":name,"path":"assets/"+name+".glb","transform":{"translation":[-1.8,.03,z]}})
        bodies.append({"node":name,"radius":.4,"floor_y":-3,"restitution":.05,"friction":.4,
            "collision":{"shape":"capsule","radius_m":radius,"half_length_m":half,"axis":[1,0,0]},
            "buoyancy":{"enabled":True,"density_kg_m3":450,"linear_drag":1.5,"drag_coefficient":.8}})
        if name == "FastWood":
            bodies[-1]["initial_velocity"] = [3,0,0]
            bodies[-1]["buoyancy"].update(linear_drag=.1,drag_coefficient=.05)
    box=tuple((x,y,z) for x in (-.15,.15) for y in (-.8,.8) for z in (-.6,.6))
    faces=(0,1,3,0,3,2,4,6,7,4,7,5,0,4,5,0,5,1,2,3,7,2,7,6,0,2,6,0,6,4,1,5,7,1,7,3)
    glb(assets/"bank.glb","Bank",box,faces,[.48,.32,.13,1])
    r=.45
    stone=tuple((r*math.cos(-math.pi/2+i*math.pi/12)*math.cos(j*math.tau/24),
                 r*math.sin(-math.pi/2+i*math.pi/12),
                 r*math.cos(-math.pi/2+i*math.pi/12)*math.sin(j*math.tau/24)) for i in range(13) for j in range(24))
    rock_faces=[]
    for i in range(12):
        for j in range(24):
            a,b=i*24+j,i*24+(j+1)%24
            rock_faces.extend((a,b,a+24,b,b+24,a+24))
    glb(assets/"rock.glb","Rock",stone,rock_faces,[.4,.43,.46,1])
    models += [{"id":"bank","path":"assets/bank.glb","transform":{"translation":[.8,-.2,-1.3]}},
               {"id":"rock","path":"assets/rock.glb","transform":{"translation":[.3,0,.15]}}]
    colliders=[{"shape":"box","model_id":"bank","node":"Bank"},
               {"shape":"sphere","model_id":"rock","node":"Rock"}]
    if water_response:
        models.append({"id":"fast_bank","path":"assets/bank.glb",
                       "transform":{"translation":[.8,-.2,-2.7],"scale":[1,1,.8]}})
        colliders.append({"shape":"box","model_id":"fast_bank","node":"Bank"})
    if manual:
        colliders=[{"shape":"box","center":[.8,-.2,-1.3],"half_extents":[.15,.8,.6]},
                   {"shape":"sphere","center":[.3,0,.15],"radius_m":r}]
        if water_response:
            colliders.append({"shape":"box","center":[.8,-.2,-2.7],"half_extents":[.15,.8,.48]})
    project={"version":1,"name":"Prism Bank Rock Collision Test","renderAsset":"assets/bed.glb",
        "use_embedded_camera":False,"models":models,"timeline":"timeline.json",
        "output":{"width":720,"height":1280,"fps":fps,"seconds":16},
        "environment":{"sun_direction":[.3,1,.3],"fog_density":0},
        "physics":{"ambient_pollen":0,"water_waves":{"amplitude_m":0},
            "water_current":{"direction":[1,0,0],"speed_m_s":.3},
            "rigid_bodies":bodies,"static_colliders":colliders if enabled else []}}
    if water_response:
        project["name"] = "Prism Wood Wake Splash Test"
    (folder/"project.json").write_text(json.dumps(project,indent=2)+"\n")
    (folder/"timeline.json").write_text(json.dumps({"camera_keyframes":[{"time":0,
        "position":[0,5.8,9],"target":[0,-.2,0],"fov_deg":40,"ortho_height":14}]},indent=2)+"\n")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination",type=Path)
    parser.add_argument("--fps",type=int,choices=[24,30,60,120],default=60)
    parser.add_argument("--suite",action="store_true")
    parser.add_argument("--water-response",action="store_true",help="Add a fast purple log for clearly visible collision spray")
    args=parser.parse_args()
    if args.suite:
        for name,enabled,manual in [("enabled",True,False),("disabled",False,False),("manual",True,True)]:
            folder=args.destination/name
            create(folder,args.fps,enabled,manual,args.water_response)
            shutil.copytree(Path(__file__).resolve().parents[1]/"app/src/main/assets/shaders",folder/"shaders",dirs_exist_ok=True)
    else:
        create(args.destination,args.fps,water_response=args.water_response)
    print("Collision project ready:",args.destination)
