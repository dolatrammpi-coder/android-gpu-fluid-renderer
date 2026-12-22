# Realistic motion controls and 1080p PNG

Prism 2.21.0, versionCode 38.

## Character motion

Choose a rigged model in Objects, then a joint in Bones. Apply saves one shared
Undo step. Preview is temporary. Save Copy retains the layer. These controls
are opt-in and require setup for the character and shot.

- Joint limits clamp local Euler XYZ rotations relative to the bind pose.
  Enable limits and set min/max on each parent joint controlled by IK. They
  affect the imported clip, pose offsets and solver corrections. Matrix-authored
  joint poses retain their original matrices and cannot use these TRS limits.
- A pole target guides the bend plane of a two-parent IK limb. Pick the hand
  or foot, set IK parent count to 2, and place the world-space pole away from
  the root-to-tip line. A collinear pole has no effect.
- Plant foot holds the static Target position in world space between start
  and end seconds. Use Target = current joint position at the planting frame,
  then set the interval. Fade blends contact in/out. This is authored contact,
  without automatic terrain detection or root-height correction. Set a
  different interval/target for a later step by editing the track.
- Pose / IK weight blends a local offset or target correction with the sampled
  animation. Smooth pose keys ease the interpolation between existing rotation
  and target keys. Existing clip-sequence incoming crossfades and camera
  smooth/Bezier easing remain available in Timeline. Camera's Ease camera moves
  action sets existing non-cut keys to smooth easing in one Undo step.
- Secondary rotation delay samples that joint's imported clip/sequence at an
  earlier time and blends its rotation. Start with lag 0.05–0.1 seconds and
  strength 0.2–0.4 for a suitable accessory joint. It does not simulate cloth
  meshes or generate motion for a static rig. Translation is unchanged.

The deterministic controls share preview and MP4 rendering. CCD uses up to 16
passes. Conflicting limits, unreachable targets, shared chains or nonuniform
scale can leave an IK error. Configure anatomical bounds for the actual rig.
Retargeting, gait recognition and arbitrary per-bone clip mixing remain future
work. Test the saved setup on the device before a final manual render.

## MCP pose fields

Existing /poses rows accept the following optional fields. Defaults preserve
older projects.

| Field | Meaning |
| --- | --- |
| limits_min, limits_max | XYZ degrees, -180 to 180, min <= max |
| pole | World XYZ target, applies to two-parent IK |
| weight | 0–1, default 1 |
| smooth | Boolean, default false |
| lock_from, lock_until | Project seconds, increasing interval, requires IK |
| fade | Contact fade seconds, 0–2, default 0.1 |
| lag | Earlier clip sample offset, 0–0.3 seconds |
| lag_strength | Delayed rotation blend, 0–1, default 0 |

Limit and interval fields belong to the joint row, outside keys. The existing
keys still contain time, rotation_deg and target. During a plant interval the
static target overrides animated targets. Outside the interval IK is disabled
for that row, while local rotation offsets and limits remain active. Pole and
limits can conflict. Incoming and outgoing fades multiply for short intervals.

## True 1080p GPU PNG

Use Save 1080p PNG on the phone, or send preview.screenshot with
resolution set to 1080p. The default resolution value preview retains the
existing surface capture behavior.

```bash
python prismctl.py call preview.screenshot '{"resolution":"1080p"}'
python prismctl.py screenshot /storage/emulated/0/Download/Prism_1080p.png 1080p
```

The renderer allocates temporary render targets and redraws the current sampled
scene at 1080×1920, or 1920×1080 for a landscape preview. This works when the
displayed surface is small. It uses the same preview assets and simulation
state, followed by the normal PNG encoding. The temporary targets are released
after readback. It requires additional GPU memory and can fail on a busy device.
An explicit camera aspect override still determines the camera projection.

max_width/max_height optionally downsize the captured image. Omit these to
retain the 1080p dimensions. The result includes source_width/source_height,
frame, seconds and the evaluated capture snapshot. PNG size is bounded at
8 MiB. Preview must be foreground and ready, with drafts applied/cancelled.
Playback pauses for capture. This feature does not start an MP4 export.
