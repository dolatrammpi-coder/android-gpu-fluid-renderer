# GPU Scene & Water Renderer

Native Android OpenGL ES 3.2 renderer for **animated GLB scenes, optional GPU water, and hardware H.264 MP4 export**. Final frames are rendered on the Android device. The runtime uses tinygltf, GLM, GLES compute shaders, EGL and MediaCodec.

The current Prism feature branch ships **2.21.0** with a separate
`com.shivakashyap.prismrender` application package. The current editor workflow
is in [scene_editor.md](docs/scene_editor.md). Timeline now authors whole-model
position/rotation/scale keys with Smooth/Linear/Cut/custom Bezier easing, independent
copy tracks and shared Undo/Redo/Save Copy. Per-model embedded clip selection,
speed/loop, trim and saved pause/resume are also available. Existing editor layout
is retained. The Lighting tab adds scene-wide sun/exposure, point/spot lights
and shadow enable/softness/bias controls with live preview and shared history
([lighting guide](docs/lighting_editor.md)). Timeline also supports per-model clip sequences with incoming pose
crossfades, per-segment timing and shared edit history. The VFX tab creates and edits
smoke/fire/dust/sparks/embers/pollen emitters with preview/play, Duplicate/Remove,
authored restore and shared Undo/Redo/Save Copy ([VFX guide](docs/vfx_editor.md)).
VFX also supports model/mesh links with local offsets/rotation and project-time
color/size/velocity/intensity keys ([animation/link guide](docs/vfx_motion.md)).

[Studio tools](docs/studio_tools.md) cover material factors and clipboard,
joint poses and IK, animated linked lamps and HDR environments, world trails,
particle lifetime curves and rigid triangle collisions. The same working layer
is available to the editor, preview, MP4 export and Prism Control.

Version **1.1.0** adds scene animation to the existing Real Water app. Previously the loader drew meshes without evaluating glTF nodes, animation or authored cameras. This made full engineering animations incompatible even when individual water scenes worked.

Prism Control API + MCP provides opt-in token-free Termux control on
`127.0.0.1:8085`: read scene, validated batch edits, playback and shared history.
See [control API and Termux commands](docs/control_api.md). Preview PNG capture
is available through the phone, Termux and MCP image content
([screenshot guide](docs/preview_png.md)).

## Install and render

1. Download the `AndroidGPUFluidRenderer-debug-apk` artifact from a successful **Build Android GPU Fluid Renderer APK** Actions run. Extract and install `app-debug.apk`.
2. Open **GPU Scene & Water Renderer** and import a project ZIP.
3. Preview, choose resolution/FPS/fluid quality, choose an output MP4 location and render. Start with 720×1280, 30 FPS and MEDIUM for Borewell.
4. Keep the app in the foreground. Pause retains the active GPU simulation state; resume continues that export.

The review APK uses `com.fluidrenderer.app.unified`, so it can install alongside an older debug APK with a different signing key without deleting existing projects. Production updates should use the production installation's persistent signing key.

An interrupted or closed render restarts at frame zero. Progress checkpoints are diagnostic metadata, not serialized GPU/encoder state. MP4 completion is reported only after the encoder drains and the muxer finishes.

## Package compatibility

| Package | Behavior |
| --- | --- |
| Real Water `manifest.json`, `scene.json`, `timeline.json`, `fluid/*.json` | Preserves custom water/compute shaders, model transforms and JSON camera/emitter timing. |
| GPU Project Renderer `project.json` with `renderAsset` | Loads animated GLB/glTF, embedded camera and environment; fluid is disabled. |
| `project.json` with `water.enabled: true` | Renders animation and GPU water in the same scene and camera. |

ZIPs may have one enclosing folder. Extraction streams to staging and validates paths, required files and limits before replacing the active project. The new PBR shader pair is installed separately; project water and compute overrides remain intact.

### Scene-only project

```json
{
  "version": 1,
  "renderAsset": "assets/scene.glb",
  "output": {"width": 720, "fps": 30, "seconds": 60, "profile": 1},
  "environment": {"ibl": "env/ibl.ktx", "sky": "env/sky.ktx"}
}
```

Optional `output.height` defaults to portrait 9:16. Embedded camera selection defaults to true. `animation_index` defaults to 0; `loop_animation` defaults to false, holding the last pose after the animation ends. Set `use_embedded_camera: false` to use a JSON camera timeline instead. Export duration is independent of selected FPS: 60 seconds produces 1800 frames at 30 FPS or 1440 at 24 FPS.

### Add GPU water

Add this block to `project.json` and include the existing fluid configuration files:

