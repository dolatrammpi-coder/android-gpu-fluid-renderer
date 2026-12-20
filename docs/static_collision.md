# Bank and rock collision

Rigid bodies now contact opt-in static boxes/spheres using sphere or capsule
proxies. Translation is swept before movement to prevent tunneling through thin
obstacles. Contacts apply restitution, friction and off-center angular impulses.
The existing 120 Hz per-asset clock, buoyancy, wave response and current remain.

## Static obstacles

Merge into the existing `physics` object:

```json
{
  "static_colliders": [
    {"shape": "box", "center": [0.8,-0.2,-1.3], "half_extents": [0.15,0.8,0.6]},
    {"shape": "sphere", "center": [0.3,0,0.15], "radius_m": 0.45}
  ]
}
```

Use several solid boxes to follow a bank, and spheres for rounded rocks. Match
world-space centers/sizes to the visible geometry. These are not container
interiors. Maximum combined count: 256. `padding_m` expands a proxy (default 0,
range 0–10). Restitution defaults to 0.15, range 0–1; friction defaults to 0.5,
range 0–2. Manual radius and half-extents must be positive.

Alternatively derive bounds from a static GLB mesh node:

```json
{
  "static_colliders": [
    {"shape": "box", "model_id": "bank", "node": "Bank"},
    {"shape": "sphere", "model_id": "rock", "node": "Rock", "padding_m": 0}
  ]
}
```

Both `model_id` and `node` are required together. Model ID means `models[].id`,
not the filename; main renderAsset has ID `animated_scene`. The renderer includes
node/model transforms and all primitive bounds. Box proxies use world-axis-
aligned bounds, and spheres use the largest half-extent as radius. Manual size/
center fields are ignored for node-derived proxies. Thin mesh bounds receive a
minimum 0.001 m half-extent. Use padding for a deliberately thicker obstacle.

Node-derived colliders require a static GLB, unskinned mesh and no morph targets.
A dynamic rigid-body node cannot also be static. Hidden nodes and models outside
their visibility window do not collide. Missing/ambiguous references produce an
error. Use manual proxies when terrain shares an animated GLB.

## Long wood

Example entry in `physics.rigid_bodies`:

```json
{
  "node": "BankWood",
  "radius": 0.4,
  "floor_y": -3,
  "restitution": 0.05,
  "friction": 0.4,
  "collision": {
    "shape": "capsule",
    "radius_m": 0.18,
    "half_length_m": 0.65,
    "axis": [1,0,0]
  },
  "buoyancy": {"enabled": true, "density_kg_m3": 450, "linear_drag": 1.5, "drag_coefficient": 0.8}
}
```

The capsule segment extends half_length_m in both local-axis directions from
the body origin; hemispheres add the radius at each end. Total length is
2 * (half_length_m + radius_m). The axis follows physical rotation. Dimensions
are world meters, independent of GLB scale: size the proxy after model scaling.
Capsule radius is 0.001–10000 m and half length is greater than 0 up to 10000 m.
Without a collision block, the old body radius supplies a sphere. Explicit
spheres use `shape: sphere`, radius_m and zero half length. Floor support uses
the oriented collision proxy; the old spherical buoyant volume remains separate.

Normal impulses use the lower body/obstacle restitution, with low-speed bounce
suppressed. Friction combines coefficients geometrically and is Coulomb-limited.
Off-center hits can turn the wood. Obstacles remain immovable.

## Phone test

```bash
python tests/generate_static_collision_test.py /storage/emulated/0/CodedShorts3D/projects/Prism_Bank_Rock_Collision_Test --fps 120
```

Open the folder with the updated APK; select Natural / Natural Pro. It is a
16-second fixed-camera scene with a +X current and rounded wooden logs matching
their capsule proxies. Orange meets the bank and stops/settles. Green meets an
offset rock, turns/deflects and may stay pressed against it. Blue has a clear path
and keeps drifting. `--suite` includes manual-proxy and collision-disabled
controls with identical visible obstacles and water settings.

Old projects need explicit collider definitions: every imported mesh is not
automatically an obstacle. The supplied test uses GLB-node-derived colliders.

## Limits and checks

This is static bank/rock collision, not the entire collision roadmap. Dynamic
body–body, triangle-mesh collision, bending and breaking are not included. AABBs
around rotated banks and spheres around irregular rocks are approximations.
Use a few well-fitted proxies around the action for phone performance.

Translation uses continuous conservative advancement. Rotation is integrated
and separated at fixed ticks; extreme angular speeds/thin rotating shapes need
a future rotational sweep. Swept-AABB culling skips distant obstacles. Bounded
contact iterations discard unresolved remaining translation rather than moving
through a corner. Contact skin is approximately 0.001 m. Use meter-scale scenes
near the origin for numerical precision.

Tests cover capsule tips, bank/rock sweeps, high-speed thin walls, initial overlap,
friction/energy loss, sliding, angular response, replay and 24/30/60/120 FPS.
Native GLES controls exercise manual/node proxies and collision-disabled motion.
These are correctness checks; phone rendering and performance remain separate.

See [motion-driven water effects](rigid_water_effects.md) for wakes and wet-contact
spray, including the fast purple-log phone comparison.
