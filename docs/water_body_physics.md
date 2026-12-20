# Rigid bodies: clock, buoyancy and water resistance

Physics now uses an independent 120 Hz tick clock for each visible GLB asset.
Stepping another asset at the same timestamp no longer consumes its time delta.
Repeated render samples reapply the physical pose without advancing the solver;
rewinding resets every asset once. Detaching at time zero preserves the authored
world position, rotation and scale.

## Enable water forces in a project

Add a rigid body to the existing `physics.rigid_bodies` array in `project.json`
(or the manifest format's `scene.json`). Node names must be unique across assets.

```json
{
  "physics": {
    "rigid_bodies": [
      {
        "node": "Wood",
        "detach_at": 0,
        "radius": 0.4,
        "gravity": -9.81,
        "floor_y": -3,
        "restitution": 0.05,
        "buoyancy": {
          "enabled": true,
          "density_kg_m3": 450,
          "water_density_kg_m3": 1000,
          "linear_drag": 1.5,
          "drag_coefficient": 0.8,
          "angular_drag": 2
        }
      }
    ]
  }
}
```

Keep `Wood` as an active GLB node. Put its origin at the object's physical center.
`radius` is a world-space radius in meters when one world unit is one meter;
match it to the visible object after its model transform. `floor_y` is the actual
floor height, not the center's resting height. Floor contact adds the collision
proxy's oriented support height (the body radius for the default sphere).
Set `detach_at` to when the authored animation should hand control to physics.
After detachment the dynamic transform controls the body and its descendants.

The GLB water surface needs a recognized mesh-node name such as `river_surface`
or `water_surface`. Use Natural / Natural Pro for the river rendering path.
All water/terrain animations are sampled before any body is integrated, so the
model list can put water before or after the body. A fitted shoreline's wet mask
also gates forces: dry atlas cells receive no buoyancy or drag. Unfitted water
uses the existing water mesh's world XZ bounds and mean plane level.

Buoyancy-enabled bodies automatically use their configured radius/origin for
the existing entry ripple and 3D splash effects. An additional
`[water_interactor]` tag is not required for these bodies. Tagged, animation-only
objects retain their previous contact effects.

## What the controls mean

| Field | Meaning |
| --- | --- |
| enabled | Opt in to water forces; default false keeps existing projects' motion |
| density_kg_m3 | Body density, 1–100000; default 650 |
| water_density_kg_m3 | Liquid density, 1–10000; default 1000 |
| linear_drag | Volume-weighted damping in 1/s, 0–100; default 1.5 |
| drag_coefficient | Dimensionless quadratic drag coefficient, 0–100; default 0.8 |
| angular_drag | Volume-weighted angular damping in 1/s, 0–100; default 2 |

For the same radius and water density, a density of 450 floats with approximately
45% of its spherical volume submerged. A density of 2600 sinks. A fully submerged
body of density 1000 is neutrally buoyant in still water of density 1000.
This uses the actual spherical-cap volume, rather than a fixed upward animation.
Quadratic drag accounts for the sphere's area-to-mass ratio. Analytic drag decay
reduces relative speed without reversing its direction at large entry speeds.
Setting both drag values to zero keeps buoyancy and removes translational water
resistance. None of these values changes the GLB material or infers its density.

## Phone comparison project

Run from the repository in Termux (Python standard library only):

```bash
python tests/generate_buoyancy_test.py /storage/emulated/0/Download/Prism_Buoyancy_Test --fps 60 --zip
```

Import `Prism_Buoyancy_Test.zip`, choose Natural or Natural Pro, then render.
Three independent GLB bodies start at equal height and size:

| Position | Body | Expected result |
| --- | --- | --- |
| Left, orange | Wood, density 450 | Enters, bobs, then floats near the surface |
| Center, grey | Stone, density 2600, drag enabled | Sinks with water resistance |
| Right, dark grey | Same stone, both translational drag controls zero | Sinks faster |

Compare the first 1–2 seconds for entry/drag and the later seconds for floating.
Select 30/60/120 FPS in the app without changing the duration or authored timing.
The old water-contact test remains useful for wave/splash comparisons but needs
new rigid-body entries to exercise buoyancy; its existing authored drops alone
do not enable these forces.

## Scope

This is spherical rigid-body buoyancy in GLB water volumes, with central forces,
angular damping and an approximate wave-restoring response. See
[wave heave and tilt](wave_float_response.md) for the shared wave field and controls.
It does not infer arbitrary hull volume, solve distributed pressure on a hull, sample individual GPU jet particles,
or solve displaced water volume back into the fluid solver. The return effect
on the water is the existing entry ripple/splash. Continuous wakes and fully
coupled fluid pressure are separate work. Set floor/container collision data to
match the bed. [Static bank/rock proxies](static_collision.md) add obstacle contact;
arbitrary GLB triangle-mesh terrain collision is not implemented.
Forces are sampled at the body center's XZ location. Unfitted bounds are an
approximation for irregular shorelines; use supported shoreline fitting there.
Body drag includes wave vertical velocity and the configured
[horizontal current](water_current.md), shared with the river shader.
Very small/fast bodies can still need a
smaller physics step or swept collision in future work.

Regression coverage includes asset order, multiple GLBs, repeated samples,
rewind, detach-at-zero pose, dry controls, float/sink equilibrium, drag stability
and equal elapsed-time results at 24/30/60/120 FPS. Native GLES smoke tests are
correctness checks, not phone GPU speed measurements.

### Buoyancy-only baseline validation (before wave response)

- Configuration, animation runtime, splash-motion and new scene-physics tests passed.
- The GPU fluid reset/replay/wetness/FPS checks passed on Mesa software GLES 3.2.
- The new enabled/disabled buoyancy render control had identical initial frames;
  later samples changed 458 and 432 pixels, respectively, at 180 x 320.
- The existing shoreline-fit image comparison passed.
- The complete existing image suite is **not green** in this environment:
  Natural Pro material-layer A/B and the old contact-ripple image checks produced
  identical control images. The original, pre-change renderer reproduced both
  failures; the old contact frames also matched the updated renderer byte for byte.
  They are not counted as passes for this work. Verify final appearance on the
  phone separately; no APK build or hardware-encoder test was run here.