```json
"water": {
  "enabled": true,
  "start_seconds": 42,
  "end_seconds": 60,
  "time_offset_seconds": 42,
  "config_dir": "fluid",
  "timeline": "water_timeline.json",
  "disable_baked_nodes": ["Baked outlet jet", "Baked splash"],
  "terrain_nodes": ["Soil"],
  "wet_mud_albedo": "textures/wet_mud.jpg"
}
```

`fluid/emitter.json`, `simulation.json`, `collision.json`, `water_material.json` and `wetness.json` retain the existing schema. `water.files` can override conventional paths. GLB animation uses absolute scene time; emitter keys and water shaders use `scene time - time_offset_seconds`. A V7 jet beginning at local second 1 begins at scene second 43 in this example. Start/end gate emission; existing particles can continue moving afterward.

`disable_baked_nodes` matches exact node names, all matching instances and descendants. It replaces baked water without drawing two jets. `terrain_nodes` marks selected meshes for dynamic wetness. Coordinates must agree: metres, right-handed, Y up, heightmap V increasing with world Z. The app cannot infer arbitrary outlet and collision geometry.

`tools/prepare_borewell_water.py` combines the extracted **Borewell_Realistic_60s_Corrected_V2** and **Realistic_Water_Test_5s_V7** packages. It preserves GLB bytes/camera, disables 174 baked exterior-water instances, starts V7 discharge at 43 seconds, and flips that package's collision heightfield to match the corrected ground. Private input models/textures are not committed here. Internal explanatory water remains authored GLB animation.

## Scene features

- Active scene traversal, parent transforms, matrix/TRS nodes, mesh instancing and external model transforms.
- STEP, LINEAR and CUBICSPLINE animation, quaternion interpolation, morph weights and GPU morph/skin deformation.
- Animated perspective/orthographic cameras and JSON camera fallback.
- Strided/sparse accessors, normalized attributes, byte/short/int indices, vertex color and alpha.
- PBR base color, normal, metallic/roughness, occlusion and emissive inputs; UV0/UV1 and `KHR_texture_transform`.
- OPAQUE, MASK and depth-sorted BLEND materials, double-sided surfaces and transformed normals.
- HDR equirectangular environments and supported uncompressed KTX1 cubemaps, including the existing Borewell packed HDR header convention. Prefiltered IBL mip levels are retained.

This GLES PBR renderer is not pixel-identical Filament. Unsupported required glTF extensions, unsupported compressed data, invalid resources and higher material UV sets produce errors. Blender-only procedural shaders and arbitrary fluid/cloth caches need a supported exported representation. Intersecting transparent glass and screen-space water retain screen-space compositing limitations.

## Real-Time Shadows, Atmosphere & Physics

The renderer includes built-in real-time shadows, outdoor atmosphere, and deterministic scene physics that work automatically with sensible defaults and can be customized per project in `project.json`, `manifest.json`, `scene.json`, or `timeline.json`.

### Automatic defaults (zero config required)

- **2048×2048 PCF Soft Shadows:** Directional sun shadows (following `environment.sun_direction`) automatically cover static, skinned, and morph-target opaque meshes.
- **Auto Foliage Wind Sway:** Any glTF node whose name contains `grass`, `fern`, `bush`, `leaf`, `leaves`, `foliage`, `canopy`, `plant`, `shrub`, `vine`, `flower`, `weed`, or `twig` automatically sways in the wind in both the main and shadow passes.
- **Atmospheric Jungle & Golden-Hour Polish:** Subtle height-aware exponential fog, animated canopy dapple lighting, 12-tap screen-space volumetric god rays, warm filmic color grading, and 42 floating ambient sunlit pollen motes are enabled by default.

### `environment` atmosphere keys

| Key | Default | Description |
| --- | --- | --- |
| `fog_density` | `0.018` | Exponential distance fog thickness (`0.010`–`0.012` for crisp contrast; `0.0` disables). |
| `fog_color` | `[0.62, 0.72, 0.58]` | Linear-converted RGB fog color (`0.0`–`1.0`). |
| `fog_height_falloff` | `0.22` | Higher values keep mist closer to the ground. |
| `canopy_dapple` | `0.22` | Strength of animated leaf-canopy sunlight dapple (`0.0` disables). |
| `god_rays` | `0.22` | Screen-space volumetric sun shaft intensity (`0.40`–`0.50` for stronger beams; `0.0` disables). |
| `warmth` | `0.14` | Golden-hour highlight warmth and shadow separation (`0.0` disables). |

### `physics` block keys

