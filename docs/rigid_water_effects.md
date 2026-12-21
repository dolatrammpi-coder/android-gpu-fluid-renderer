# Prism 1.3.0 shared water and floating-body response

Buoyant bodies generate contact waves and wakes. On the next 120 Hz tick,
all bodies sample the completed shared water field for height, vertical water
velocity and surface slope. Prism 1.5.0 also samples horizontal parcel velocity. A returning disturbance can lift or tilt another
log and apply a bounded horizontal pressure force. Long logs use a gradient
fitted between their wet ends to soften short, under-resolved waves.

No GLB changes are needed for the existing bank/rock test. Install the updated
Prism APK and render the same project in Natural or Natural Pro. A custom PBR
shader can override the bundled water rendering.

## Behavior

- Surface motion samples both sides of the trailing end at 20 Hz. Direction and
  strength use velocity relative to the shared current, with an additional
  contribution from rotation of a long log. A body carried with the current
  eventually leaves little wake; a log held against a bank disturbs passing water.
- A wet bank/rock collision uses the actual incoming normal contact speed and
  contact position. It produces a pulse, local foam and 3D droplets.
  Gentle impacts produce small spray; faster impacts produce taller/wider spray.
  Persistent resting constraint impulses do not repeatedly trigger splashes.
- Downward surface entry by a buoyant body also uses the fixed physics clock.
  Authored `[water_interactor]` animation retains the existing contact detector.
- Dry, airborne and deeply submerged bodies do not emit surface wakes/spray.
  The source and rendered water use the existing wet footprint/shoreline mask.

The effects default on for buoyant bodies. To stop that body from generating
water disturbances, set `surface_effects` inside its existing buoyancy block:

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

## Checking the reflections

Use Natural or Natural Pro. Watch the purple log during the first second.
Look for a returning crest on the impact side of the wall, followed by
weaker crests travelling around the ends. Around 4 seconds look for the
green log by the round rock. Around 7 seconds check the orange log by the
other bank. The blue log is the free drift control.

Use the [static collider settings](static_collision.md) to mark a box wall
or spherical rock. Both manual and GLB node colliders block waves where they
intersect the water plane. A bridge deck entirely above the water leaves the
channel open. A fitted shoreline also blocks dry areas and slows waves in
shallow water. Arbitrary visible triangles need a collision proxy or a
fitted shore to act as barriers.

Buoyant bodies retain a darker, smoother wet band that recedes and fades
over four seconds after leaving the water. Static GLB collider nodes whose
centres lie in the wet footprint get a waterline where they cross the surface.
Manual collider shapes have no material binding. The surface_effects switch
controls body waves and spray independently of wet shading. Turning it off
can also change subsequent body motion because its waves no longer return.
Other sources can still affect that body. Set wave_follow to false to disable
its response to surface disturbances.

## Implementation and limits

The first four water surfaces of a Natural scene with rigid bodies, static
colliders or a fitted shoreline use a 120 Hz linear height field. The grid
uses up to 160 cells on the long side for both preview and export. Sharing the
same physical grid keeps the result independent of the output mode. Natural
Pro export retains its existing two spatial samples for image quality.
Cells exchange wave energy across wet faces. Closed faces reflect waves,
and open boundaries use a damping strip. Signed heights add or cancel.
The current transports disturbances and foam. A lower bulk damping lets
returned wavefronts travel farther. Quiet fields sleep only after their height,
velocity and foam have decayed below a threshold. Warped value noise breaks
foam into irregular patches without the old intersecting sine pattern. The fragment shader uses
height and slope to change refraction, light and normals. Prism 1.4.0 also supports [refined, displaced water geometry](water_surface_geometry.md).
The original GLB stays intact on disk. Additional surfaces use the analytic fallback.

The event buffer keeps up to 512 body events for 2.8 seconds. Coupled scenes
advance bodies, authored contacts and water at common ticks. A backward seek
resets both systems and replays from zero. Forward seeking also integrates all
ticks, so long seeks can take time on the phone. Non-coupled analytic scenes
retain their existing animation sampler. The combined spray draw remains capped at 768 droplets.
Droplets follow gravity and air drag until re-entry. The grid does not
collide airborne droplets. This is a bounded linear surface approximation.
It does not solve volumetric fluid pressure, moving-body mesh boundaries,
breaking-wave overturning or exact energy exchange between rigid bodies
and water. Ambient swell remains an authored function.

Run `bash tests/run_native_tests.sh` on a host with GLES development headers
and Mesa. The grid tests measure reflection, delayed travel around a rock,
isolation across thin walls and dry banks, replay and matching results at
24/30/60/120 FPS. GLES comparisons isolate the visible response by rendering
surface effects enabled and disabled, and invisible wall controls isolate
returning crests from object shading. A coupled regression checks body response,
model order, direct seeking and 24/30/60/120/240 FPS. Renderer image comparisons
check matching results after 30/60/120 FPS update schedules. Measure speed
and heat on the target phone.


## Straight colour edges in the test scene

The original test bed is a finite rectangle, three metres below the water.
At an oblique camera angle some water pixels see the bed, while others see
beyond its edge. A comparison that extends only the bed removes the straight
colour boundary. This is part of the fixture geometry. The renderer preserves
real bed edges. The existing phone folder retains that geometry.

Orthographic views now use a constant view direction for Fresnel, lighting
and refraction. Perspective views retain per-pixel camera rays.
