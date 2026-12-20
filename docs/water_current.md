# Current-driven drift

`physics.water_current` now drives both horizontal water velocity in the
rigid-body solver and advection in the GLB river shader. An object is accelerated
by its existing water-relative linear/quadratic drag. Its velocity is not snapped
to the stream or assigned by a positional animation.

## Configuration

Merge this into the existing `physics` object in project.json / scene.json:

```json
{
  "water_current": {
    "direction": [1, 0, 0],
    "speed_m_s": 0.2
  }
}
```

| Field | Meaning |
| --- | --- |
| direction | Nonzero horizontal world vector, normalized by the parser. Y must be zero. Default [0,0,1]. |
| speed_m_s | Speed in meters per second for meter-scale scenes. Range 0–20, default 0. Reverse direction using a negative X/Z component, not negative speed. |

Bodies need `buoyancy.enabled: true`. The existing `linear_drag` and
`drag_coefficient` govern how quickly they catch the stream. Both zero is an
ideal zero-resistance reference: it can float while retaining its own horizontal
velocity. Unmarked static/animated assets keep their existing animation behavior.

Example body entry in `physics.rigid_bodies`:

```json
{
  "node": "Wood",
  "radius": 0.4,
  "floor_y": -3,
  "buoyancy": {
    "enabled": true,
    "density_kg_m3": 450,
    "linear_drag": 1.5,
    "drag_coefficient": 0.8
  }
}
```

There is no horizontal current force when the body is dry/outside the water
bounds or shoreline wet mask. Entry depth weights drag by submerged volume.
Current remains active if `wave_follow` is false; that flag only removes wave
height/vertical-velocity/tilt coupling. Density still affects quadratic drag via
the spherical mass/area approximation. The original linear drag is a configurable
damping rate, not an SI viscosity coefficient.

## Visual/physics consistency

The old hardcoded +Z visual advection at 2.15 units/s is removed. Shader texture
coordinates are now oriented to the configured current and translated by its
world velocity times scene seconds. Default zero means no advective stream;
intrinsic wave oscillation and small visual turbulence can still animate.

Ambient waves and contact-wave centers are transported by the same current in
both CPU and GPU kernels. Wave vertical velocity follows a material water parcel
so sideways transport does not get mistaken for vertical water speed. Waves
retain their intrinsic propagation independently of current advection.

Reload the source project after installing the new APK (**Reload Last Folder**)
to refresh app-managed `_engine_` shaders. Old project-local custom shaders need
the new uniform/functions to display matching advection. Their intentional
overrides are not removed automatically.

## Phone test folder

From the repository in Termux:

```bash
python tests/generate_buoyancy_test.py /storage/emulated/0/CodedShorts3D/projects/Prism_Current_Drift_Test --fps 120 --current
```

Open the generated folder directly in Prism and choose Natural / Natural Pro.
The orange board has water drag and should move toward +X (right in the fixed
camera), gradually catching the 0.2 m/s stream. The blue board has equal radius
and density but zero translational drag, so it remains as a reference. Both start
near floating equilibrium, rather than adding a drop animation. The wave
amplitude is explicitly zero to isolate current transport. Run 16 seconds.

`--current --suite` also makes a control project where the orange board's drag
is zero; both projects retain identical current shading. Existing buoyancy/wave
projects require this new block to enable a stream; default speed is zero.

## Scope and verification

This is a uniform horizontal GLB-water current. It does not solve terrain-guided
river flow, vortices around obstacles, continuous wakes, or GPU particle-jet
coupling. [Bank/rock collision](static_collision.md) requires explicit obstacle
proxies. Water bounds gate forces, not body position:
an object can coast out of the water. Existing floor/container collision is
unchanged. Place test geometry and camera bounds to allow for the travel distance.

Native tests cover zero/reverse/diagonal currents, dry and zero-drag controls,
gradual stable velocity convergence, advection invariance, and matching drift at
24/30/60/120 FPS. GLES transform feedback compares actual shader current
coordinates and advected wave kernels with the CPU across 120 cases. Render
controls isolate physical drift while retaining the same moving water shading.
These are correctness checks; final phone rendering remains a separate check.