- **Wind & Ambient Pollen:** `wind_strength` (`0.045`), `wind_speed` (`1.6`), `wind_direction` (`[0.85, 0.0, 0.52]`), `wind_nodes` (optional array of extra node names), `ambient_pollen` (`42`; set `0` to disable).
- **`spring_bones` (array):** Damped spring secondary motion for hair, cloth hems, veils, or hanging props (`node`, `stiffness`, `damping`, `gravity`, `max_offset`).
- **`rigid_bodies` (array):** Deterministic ballistic drop, spin, floor bounce, and optional container walls (`node`, `detach_at`, `gravity`, `restitution`, `friction`, `floor_y`, `radius`, `initial_velocity`, `angular_velocity`, optional `container_min` / `container_max`).
- **`emitters` (array):** Timed GPU point-sprite VFX bursts with built-in presets for `type`: `"dust"`, `"smoke"`, `"embers"`, `"sparks"`, or `"pollen"` (`position`, `start_time`, `end_time`, `count`, `velocity`, `spread`, `gravity`, `drag`, `floor_y`, `color`, `size`, `lifetime`).

### Example `environment` + `physics` configuration

```json
"environment": {
  "sun_direction": [0.45, 0.78, 0.42],
  "sun_color": [1.0, 0.90, 0.72],
  "sun_intensity": 3.4,
  "exposure": 1.05,
  "fog_density": 0.011,
  "fog_color": [0.60, 0.70, 0.56],
  "fog_height_falloff": 0.24,
  "canopy_dapple": 0.25,
  "god_rays": 0.40,
  "warmth": 0.16
},
"physics": {
  "wind_strength": 0.045,
  "wind_speed": 1.6,
  "wind_direction": [0.85, 0.0, 0.52],
  "wind_nodes": [],
  "ambient_pollen": 42,
  "spring_bones": [
    { "node": "Honeycomb_Big", "stiffness": 18.0, "damping": 4.5, "gravity": 0.35, "max_offset": 0.18 }
  ],
  "rigid_bodies": [
    {
      "node": "Honeycomb_Big",
      "detach_at": 35.0,
      "gravity": -9.81,
      "restitution": 0.32,
      "friction": 0.80,
      "floor_y": 0.0,
      "radius": 0.14,
      "initial_velocity": [0.0, -0.2, 0.0],
      "angular_velocity": [1.5, 0.0, 0.8],
      "container_min": [0.2, 0.05, -0.4],
      "container_max": [0.9, 0.55, 0.4]
    }
  ],
  "emitters": [
    { "type": "smoke", "position": [0.4, 2.2, 0.1], "start_time": 24.5, "end_time": 29.5, "count": 64, "spread": 0.35 },
    { "type": "dust", "position": [0.3, 0.05, 0.0], "start_time": 32.0, "end_time": 32.3, "count": 36 }
  ]
}
```

For clean indoor or studio scenes, set `"fog_density": 0.0`, `"canopy_dapple": 0.0`, `"god_rays": 0.0`, `"wind_strength": 0.0`, and `"ambient_pollen": 0` while keeping real-time shadows enabled.

## Water and export details

Existing compute PBF, depth/thickness filtering, water composition, splash and persistent wetness use the animated scene camera. Plain GLB projects skip fluid programs, buffers and render passes. The V7 384-byte std140 simulation block and shader uniforms remain compatible. The once-per-frame wetness pass now receives the full frame duration instead of one substep.

V7 uses a scene-specific analytic gravity jet plus GPU particles/splash/wetness. It is a visual approximation, not a validated CFD solver or an automatic photorealism guarantee. Quality also depends on assets, lighting, camera and authored settings.

Preview GPU resources are released before export to reduce memory pressure. EGL and MediaCodec run on one dedicated thread. Another Activity/thread cannot replace or destroy an active export. Hardware AVC encoder selection is validated; EOS draining has a timeout and failures reach the UI.

Displayed **Submit sim/render** timings measure CPU command submission, not hardware GPU time. Offline export need not sustain real-time speed. The full Borewell source uses approximately 448 MiB of mipmapped GPU textures plus 40 MiB of geometry/morph data; decoded import images are released after their last upload.

## Build and verification

Android requirements: JDK 17, Gradle 8.7, SDK 35, NDK 26.3.11579264, CMake 3.22.1. Actions builds `main` and `feat/**`, runs regressions and uploads the APK.

```sh
gradle testDebugUnitTest assembleDebug --no-daemon --stacktrace
```

Host tests require g++, Python 3, EGL and GLES development headers/libraries (Ubuntu: `libegl1-mesa-dev libgles2-mesa-dev`):

```sh
bash tests/run_native_tests.sh
```

