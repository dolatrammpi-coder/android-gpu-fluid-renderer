# Prism 2.20.0 studio tools

Open the editor, wait for the preview, and select a model in **Objects**.
Scroll the tab strip sideways to reach **Materials** and **Bones**. Preview
is temporary. Apply writes the working layer as a single shared Undo step.
Use Save Copy for a portable project. Existing version 1 projects work without
editing the GLB, manifest, or source JSON. A rig is required for Bones.

## Materials

Choose a glTF material slot, edit linear RGB, metallic, roughness, opacity and
HDR emission, then Preview and Apply. Copy values, choose another slot or
model, and Paste values to transfer factors. Restore removes that slot's edit.
Primitives sharing a slot on one model change together. Model copies have
independent overrides. The special slot -1 represents the default material.

Factors multiply imported maps and vertex colors. Opacity below 1 switches a
standard surface to the transparent pass. Alpha masks, transmission, water,
unlit surfaces and custom shaders may behave differently. The texture images
are unchanged. Transparent surfaces do not cast opaque sun shadows.

## Bones

Select a skin joint. Local XYZ rotation in degrees adds to the pose sampled
from the current clip or clip sequence. The preview displays the skeleton.
For IK, choose an end joint such as the hand, set 1–8 consecutive parent
joints within the displayed limit, and set a world XYZ target in metres.
Use **Target = current joint position** for a starting point. Set the count
to 0 to disable IK. The bounded CCD solver makes up to 12 passes, stops at a
non-joint parent and cannot stretch an unreachable limb. Targets sharing a
chain are solved in layer order. There are no anatomical joint limits, pole
vectors, retargeting or automatic foot locking in this release.

Use **Now** or type a project second, then **Add / update key**. Change the
rotation or target and repeat at another time. Apply the track, then scrub
or play. Each joint has its own keys. Use Read key, Delete key, Clear keys or
Reset joint to revise it. Rotation uses quaternion interpolation and the
world target uses linear interpolation. The chain count applies to the track.

## Lighting

- Sun keys store direction, linear color, intensity and exposure. Point and
  spot keys store position, color, intensity and range. Spots also store
  direction and cone angle. Add keys from the relevant group, then Apply
  lighting. A nonempty track takes precedence over its static fields.
- Drag an unlinked, unkeyed numbered lamp in preview at fixed camera depth.
  Use the XYZ fields for depth, keyed lamps and linked lamps. A spot has a
  direction line. Guides are Android overlays and stay out of PNG and MP4.
- Select a target in Objects, then use Link selected model / mesh. Position
  and spot direction now use the target's local frame. Detaching retains
  the same numbers as world values. Missing or inactive targets mute the lamp.
- Choose an existing project-relative HDR panorama or supported KTX cubemap
  under **Project HDR / KTX** for sky and image-based lighting. Restore the
  authored pair independently. Include the asset in the imported folder or ZIP.
- Sun shadow coverage limits the half extent in metres per world axis
  (default 18, range 1–10000). Increase it if distant casters fall outside.
  A larger box trades detail for coverage on the same 2048² map. The fit
  includes skinned joint positions and aligns to shadow texels. Local lights
  still do not have individual shadow maps.

## Trails and particles

- Attach a smoke or fire emitter to a moving model or mesh. Enable World
  trail to retain each particle's birth transform. Choose the animated mesh
  for motion inside a GLB. The model root only supplies whole-model motion.
  Local mode remains the default. An inactive target prevents new births.
  Existing world particles finish their lifetime even after target unload.
  The renderer samples on the 120 Hz simulation clock and rebuilds birth
  frames on rewind. A long seek with physics can require replay.
- Life keys use normalized particle age from 0 to 1. Enter size, opacity
  and RGB tint multipliers, then add a key. Use at least two ages for a ramp.
  These multipliers combine with the project-time animation and natural fade.
- Choose a rigid triangle mesh in Objects, return to VFX and choose
  **Collide with selected mesh**. A target can differ from the attachment.
  Bounce 0 sticks at first contact. Positive values reflect the normal
  component of motion. Each emitter can use one target. The renderer sweeps
  the particle centre over up to 64 arc segments against the triangles at
  the target's current transform. There is no moving-surface history, repeated
  bounce, skin, morph, wind or water deformation collision. The floor remains
  independent. Smoke and fire use animated point sprites, without a volume solver.

## Termux and MCP

Read scene.get first and check snapshot_current. Use the returned revision for
scene.validate and scene.patch. Build updates from the saved layer to preserve
other keys and overrides. snapshot.studio.materials includes evaluated factors
and an authored block. snapshot.studio.bones includes parent, position and
max_chain. The catalog covers loaded assets with caps of 2048 materials and
4096 joints. Check studio.truncated. Use snapshot.nodes[].particle_collider to
find eligible collision nodes. A fresh, complete catalog checks loaded target
identities before MCP writes. Unloaded assets resolve at render time.

Example using the existing client to change only one material. Set MODEL and
SLOT to a pair from the catalog. Run the final command only to save the edit.

```bash
python prismctl.py state > state.json
MODEL=source:0 SLOT=0 python - <<'PY'
import json,os
s=json.load(open('state.json'))
assert s['snapshot_current']
model,slot=os.environ['MODEL'],int(os.environ['SLOT'])
def match(m):
    return (m['model_key'],m['slot'])==(model,slot)
v=next(m for m in s['snapshot']['studio']['materials'] if match(m))
v.pop('authored',None)
v.update(roughness=0.28,metallic=0.65)
rows=[m for m in s['layer'].get('materials',[]) if not match(m)]+[v]
args=dict(revision=s['revision'],ops=[dict(op='add',path='/materials',value=rows)])
json.dump(args,open('material.json','w'))
PY
python prismctl.py call scene.validate @material.json
python prismctl.py call scene.patch @material.json
```

Optional layer fields use stable source:N or copy:ID identities. Read
[the base lighting fields](lighting_editor.md) and [VFX emitter schema](vfx_editor.md)
before modifying their nested tracks.

| Path | Value |
| --- | --- |
| /materials | Up to 1024 unique model_key + slot records with name, color RGB, opacity, roughness, metallic (0–1) and emissive RGB (0–1000000) |
| /poses | Up to 512 unique model_key + node records with name, rotation_deg XYZ, ik_chain, target XYZ and optional keys containing time, rotation_deg and target. Target required with IK |
| /lighting/keys | time, direction, color, intensity, exposure |
| /lighting/local_lights/N/keys | time, position, color, intensity, range, plus direction and cone_degrees for spots |
| /lighting/local_lights/N/attachment | model_key, node (-1 for model) and name |
| /lighting/environment | Relative .hdr or .ktx asset path. Remove field to restore source |
| /lighting/shadow_extent | Maximum half extent in metres |
| /vfx/emitters/N/world_trail | Boolean, requires attachment when true |
| /vfx/emitters/N/life_curve | Up to 32 ascending ages. Each record has age, size (0–32), opacity (0–1), tint RGB (0–32) |
| /vfx/emitters/N/collision | model_key, node, name, bounce (0–1) |

Project-time tracks hold endpoints and accept up to 128 increasing key times
within the project. Delete linked lights or detach their target before removing
a model copy. The same applies to VFX attachments and collision targets.
