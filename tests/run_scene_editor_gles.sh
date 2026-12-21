#!/usr/bin/env bash
set -euo pipefail
RENDERER_REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$RENDERER_REPO_ROOT"
: "${RENDERER_TEST_BUILD:?Set the native test output directory}"
python3 tests/generate_smoke_projects.py "$RENDERER_TEST_BUILD/editor_fixture"
python3 - "$RENDERER_TEST_BUILD" <<'PYEDITORSETUP'
from pathlib import Path
import json,shutil,sys
root=Path(sys.argv[1])
for variant in ("base","move","hide","copy"):
    folder=root/("editor_"+variant)
    shutil.copytree(root/"editor_fixture/scene_only",folder,dirs_exist_ok=True)
    p=folder/"project.json";doc=json.loads(p.read_text());doc["use_embedded_camera"]=False
    doc["timeline"]="editor_camera.json";p.write_text(json.dumps(doc))
    (folder/"editor_camera.json").write_text(json.dumps(dict(camera_keyframes=[
        dict(time=0,position=[0,2,6],target=[0,.5,0],ortho_height=7,fov_deg=40)])))
    rows=[dict(source_index=0,visible=variant!="hide",transform=dict(translation=[1,0,0] if variant=="move" else [0,0,0]))]
    if variant=="copy":rows.append(dict(source_index=0,copy_id="editor_copy_test",transform=dict(translation=[1.3,0,0])))
    if variant!="base":(folder/"scene_edits.json").write_text(json.dumps(dict(version=1,objects=rows)))
PYEDITORSETUP
for variant in base move hide copy; do
  PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/editor_$variant" "$RENDERER_TEST_BUILD/editor_$variant" .5
done
PRISM_STYLE=0 PRISM_EDITOR_SELECT=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
  "$RENDERER_TEST_BUILD/editor_base" "$RENDERER_TEST_BUILD/editor_highlight" .5
python3 - "$RENDERER_TEST_BUILD" <<'PYEDITOR'
from pathlib import Path
import sys
root=Path(sys.argv[1])
def image(v):
    return (root/f"editor_{v}_0.ppm").read_bytes().split(b"\n",3)[3]
base=image("base")
for v in ("move","hide","copy","highlight"):
    out=image(v)
    count=sum(max(abs(base[i+j]-out[i+j]) for j in range(3))>=4 for i in range(0,len(base),3))
    assert count>30,(v,count)
    print("PASS: model editor image control",v,count)
PYEDITOR

# A fixed editor camera overrides an embedded camera in the actual export renderer.
python3 - "$RENDERER_TEST_BUILD" <<'PYCAMSETUP'
from pathlib import Path
import json,shutil,sys
root=Path(sys.argv[1])
for variant in ("authored","fixed","pan","perspective","restored"):
    dest=root/("camera_"+variant)
    shutil.copytree(root/"editor_base",dest,dirs_exist_ok=True)
    p=dest/"project.json";doc=json.loads(p.read_text());doc["use_embedded_camera"]=True;p.write_text(json.dumps(doc))
    camera=dict(position=[0,2,6],target=[0,.5,0],fov_deg=40,ortho_height=7)
    if variant=="pan":camera.update(position=[1,2,6],target=[1,.5,0])
    if variant=="perspective":camera["ortho_height"]=0
    if variant!="authored":
        (dest/"scene_edits.json").write_text(json.dumps(dict(version=1,
            objects=[dict(source_index=0)],camera=None if variant=="restored" else camera)))
PYCAMSETUP
for variant in authored fixed pan perspective restored; do
  PRISM_STYLE=0 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
    "$RENDERER_TEST_BUILD/camera_$variant" "$RENDERER_TEST_BUILD/camera_$variant" .5
done
python3 - "$RENDERER_TEST_BUILD" <<'PYCAMCHECK'
from pathlib import Path
import sys
root=Path(sys.argv[1])
def image(v):return (root/(v+"_0.ppm")).read_bytes().split(b"\n",3)[3]
assert image("camera_fixed")==image("editor_base"), "Editor camera must replace the GLB view"
assert image("camera_authored")==image("camera_restored"), "Restore must recover the exact GLB view"
for v in ("authored","pan","perspective"):
    a,b=image("camera_fixed"),image("camera_"+v)
    count=sum(max(abs(a[i+j]-b[i+j]) for j in range(3))>=4 for i in range(0,len(a),3))
    assert count>30,(v,count)
    print("PASS: camera editor export image control",v,count)
PYCAMCHECK