Tests cover both schemas and invalid inputs; accessor/hierarchy/interpolation behavior; KTX decoding; actual GLES shader compilation and drawing; GPU reset/replay, wetness and delayed emission. Generated fixtures exercise animated cameras, morphs, skinning, color and transparency. JVM tests check import paths, wrapped roots, transactional failure and frame counts. Software Mesa is only a correctness test environment, not a phone performance measurement or a final video renderer.

The actual corrected Borewell GLB was also loaded and rendered at 0, 8, 22, 32, 45 and 58 seconds: 501 nodes, 218 meshes and 512 animation channels. These are representative scene-state checks, not a complete phone/MediaCodec run.

## Dependencies and notices

The repository retains its vendored tinygltf, stb and GLM and existing GLES compute water implementation. Notices are in `THIRD_PARTY_LICENSES/`.

## Rigid-body water physics update

See [water-body setup and the float/sink/drag phone test](docs/water_body_physics.md)
for the per-asset physics clock fix, opt-in buoyancy and water resistance.

Floating bodies also support [wave-driven bobbing and tilt](docs/wave_float_response.md),
with matching CPU/GPU wave kernels and fixed-step FPS regression tests.

[Uniform water current](docs/water_current.md) now drives shader advection and
water-relative rigid-body drag from a shared direction/speed setting.

[Static bank/rock collision](docs/static_collision.md) adds swept sphere/capsule
contacts, friction/rotation and manual or GLB-node-derived obstacle proxies.

[Prism 1.3.0 water and floating bodies](docs/rigid_water_effects.md) adds reflected
contact waves at box walls, round rocks and fitted banks in Natural and Natural
Pro. The existing Wood Wake Splash project works unchanged. Look for split
wakes, irregular current-driven foam, wet wood and a waterline on GLB collider
nodes. Returning disturbances feed back into buoyancy, tilt and bounded
horizontal pressure on a shared 120 Hz clock.


[Water surface geometry and the isolated return test](docs/water_surface_geometry.md)
adds vertical surface displacement in Prism 1.4.0. Generate the direct phone
project with tests/generate_reflected_wave_test.py and compare the full-width
wall, open proxy, receiver response and flat geometry controls.


[Wall optics and directional ripple response](docs/water_optics_and_ripple_response.md)
describes Prism 1.5.0. Depth-validated reflection and refraction reduce wall-edge
artifacts. Floating bodies sample wave velocity and a two-axis footprint for
incoming and reflected ripples.


[Basic model editor](docs/scene_editor.md) is available in Prism 1.6.0. Select
imported models, apply numeric transforms, hide/show, duplicate, undo/redo and
save a complete new project folder. Source assets remain intact.


[Fixed camera editing](docs/scene_editor.md#fixed-camera-controls-in-prism-170)
is available in Prism 1.7.0. Scene Editor → Camera sets world position, look-at
target and perspective/orthographic framing for the whole video. Restore authored
camera recovers the original camera. Camera/model edits share Undo/Redo and Save
Copy. Later releases add gesture navigation, tracking and keyframes; see the
current editor guide above.


Prism 1.8.0 adds fixed-camera Orbit, Pan and Zoom step buttons in Scene Editor.
Apply a fixed camera first. Navigation uses the entered fields and supports
Undo/Redo. See [camera navigation](docs/scene_editor.md#camera-navigation-in-prism-180)
for the original step controls; the current editor also supports gestures and
model/camera keyframe editing.


Prism 1.8.1 adds Hindi editor help, persistent XYZ field labels and clearer
camera/session confirmation messages. Use **कैसे इस्तेमाल करें? / Help** in
Scene Editor for examples and explanations of the active tab.


Prism 1.9.0 adds drag bars to model transform and camera numeric fields. Drag to
change a draft value, then Apply to save and refresh preview. Bars recenter on
release; direct typing is retained. See [drag value bars](docs/scene_editor.md#drag-value-bars-in-prism-190).


Prism 2.0.0 integrates preview-camera capture, bounds picking/static mesh-node
editing, world-axis transform handles with rotation rings, live drafts, camera
keys/tracking and basic model/VFX timeline tracks. All share history and Save
Copy. Read the [current scene editor guide](docs/scene_editor.md), including its
physics-draft, skinned-mesh, picking and device-validation limits.

Prism 2.1.0 adds camera-tab preview gestures, transform-handle snap presets,
an undoable reset transform and Smooth/Linear/Cut camera-key interpolation.
Gestures remain live drafts until Apply fixed camera or Add/Update key.


Fullscreen preview hides app controls while MCP edits continue. Use the app button,
Back to exit, or preview.fullscreen through the control API.

[Realistic motion controls and true 1080p GPU PNG](docs/realistic_motion.md)
add joint constraints, pole targets, authored foot contacts and rotation delay.
