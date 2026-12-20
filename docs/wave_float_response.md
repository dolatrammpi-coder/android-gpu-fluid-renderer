# Floating objects follow the water waves

Buoyancy-enabled rigid bodies now sample a time-varying water level and normal
at every 120 Hz physics tick. The water-relative vertical velocity drives drag;
the surface slope applies a damped restoring angular response. Objects can bob,
pitch and roll instead of settling at a permanently flat water level.

The ambient swell and contact ripple kernels are shared mathematically with the
river shader. They use world XZ coordinates and absolute scene seconds. Existing
shader-only fine ripples remain visual detail. There is no random independent
object animation: body mass/density, drag and the evolving wave field determine
the response. Natural Pro's repeated samples do not advance the simulation twice.

## Existing buoyancy projects

Install the updated APK, then **Reload Last Folder** to refresh the engine-owned
PBR shader in the imported project. Choose Natural / Natural Pro and render the
same `Prism_Buoyancy_Drag_Test` project. Its existing buoyancy-enabled Wood node
gets wave following by default. The default ambient amplitude is 0.06 meters.
The 24/30/60/120 FPS choice does not require retiming the project.

Projects explicitly setting ambient amplitude to zero retain a calm surface
between contacts; impact ripples can still affect a floating body. Projects
without enabled rigid-body buoyancy retain their authored object animations.
Intentional custom PBR shaders must implement the updated wave uniforms/kernels
to match the new physical response visually.

## Controls

Merge this block into the existing project's `physics` object:

```json
{
  "water_waves": {
    "amplitude_m": 0.06,
    "wavelength_m": 4,
    "direction": [0.8, 0, 0.6],
    "speed_scale": 1
  }
}
```

| Field | Behavior |
| --- | --- |
| amplitude_m | Primary swell amplitude; default 0.06, range 0–1 m. A second oblique component has 35% of this amplitude. Zero disables ambient swell. |
| wavelength_m | Primary wavelength; default 4, range 0.25–1000 m. Excessively steep amplitude/wavelength combinations are rejected. |
| direction | Nonzero horizontal world vector; default [0.8,0,0.6], Y must be 0. |
| speed_scale | Wave phase speed multiplier; default 1, range 0–4. Zero freezes ambient wave phase, preserving its spatial slope. |

In each existing `rigid_bodies` entry's `buoyancy` object:

```json
{
  "enabled": true,
  "density_kg_m3": 450,
  "wave_follow": true,
  "wave_tilt_strength": 1
}
```

`wave_follow` defaults to true. False is an A/B control using the mean flat
level, with no wave velocity/tilt. `wave_tilt_strength` defaults to 1, range 0–4.
Set it to zero for wave-driven heave with no restoring tilt. The existing
`angular_drag`, linear drag and quadratic drag still apply. The response can lag
or overshoot the wave because the body has inertia; it is not rigidly snapped
onto a sampled surface. Preserve model units, radius and center-origin setup.

The restoring response preserves the authored rest orientation. It is strongest
while partly submerged and fades to zero when dry or fully submerged. A sinking
stone is not continuously forced to align with the surface after submersion.
Existing floor/container collision still applies.

## A longer board for a clearer phone test

From the repository, create a project folder directly in Termux:

```bash
python tests/generate_buoyancy_test.py /storage/emulated/0/CodedShorts3D/projects/Prism_Wave_Float_Test --fps 60 --waves
```

Open that folder in Prism. It contains a long orange board on the left and the
existing two stone controls. At 4–10 seconds the board should still move and tilt
after the initial splash has decayed. The focused test uses 0.1 m swell amplitude,
4 m wavelength and 0.65 speed scale. Camera and object falling motion have no
authored animation, making the physical response easy to identify.

`--waves --suite` creates enabled/disabled comparison projects for native tests.
They retain the same wave shading; the disabled control changes body following.
The test runner also creates a tilt-strength-zero control to isolate rotation
from vertical movement.

## Physical and rendering scope

Buoyant volume remains the existing sphere approximation, even for the visible
board. The angular response is a bounded spring/damping approximation, not a
distributed hull-pressure or center-of-mass solver. Water geometry is still the
authored/fitted plane: wave height affects shading/refraction and body forces,
not a tessellated, displaced fluid mesh. Shoreline wet masking gates forces and
attenuates wave response near shallow edges (CPU atlas sampling is approximate).
Uniform [current-driven drift](water_current.md) can be configured separately.
There is no continuous wake, obstacle reflection or boat-hull stability solver.

Up to the same four recent matching contact events affect a body's surface
sample and a water draw. Newly detected contact events enter subsequent physics
ticks; contact timing remains sampled from rendered body positions. The ambient
wave response itself is fixed-step and independent of export FPS.

## Verification

- Scene tests verify visible heave/tilt, wave-follow-off and tilt-only controls,
  dry behavior, repeated samples, rewind, and matching 24/30/60/120 FPS poses.
- A GLES transform-feedback test runs the **actual wave functions extracted
  from pbr_scene.frag** against the CPU kernels for 120 parameter/position/time
  samples, including disabled swell and expired/not-yet-born impacts.
- Native GLES image controls isolate board tilt while leaving vertical physics
  and wave shading unchanged. Five later frames changed 65–142 pixels from tilt
  alone at 180 x 320; combined wave response changed 92–507 pixels.
- These are native correctness checks. APK build and phone-render confirmation
  are separate; the existing full-suite baseline image caveats remain documented
  in water_body_physics.md.
