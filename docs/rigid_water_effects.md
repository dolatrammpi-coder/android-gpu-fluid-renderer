# Wood wakes and wet collision spray

Buoyant rigid bodies now drive water disturbances from their existing 120 Hz
physics ticks. This fixes the missing response when a floating log drifts or
strikes a bank: the previous contact detector only handled downward water entry.

No GLB changes are needed for the existing bank/rock test. Install the updated
Prism APK and render the same project in Natural or Natural Pro. A custom PBR
shader can override the bundled water rendering.

## Behavior

- Surface motion emits short trailing wave packets at 5 Hz. Direction and
  strength use velocity relative to the shared current, with an additional
  contribution from rotation of a long log. A body carried with the current
  eventually leaves little wake; a log held against a bank disturbs passing water.
- A wet bank/rock collision uses the actual incoming normal contact speed and
  contact position. It produces expanding rings, local foam and 3D droplets.
  Gentle impacts produce small spray; faster impacts produce taller/wider spray.
  Persistent resting constraint impulses do not repeatedly trigger splashes.
- Downward surface entry by a buoyant body also uses the fixed physics clock.
  Authored `[water_interactor]` animation retains the existing contact detector.
- Dry, airborne and deeply submerged bodies do not emit surface wakes/spray.
  The source and rendered water use the existing wet footprint/shoreline mask.

The effects default on for buoyant bodies. To switch them off without changing
the body's motion, set `surface_effects` inside its existing buoyancy block:

```json
{"buoyancy":{"enabled":true,"density_kg_m3":450,"surface_effects":false}}
```

Merge this field into an existing body; keep its collision proxy and all other
buoyancy settings. It has no effect on bodies with buoyancy disabled.

## Phone comparison project

Generate a direct folder, without a ZIP:

```bash
python tests/generate_static_collision_test.py /storage/emulated/0/CodedShorts3D/projects/Prism_Wood_Wake_Splash_Test --water-response --fps 120
```

Orange meets the bank slowly; green turns against the rock; blue has a clear
path. Purple starts at 3 m/s with lower drag and hits its own bank early in the
clip, making collision spray easier to inspect. The defaults are 720x1280 and
16 seconds; 1080x1920 can be selected in the app. 24/30/60/120 FPS are supported.
`--suite --water-response` creates collision-enabled, disabled and manual-proxy
control folders with bundled shaders for native validation.

## Implementation and limits

Body events use simulation ticks rather than render-frame position differences.
Duplicate samples emit nothing new; rewind clears history; catch-up integration
keeps event times and positions consistent across 24/30/60/120 FPS. Disabling
surface effects leaves rigid-body trajectories unchanged.

There are at most 128 recent body events, lasting up to 2.8 seconds. Each water
draw uses at most 12 wake packets (up to four per body, fading by 0.8 s) and four
collision/entry packets. The existing four authored contact-wave slots remain
separate. The combined splash draw is capped at 768 instances. Droplets use
gravity/air drag and retire on returning to water; they are depth-tested against
scene geometry. This is a bounded phone renderer feature, not an unbounded
particle emitter.

These are analytic surface wavelets and ballistic visual spray driven by rigid
physics. Generated waves do not feed force back into the body solver. This avoids
model-order/render-FPS feedback; ambient waves and existing authored contacts
still drive the previous buoyancy sampler. Fluid pressure around obstacles,
triangle-mesh wave reflection, droplet collisions and a full two-way fluid solver
are outside this change.

Native tests check frame-rate independence, relative current, resting-contact
suppression, dry/deep/off controls, rewind/seeking and ballistic horizontal-hit
droplets. GLES image controls compare effects on/off with identical body motion.
Software GLES tests establish correctness, not phone frame rate or thermal limits.
