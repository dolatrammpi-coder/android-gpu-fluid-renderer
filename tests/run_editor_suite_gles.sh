#!/usr/bin/env bash
set -euo pipefail
: "${RENDERER_TEST_BUILD:?Set native test output directory}"
cd "$(dirname "$0")/.."
python3 - "$RENDERER_TEST_BUILD" <<'PY'
from pathlib import Path
import json,shutil,sys
root=Path(sys.argv[1]);base=root/'editor_base'
camera=dict(position=[0,2,6],target=[0,.5,0],fov_deg=40,ortho_height=7)
for variant in ('base','node_move','node_hide','model_move','hidden_time','track','follow','fx_on','fx_off','embedded'):
 dest=root/('suite_'+variant);shutil.copytree(base,dest,dirs_exist_ok=True)
 p=dest/'project.json';project=json.loads(p.read_text());project['use_embedded_camera']=variant=='embedded'
 if variant.startswith('fx_'):
  project['physics']=dict(ambient_pollen=0,emitters=[dict(type='sparks',position=[0,0,0],count=80,size=.1,start_time=0,end_time=1,lifetime=1.2)])
 p.write_text(json.dumps(project))
 layer=dict(version=1,objects=[dict(source_index=0)])
 if variant.startswith('node_'):
  layer['nodes']=[dict(model=0,node=1,name='morph',visible=variant!='node_hide',transform=dict(translation=[1,0,0] if variant=='node_move' else [0,0,0],rotation_deg=[0,0,0],scale=[1,1,1]))]
 if variant=='model_move':layer['objects'][0]['transform']=dict(translation=[1,0,0])
 if variant=='hidden_time':layer['objects'][0]['timing']=dict(**{'from':.7},until=1.8,animation_start=0)
 if variant in ('track','follow'):layer['camera']=camera
 if variant=='follow':layer['follow']=dict(model=0,node=1)
 if variant=='track':layer['camera_track']=[dict(camera,time=0),dict(camera,time=2,position=[2,2,6],target=[2,.5,0],easing='linear')]
 if variant=='fx_off':layer['effects']=[dict(index=0,enabled=False,**{'from':0},until=1)]
 (dest/'scene_edits.json').write_text(json.dumps(layer))
(root/'live_layer.json').write_text(json.dumps(dict(version=1,_live_geometry=True,objects=[dict(source_index=0,transform=dict(translation=[1,0,0]))])))
PY
for variant in base node_move node_hide model_move hidden_time track follow fx_on fx_off embedded; do
 PRISM_STYLE=0 PRISM_EDITOR_DUMP=1 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
  "$RENDERER_TEST_BUILD/suite_$variant" "$RENDERER_TEST_BUILD/suite_$variant" .5
done
python3 - "$RENDERER_TEST_BUILD" <<'PY'
from pathlib import Path
import sys,json,shutil
r=Path(sys.argv[1]);snapshot=json.loads((r/'suite_embedded_0.json').read_text())
dest=r/'suite_captured';shutil.copytree(r/'suite_embedded',dest,dirs_exist_ok=True)
(dest/'scene_edits.json').write_text(json.dumps(dict(version=1,objects=[dict(source_index=0)],camera=snapshot['camera'])))
PY
PRISM_STYLE=0 PRISM_EDITOR_DUMP=1 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
 "$RENDERER_TEST_BUILD/suite_captured" "$RENDERER_TEST_BUILD/suite_captured" .5
PRISM_STYLE=0 PRISM_EDITOR_DUMP=1 PRISM_EDITOR_LIVE_LAYER="$RENDERER_TEST_BUILD/live_layer.json" LIBGL_ALWAYS_SOFTWARE=1 \
 "$RENDERER_TEST_BUILD/smoke_gles" "$RENDERER_TEST_BUILD/suite_base" "$RENDERER_TEST_BUILD/suite_live" .5 .5
python3 - "$RENDERER_TEST_BUILD" <<'PY'
from pathlib import Path
import json,sys
r=Path(sys.argv[1])
def image(v,i=0):return (r/f'suite_{v}_{i}.ppm').read_bytes().split(b'\n',3)[3]
def data(v):return json.loads((r/f'suite_{v}_0.json').read_text())
def node(v):return next(n for n in data(v)['nodes'] if n['node']==1)
a=image('base')
def matrix_product(a,b):
 return [sum(a[k*4+r]*b[c*4+k] for k in range(4)) for c in range(4) for r in range(4)]
for v in ('base','node_move','node_hide','model_move','embedded'):
 snapshot=data(v)
 product=matrix_product(snapshot['view_projection'],snapshot['inverse_view_projection'])
 assert max(abs(x-(1 if i%5==0 else 0)) for i,x in enumerate(product))<1e-3
 for n in snapshot['nodes']:
  for key in ('world_matrix','model_matrix'):
   assert len(n[key])==16 and all(__import__('math').isfinite(x) for x in n[key])
  assert len(n['local_min'])==len(n['local_max'])==len(n['world_min'])==len(n['world_max'])==3
  if n['pickable']:
   product=matrix_product(n['world_matrix'],n['inverse_world'])
   assert max(abs(x-(1 if i%5==0 else 0)) for i,x in enumerate(product))<1e-3
assert not node('node_hide')['active']
print('PASS spatial catalog matrices, inverse projection, active visibility and bounds')
for n in data('base')['nodes']:
 for key in ('model_screen','model_axes','handle_screen','handle_axes'):
  assert key in n,(key,n['node'])
for v in ('node_move','node_hide','model_move','hidden_time','track','follow'):
 b=image(v);count=sum(max(abs(a[i+j]-b[i+j]) for j in range(3))>=4 for i in range(0,len(a),3))
 assert count>30,(v,count);print('PASS editor suite image',v,count)
x,y=node('base')['center'],node('node_move')['center']
assert abs(y[0]-x[0]-1)<1e-5 and max(abs(y[i]-x[i]) for i in (1,2))<1e-5
assert not node('node_hide')['visible']
assert any(not n['editable'] for n in data('base')['nodes']), 'Skinned meshes must not be offered for node editing'
assert image('fx_off')==a, 'Muted particles must produce no pixels'
assert image('fx_on')!=a, 'Enabled VFX must render'
assert image('live',1)==image('model_move'), 'Live cached asset transform must match reloaded export configuration'
p,q=image('embedded'),image('captured')
assert max(abs(x-y) for x,y in zip(p,q))<=2, 'Captured GLB view must preserve framing/lens'
follow=data('follow');target=node('follow')['center']
assert max(abs(x-y) for x,y in zip(follow['camera']['target'],target))<1e-4
assert abs(data('track')['camera']['position'][0]-.5)<1e-4
print('PASS editor capture, bounds catalog, skin guard, node offset, effect mute, tracking and live-resource reuse')
PY
