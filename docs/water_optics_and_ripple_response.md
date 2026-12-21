# Prism 1.5.0 water optics and directional ripple response

## Wall reflection and refraction

Natural water now uses much smaller procedural micro normals in calm scenes.
The complete resolved wave slope and authored swell remain in the shading.
The former strong micro normals could split the wall reflection into moving
bright patches even before the test source touched the water.

Natural Pro reflection tracing now requires a front-to-back depth crossing.
It rejects rays that start inside an opaque surface, refines accepted crossings
with six bisections, rejects sky-depth and offscreen hits, and fades uncertain
hits into the HDRI. Refraction checks opaque depth against the water plane at
the candidate pixel. Offsets shorten before a foreground wall instead of
switching abruptly to the original pixel.

These reflections use the opaque screen image. Occluded objects, objects behind
the camera and geometry outside the image still fall back to the environment.
The change does not provide an offscreen planar reflection render.

## Waves acting on floating objects

The 120 Hz wave field now integrates horizontal parcel velocity from its height
gradient as well as vertical motion. The existing steady current transports the
field. All velocity components are sampled smoothly, and the orbital component
is bounded. Closed faces block normal parcel motion.

Buoyant objects sample the centre, two longitudinal points and two transverse
points. Wet probe pairs fit the local surface slope, including waves arriving
across the log. Averaged height and velocity drive buoyancy and drag. The slope
drives pitch, roll and the existing bounded horizontal pressure response.
Small wavelengths are averaged over the footprint, so a small ripple has a
small response instead of an artificial amplified jump.

The same resolved field contains incoming, overlapping and reflected waves.
Its gradient and velocity carry their direction. The response is independent
of where a wave was emitted. This remains a linear height-field approximation
with a spherical displaced-volume proxy. It does not solve exact rigid-body
displacement of fluid or breaking-wave hydrodynamics.

Inside the existing enabled buoyancy block, wave_follow enables incoming-wave
response. surface_effects controls outgoing wakes and splashes. The existing
Closed project has wave following enabled and outgoing effects disabled on
the receiver to isolate the single incoming pulse. Fixed scenery and bodies
with buoyancy disabled retain their existing behaviour.

## Testing on the phone

Install the updated Prism APK and reopen Prism_Wave_Return_Closed in Natural
Pro. Keep its project files unchanged. Watch the quiet wall before 0.7 seconds,
the single entry near 0.9 seconds, the first passage and the later return.
Natural mode also receives the safer refraction and the same physical response.

The native test suite exercises the actual GLSL optics functions against known
depth planes in perspective and orthographic projections. It checks valid hits,
self-hit rejection, screen exits, sky rejection and foreground-safe refraction.
A separate regression measures heave, tilt and horizontal motion for pulses
from eight directions. A closed/open wall comparison measures the later
reflected-only contribution. Clock, replay, model-order and 24/30/60/120/240 FPS
checks remain in place. A fixed calm-wall image region checks temporal stability.
