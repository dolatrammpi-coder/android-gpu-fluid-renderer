# Prism upgrade progress

## Current release

Prism 2.21.0, versionCode 38 adds explicit full-resolution 1080p GPU capture,
joint limits, two-parent pole targets, authored plant intervals with fades,
pose/IK blending, smooth pose keys and sampled secondary rotation delay.

The shared pose renderer and version-1 edit layer support preview, manual
export, history, copies and MCP. See [motion and capture usage](realistic_motion.md).
Foot contacts require authored targets and times. Secondary delay is a clip
rotation effect. Automatic terrain/gait handling, cloth simulation and arbitrary
per-bone clip mixing remain outside this release.

Validation covers production Kotlin compilation, host native syntax checks,
JNI syntax with Android host stubs, Python syntax and diff review. Tests were
not executed. APK/NDK build and device PNG/motion/export checks remain pending.

## Previous release, 2.20.1

Prism 2.20.1, versionCode 37 adds app fullscreen GPU preview and the independent
MCP preview.fullscreen command. The renderer stays in the same view hierarchy
while controls hide, preserving the editing session. Back or the overlay button
returns to the previous controls. Scene aspect ratio is preserved. scene.get
reports fullscreen and preview dimensions. Changing display size rebuilds the
preview targets through the existing surface-size callback.

Validation covers production Kotlin compilation and diff review. No automated
tests or MP4 render were run. Installation and fullscreen device checks remain
pending. The phone's previous 2.20.0 rig checks verified 25 joints, rotation,
IK, pose interpolation and shared Undo/Redo.

## Previous release, 2.20.0

Prism 2.20.0, versionCode 36 builds on 9b530e42a2a11b26193491b52843bde3b1109c19.
[Studio tools and control examples](studio_tools.md) describe the five selected upgrades.

- Materials and Bones tabs edit glTF factors, copy values, apply joint offsets,
  solve bounded CCD IK and key pose tracks over existing clips. Model copies
  keep independent material and pose rows.
- Sun/exposure and local light animation, model/mesh attachments, projected
  lamp handles, project HDR/KTX selection and adjustable, texel-aligned
  directional shadow coverage with joint-aware bounds.
- Attached emitters can leave world trails using 120 Hz birth frames. Life
  curves, rigid mesh first-contact response and animated smoke/fire sprites
  use the shared renderer. Added catalog fields and validated MCP patch paths.
- Scope limits include no joint limits or foot locking, no local shadow maps,
  no deforming-mesh collision or volumetric smoke. PNG capture resolution
  is unchanged. Existing scene packages need no migration.
- Compilation checks cover production Kotlin, host C++ syntax and the Mesa
  particle shader pair. New JVM regression cases cover layer history, copy
  bindings, malformed rows and emitter persistence. No tests or device renders
  were run locally. Android build, phone UI, GPU and MP4 checks are pending.

## Previous release, 2.19.2

Prism 2.19.2, versionCode 35 fixes the three stale JVM assertions blocking the
2.19.1 build, starting from 33da4ec7ea4bebbabe167ed63a362dca9cc03d24.

GitHub run 51043172950 completed native validation, Android Kotlin compilation
and both ABI native build steps. The failure was :app:testDebugUnitTest: 75 tests
completed, three failed at EditorSpatialTest.kt:151 and TransformClipboardTest.kt
lines 28/84. Those tests still expected scene_edits.json to be absent after
session creation, although 2.19.1 intentionally persists linked-physics defaults.

The spatial-draft, clipboard-copy and empty-clipboard/no-op assertions now verify
that the initial persisted document remains unchanged. Existing state/history,
clipboard isolation and redo assertions remain; spatial draft additionally
checks that no Undo entry is created. Test discovery/execution in CI is retained.
No runtime physics or screenshot behavior is changed by this correction.

Validation: Kotlin unit-test sources compiled without executing tests; diff
review and repository-wide search for remaining obsolete missing-sidecar
assertions. Per the previous instruction, no tests or rendered frames were run
locally. The failed CI results above are existing evidence, not results for this
release. New CI build and phone physics/PNG checks remain pending.

## Previous release, 2.19.1

Prism 2.19.1, versionCode 34 fixes linked-physics initial state and adds preview
PNG screenshots, starting from 759518b7e06be0459b747c40c08b5b950c7c47d3 (2.19.0).

- Root cause: new editor defaults held physics_linked=true only in memory,
  while native preview read no sidecar and used false. New working layers now
  persist immediately; opening editor reloads native state and clears stale
  snapshots. Existing saved/legacy false modes are retained, not migrated.
- Revision-tagged snapshots and API consistency/current flags distinguish
  pending/old/draft frames from current saved physics. Native catalog values
  remain actual rendered values; mismatches are not hidden by rewriting flags.
- Save preview PNG button, preview.screenshot HTTP/MCP tool and Termux screenshot
  helper capture the final GPU frame with exact time/frame/snapshot metadata.
  GLES readback runs after rendering; RGBA row flip/ARGB conversion, bounded
  resize and PNG compression run off the UI/GL threads. MCP emits image content.
- Playback pauses, drafts must be applied/cancelled, capture is single-flight,
  foreground/ready only, and errors/timeouts/lifecycle changes report failures.
  Phone saving uses Android's document picker; CLI refuses file overwrite.
  Default output fits 1024x1024; bounds <=2048, source <=4MP, PNG <=8MiB.

Existing draft/restore test assertions now compare the persisted baseline; tests
were not executed.

Validation: Android Kotlin compilation, Python syntax and diff checks. No tests,
live edits/captures or rendered-frame checks were run as requested. Phone
physics/reload and screenshot appearance/frame/SAF/MCP image checks remain
pending. This is not an APK/NDK link. See preview_png.md for full semantics.

## Previous release, 2.19.0

Prism 2.19.0, versionCode 33 adds Prism Control API + MCP on 127.0.0.1:8085,
starting from 77bd07c7614fae4a3c333a73d71278ccc85ae2cf (2.18.0).

- Explicit server On/Off, no token/login/pairing, IPv4 loopback only. Termux
  HTTP commands and stateless MCP initialize/ping/tools discovery/call share a
  serialized control dispatcher and in-memory outcome log. Destroy closes it.
- Read saved layer, project, source config subset, evaluated catalog, effective
  lighting/VFX and renderer status. Batch add/replace/remove JSON Pointer edits
  target existing camera/model/node/light/VFX/track/physics-link schemas.
- Revision checks prevent stale writes. Kotlin and native configuration
  validation precede one saved Undo step; dry-run validation changes nothing.
  UI drafts/import/export block conflicting commands. GPU reload remains async.
- Select, seek/play/pause, Undo/Redo and interactive Android Save Copy included.
  Termux Python standard-library client includes stable-ID object transforms,
  fixed camera, set/patch/dry-run and command forwarding. Full curl/MCP examples
  and scope/lifecycle details are in control_api.md.
- Android INTERNET permission is added for local sockets. No LAN/public binding,
  arbitrary filesystem/shell API, unattended export or source-file editing.
  Background GPU preview is released as before; resume for current rendering.

Validation: Android Kotlin, native helper/config syntax, Python syntax and diff
checks. Per request, no tests, live HTTP/MCP calls or rendered frames were run.
This is not APK/NDK linking or MCP interoperability certification. Device
Termux/port/lifecycle, real clients, history/Save Copy and preview remain pending.

## Previous release, 2.18.0

Prism 2.18.0, versionCode 32 adds VFX Animation & Model Linking, starting
from 4c7bb163141c7aea78b89a92976f9199c4ee2ba3 (2.17.0).

- VFX links a saved or draft emitter to the current Objects model/mesh using
  stable model identity and node index/name. Local offset and Euler rotation
  set origin/direction. Mesh attachment uses evaluated node matrices including
  animation, model tracks and physics; model mode uses the model root transform.
- The attached particle system follows the current frame as a whole, including
  existing particles. World Position is ignored while linked; Detach returns to
  world Position fields. Gravity/floor remain world-space and sprite size stays
  in world units. Hidden/unloaded or changed node identities suppress the system.
  This is local-system following, not detached world-space exhaust trails.
- Project-time keys in VFX add/update, list/read, delete and clear color RGBA,
  size, initial velocity and emission intensity. Interpolation is linear with
  endpoint hold; 128 keys/emitter. Color/size evaluate at current time, initial
  velocity/intensity at birth. Intensity 0–1 deterministically thins the total
  particle budget without changing other particle seeds or lifetimes.
- Preview/Play, Apply, shared Undo/Redo/Discard, Duplicate and Save Copy preserve
  attachment and animation. Timing-only restore preserves both. Full authored
  restore removes both. Removing a linked model copy is blocked until its VFX
  is detached, preventing dangling references. Model copies do not implicitly
  duplicate scene-wide emitters. No source GLB is changed.

Validation uses Android Kotlin compilation, host C++ syntax compilation and
`git diff --check`. No tests or rendered-frame checks were run, as requested.
This is not an APK/NDK link. Phone animation/link UI, appearance, saved history,
copy/reimport and MP4 export remain pending. See vfx_motion.md for semantics.

## Previous release, 2.17.0

Prism 2.17.0, versionCode 31 adds the VFX Emitter Editor bundle, starting
from 73fe29956d3305f33a0e0ab8143073d421ec4610 (2.16.0).

- The VFX tab creates Smoke/Dust/Sparks/Embers/Pollen preset drafts and edits
  saved emitters: name, enable, world position, straight emitter velocity,
  particle velocity, linear RGBA, total Count, Spread, Size, Lifetime, gravity,
  drag, horizontal floor and emission Start/End. Selected mesh centre can fill
  Position once. Ambient forest pollen has independent Apply/Restore controls.
- Preview here and optional 250 ms auto-preview use an unsaved effective layer.
  Play/Pause VFX preview advances that draft without the normal transport's
  draft cancellation. Invalid input keeps the last valid preview. Apply saves
  one Undo step, including changed ambient count. Cancel, tab changes, Undo of
  a draft and panel detachment cancel scheduled callbacks. Save Copy requires
  applied/cancelled drafts. Physics follows its normal replay path for VFX.
- Duplicate/Remove operate on saved emitters. Source removal keeps a reversible
  tombstone and original vector slot; copies have stable IDs/particle seeds.
  Unrelated add/remove operations preserve retained particle trajectories.
  Restore selected authored emitter restores full source settings; Restore ALL
  authored VFX also removes created emitters/legacy timing and restores ambient.
- Timeline now resolves source/created emitters by key, including after removal.
  Timing/enable edits preserve the remaining settings. Source timing-only
  restore uses authored timing/enable while keeping other VFX overrides; created
  emitters explicitly have no authored timing. Zero Count preserves Enable.
- Optional version-1 `vfx` metadata persists through Undo/Redo, Discard and Save
  Copy/reimport. Legacy `effects` overrides remain compatible, including their
  configured particle budget when muted. Source parser defaults and original
  slot seeds remain; positive sub-50 ms windows now use their actual span.
  Editor bounds reject malformed/new out-of-range overrides without rewriting
  untouched source values. UI catalogs the first 768 source rows plus copies;
  source effects beyond that budget still render. Sidecar entry limit is 256.

Validation: Android Kotlin compilation, host C++ syntax compilation for the
renderer/configuration and `git diff --check` pass. Per the explicit instruction,
no tests or rendered-frame checks were run. This is not an Android APK/NDK link.
Phone UI/preview playback and cancellation, VFX appearance, history/save/reimport
and export remain pending. Earlier test passes do not validate this release.

These are deterministic point particles, with a total emission budget and
lifetime tail, not volumetric fire/smoke. Arbitrary VFX curves, model attachments,
mesh collisions and particle lighting are outside this bundle. Emitters remain
scene-wide and independent of model copy/removal; source files are unchanged.
No new user scene, GLB, ZIP or phone test folder is delivered.
See [vfx_editor.md](vfx_editor.md) for exact controls, bounds and schema.

## Previous release, 2.16.0

Prism 2.16.0, versionCode 30 adds the Lighting & Shadows Editor bundle, starting
from 80e96a3593e7a3461a38c5be9cefe6f61ab55a52 (2.15.0).

- A horizontally reachable Lighting tab edits sun direction/linear RGB/intensity,
  global exposure and up to four world-space point/spot lights (add/remove,
  position/color/power/range, spot direction/cone). Daylight/Warm sunset fill
  sun fields. Existing model/camera/timeline workflows remain.
- Sun shadow enable skips the GLB map/receiving path when off. Softness controls
  the fixed 3x3 PCF footprint (0 is a hard sample); normalized depth minimum/
  slope bias replaces hardcoded constants with identical defaults. Shadow-map
  validity prevents stale maps when no valid shadow pass ran. Map size remains
  2048, fixed caster offset remains, and no local-light shadow maps are added.
- Valid form edits optionally auto-preview after 250 ms through a pure live
  lighting layer; invalid forms retain the last valid GPU state. Apply is one
  saved Undo step; Restore authored removes only lighting overrides. Cancel,
  tab changes, Undo-before-Apply and detached panels cancel pending callbacks.
- Full source/current lighting snapshots and GPU uniform/map support reach the
  panel. Custom shader/missing shadow target warnings avoid assuming controls
  affect shaders that ignore them. Source environment shadow fields are now
  parsed with defaults/ranges; the version-1 optional lighting sidecar object
  preserves all settings through Undo/Redo, Discard and Save Copy/reimport.
- Source assets, HDRI/IBL/sky paths, fog, physics and animation tracks are not
  rewritten. Global scene lighting is independent of per-model copying/removal.
  Preview/export consume the same effective configuration.

Validation: Android Kotlin compilation, host C++ syntax and bundled PBR GLSL
compilation/link on Mesa pass, alongside `git diff --check`. No frames were
drawn by the shader compilation check. Per the explicit instruction, no tests
or rendered-frame checks were run. This is not an Android NDK/APK link. Phone UI, auto-preview cancellation,
shadow appearance, local lights, custom shaders, history/save and export remain
pending. Earlier native test passes do not validate this release.

This is a project-wide lighting editor; light animation/gizmos/object linking,
HDRI file swapping, area-light tracing, cascaded shadows and separate local-light
shadow maps are outside scope. See lighting_editor.md for exact semantics,
bounds, source/sidecar schema and migration notes. No new user scene, GLB, ZIP
or phone test folder is delivered.

## Previous release, 2.15.0

Prism 2.15.0, versionCode 29 adds clip sequencing and incoming crossfades,
starting from 66111f541e1ec1aa407b3e780d07db83ae03ca18 (2.14.0).

- Timeline adds sequence segment Add/Update/Delete, Read/Go, Append, bounded
  Move/Copy, sequence Enable/Mute/Remove, per-segment clip, source trim,
  speed/loop, project start/end and incoming fade duration. Non-overlapping
  segments are ordered by start; first fade is zero. Deleting the first resets
  its successor's fade to zero atomically. Gaps/end hold the prior end pose.
- During the incoming fade the previous segment's frozen end pose blends into
  the new advancing clip using smoothstep. Local translation/scale/morph weights
  blend linearly; rotation uses normalized shortest-path quaternion slerp.
  Hierarchy/skin world matrices rebuild after blending. Zero fade is a cut.
- Enabled sequences take priority over saved single-clip settings. Mute/Remove
  returns single-clip playback; editing single-clip settings is blocked while
  sequencing is active. Root movement keys remain independent. Preview/export,
  editor nodes, collider baselines and physics release use the shared sampler.
- Version-1 `clip_sequences` metadata uses stable model/copy and segment IDs.
  Undo/Redo, session Discard, Save Copy/reimport and deep-copy duplication retain
  sequences. Removing a model copy cleans only its sequence in the same edit.
- Validation bounds identity/timing/TRS compatibility, trim to actual duration,
  128 sequences, 32 segments/model and 2048 total segments. Only referenced
  clips are decoded into per-asset sequence caches (at most 32 distinct clips
  per loaded sequenced model). Animated-GLB collider/shoreline restrictions
  consider all cached sequence clips, including a static first clip.

Validation: Android Kotlin compilation, host C++ syntax checks for renderer/
configuration and `git diff --check` pass. This is not an Android NDK/APK link.
Feature tests/runtime/render checks were not run under the standing no-tests
instruction. Previous native test results do not
validate this release. Phone sequence playback, bone/morph crossfades, cache
memory, history/copy, physics handoff and final export require review.

Crossfade is a pose blend from a held outgoing end into an advancing incoming
clip, not overlapping live-clip playback, locomotion phase sync, foot locking,
root-motion extraction, retargeting, additive layers or bone masks. Clips must
already exist in the same GLB/rig. Released rigid bodies follow simulation.
The existing editor layout is retained. No new user scene, GLB, ZIP or phone
folder is delivered.

## Previous release, 2.14.0

Prism 2.14.0, versionCode 28 adds per-model embedded animation clip controls,
starting from e2556719f0e90ac235cc467aad4094ba1b4bc531 (2.13.0).

- Timeline discovers clip names/indices/durations for loaded models and adds
  clip selection, speed 0.01-100, loop, source-clip trim, project start time,
  saved Pause/Resume and Restore authored clip settings. Global preview
  transport remains independent. Apply resets phase; Pause freezes the sampled
  phase, Resume reanchors it at current project time.
- Optional `animation_clips` version-1 sidecar overrides use exact stable
  source/copy identities. Duplicate deep-copies settings; removing a copy
  cleans only its override in the same history transaction. Undo/Redo, Discard,
  Save Copy and reimport preserve all settings alongside root movement keys.
- Runtime selects a clip per asset and uses one source-time mapper for preview,
  export, edited-node sampling, baseline collider dimensions and exact physics
  release. Imported root TRS keys still evaluate in absolute project time.
  Rigid-body simulation takes over at detach as before; opt-in water behaviour
  and physics material settings remain authored.
- Unmodified models retain global animation_index/loop_animation and existing
  animation-start semantics. Explicit overrides validate clip indices, trim
  against actual selected duration and playback fields; missing clips fail
  explicitly. Catalogs expose up to 256 clips per model; stable identity guards
  prevent an old snapshot assigning another copy's clip list after removal.

Validation: Android Kotlin compilation, host C++ syntax checks for renderer/
configuration and `git diff --check` pass. This is not an Android NDK/APK link.
No tests or rendered/runtime checks were run for this feature upgrade under
the standing user instruction. The 2.12.1 native
suite pass predates these changes. Phone clip selection, skin/morph motion,
trim/loop/pause, saved-copy round trips, physics handoff and export need review.

The app controls animations already embedded in GLB/glTF; it does not generate
Walk/Run/Idle, retarget rigs, blend/crossfade clips, edit bones or add IK. One
active clip is selected per model. Trim durations/start/playhead are bounded to
7200 seconds; positive speed only. Non-loop clips hold their final pose; loop
wraps within trim and before-start samples hold the initial trimmed phase.
Clip Pause is a saved freeze across the project; it is not an event track of
multiple play/pause intervals. The existing editor layout is retained. No new
user project, GLB, ZIP or phone test folder is delivered.

## Previous release, 2.13.0

Prism 2.13.0, versionCode 27 adds whole-model transform animation authoring,
starting from 2515419c701592ffba497d9930ecce100cd20e38 (2.12.1).

- Timeline adds position/rotation/scale key fields, saved-offset capture,
  Add/Update/Delete, key navigation, collision-safe Move/Copy, track Enable/Mute
  and Remove. Keys use stable exact source/copy identities. Model duplication
  deep-copies its track; removing a copy cleans its track atomically.
- Smooth, Linear, Cut and bounded custom cubic Bezier interpolation apply INTO
  the destination key. A normalized time/progress curve shows the chosen easing
  and Bezier handles; X1/Y1/X2/Y2 are editable numbers in 0-1. Translation/scale
  interpolate continuously; rotation uses normalized shortest-path quaternion
  interpolation. First/last poses hold outside the keyed interval.
- Enabled keys replace the model's static editor offsets around the imported
  model origin. Mute/Remove restores static offsets. Whole-model single/group
  transform commits/drafts on an enabled track are blocked explicitly; edit
  Timeline keys or mute first. Static node offsets can still be applied above
  the evaluated model root. Existing scene layout and status behaviour remain.
- Optional version-1 `model_tracks` sidecar metadata persists through Save Copy,
  reimport, Undo/Redo and Discard, with existing atomic persistence/rollback.
  Native/Kotlin validation bounds identities, timestamps, TRS, Bezier controls,
  128 tracks, 512 keys per track, 4096 total keys and the existing 4 MiB sidecar.
- Preview and export evaluate the same absolute-time root sampler. Linked
  manual static colliders follow evaluated model motion; node-bound colliders
  use evaluated geometry. Body release samples the exact keyed handoff pose;
  linked mode also derives dimensions there. Released bodies then remain under
  simulation. Unrelated actor motion avoids rebuilding shoreline fitting.

Validation: Android Kotlin compilation, host C++ syntax checks for the renderer/
configuration paths and `git diff --check` pass. This is not an Android NDK/APK
link. Per the standing no-tests instruction for feature upgrades, no JVM/native/
GLES/render tests were run for this release.
The 2.12.1 test-pass results below are historical and do not validate this new
track implementation. Phone key editing/playback, saved-track round trips,
linked collision/release behaviour and MediaCodec export require device review.

This is whole-model offset animation, including skinned model roots and embedded
cameras where applicable; it does not add bone/IK, arbitrary node animation,
clip blending/retargeting, multi-turn rotations, per-axis curve channels, camera
Bezier/path editing or audio/VFX creation tracks. Existing body TRS/proxy limits
remain. Source GLBs, authored animation, camera tracks, gravity/density and water
opt-ins stay intact. Existing projects require no replacement files. No new user
scene, GLB, ZIP or phone test folder is delivered.

## Previous release, 2.12.1

Prism 2.12.1, versionCode 26 fixes the legacy unscoped rigid-body regression
introduced in 2.12.0 (883019d6670477419989d2b6e7f9ef345797ef10).

The binding matcher incorrectly required a model catalog even when no model ID
or editor binding was specified. Standalone timelines with an empty cfg.models
therefore skipped rigid bodies while springs still ran. The unchanged
clockAndPoseTests assertion at scene_physics_test.cpp failed locally with exit
134 before the fix, matching the reported CI failure. Unscoped node-name
matching now works without catalog entries. Explicit source/copy/model bindings
still require valid entries and reject missing/out-of-range targets.

New regression coverage checks legacy uncatalogued matching, fail-closed scoped
matching, source/copy inheritance and actual scoped-body integration without
moving a same-named body in another model. The existing drop, spring, replay,
buoyancy and FPS assertions remain unchanged.

Validation: the complete `bash tests/run_native_tests.sh` passes locally,
including unchanged clock/pose assertions, new binding regression coverage,
water/collision/FPS checks and rendered GLES/editor controls on Mesa llvmpipe.
Android Kotlin compilation and `git diff --check` also pass. This is host-side
regression validation, not an Android APK/phone test. No new user scene, asset,
ZIP or phone test folder is delivered. Phone UI/export remains pending.

## Previous release, 2.12.0

Prism 2.12.0, versionCode 25 implements linked physics-aware editing, starting
from e55e59d2ac29153264df9d1777eb293c49b15951 (2.11.0).

- Linked body release poses include model, node, ancestor and group edits at the
  exact detach instant. Buoyancy radius, sphere/capsule collision radius, capsule
  half-length and local axis derive once from the unedited source and edited
  pose. Per-instance state keeps copies independent; Apply/reload does not
  accumulate scaling. Rewind and export use the same runtime path.
- Linked manual static boxes/spheres follow editor translation/rotation/scale,
  including their centre, padded dimensions and per-copy placement. Node-bounds
  colliders still use evaluated static geometry; linked padding scales too.
  Source model links include copies; explicit copy links isolate one copy.
- Objects adds a linked-physics mode, binding/restore dialogs and current proxy
  dimensions. Bindings use stable source/copy keys and original physics indices.
  Body binding retains its configured node name. Removing a copy removes only
  its explicit physics links in the same Undo step. Save Copy, reimport and
  shared Undo/Redo preserve mode/links and derive effective dimensions afresh.
- Optional body-link choices transform floor/container and initial velocity/
  spin. Gravity, densities and world environment/motion otherwise stay authored.
  Unbound world colliders remain independent. No automatic water interaction
  detection or buoyancy opt-in is added. Lights/emitters are outside this scope.
- New editor layers default to linked mode. Existing version-1 sidecars retain
  legacy behaviour until the user enables it. No project/GLB rewrite is needed;
  existing manual world colliders need an explicit model binding to follow edits.

Per the user's instruction, NO JVM/native/GLES/render tests or runtime scene
checks were run. Verification is Android Kotlin compilation, host C++ syntax
compilation for the changed renderer/configuration paths, source review and
`git diff --check`. This is not an Android NDK/APK link or on-device validation.
Phone UI, copy/group physics replay, collision behaviour and export remain for
the user's review. Previous test counts do not validate this release.

Proxy limits remain explicit: spheres/capsules conservatively enclose
nonuniform resize (not ellipsoids); rotated static boxes and containers use
world AABBs. Sheared/mirrored/singular body TRS and tilted opt-in floors reject
with an error. Effective collision radii below 0.001 m are rejected rather than
silently inflated; valid linked visual TRS keeps its actual scale. Static node-bounds colliders still require static, unskinned,
unmorphed GLBs. Bodies keep source world-metre dimensions until an editor delta
is applied; imported authoring scale is not applied twice. Live drag remains
geometry-only; Apply replays authoritative physics. Diagnostics cap detached
body instances at 256 and expanded active static proxies at 256. No joint,
soft-body, arbitrary mesh collider or collider-authoring editor is claimed.
No new user scene, GLB, ZIP or phone test folder is delivered.

## Previous release, 2.11.0

Prism 2.11.0, versionCode 24 implements on-demand GPU surface picking, starting
from 94ce9b8be70eb4de21d0a58fd4e7405d64387c4d (2.10.0).

- Default tap selection renders mesh IDs through the actual project vertex shader
  and a wrapper of its fragment entry point. Existing geometry/indices, skinning,
  morphs, wind/water/shoreline displacement, UV transforms, alpha masks, discard,
  culling and depth rules participate in the surface hit. Bounds are not used to
  decide exact hits, including objects outside the bounds catalog cap.
- Visible (5% final alpha), fine (0.1%) and solid/masked policies make transparency
  selection explicit. Repeated taps exclude object identities and cycle through
  qualifying surfaces, wrapping after the final layer (128-object limit).
- The owning GL thread queries cached evaluated view/pose without stepping
  physics. Preview revision/frame/draft guards reject stale requests and reset
  cycles on scene changes. Skin hits still edit whole models.
- A lazy project-specific ID shader and RGBA8/depth target run only on tap. GL
  framebuffer/viewport/scissor/texture/buffer/program/depth/packing state is
  restored afterward. Resource errors are explicit; approximate Bounds fallback
  is available only when chosen by the user. No export or source-file edit.

Per the user's standing instruction, no JVM/native/GLES/render tests were run.
Verification is compile-only: Android Kotlin plus host C++ syntax, with JNI
checked using host JNI headers/window forward declarations rather than an NDK
APK link. GPU shader link/rasterization, phone latency/driver compatibility,
alpha/animated scenes and final export require on-device review. Previous test
counts are not validation of this release.

Exact means a qualifying mesh surface at the unpostprocessed preview pixel, not
blur/bloom coverage, a reflected/refracted object's image, particles or compute
fluid without a mesh identity. Custom fragments require a compatible single-vec4
output; arbitrary side-effect shaders are outside that contract. Tool bounds/
pivots remain approximate for deformation and retain their 4096-row catalog cap.
No new user scenes, GLBs, ZIPs or phone test folders are delivered.

## Previous release, 2.10.0

Prism 2.10.0, versionCode 23 implements the connected editor group milestone,
starting from cc9c861da97f316b35ce950fa3eb666a4a8a56d9 (2.9.0).

- Multi-selection of up to 128 models/static nodes through a checklist, preview
  toggle taps, active-model select-all and current-selection add/remove controls.
  Stable source/copy IDs and node/name guards protect identity; cyan bounds and
  member labels show the group. Membership is imported-session state.
- Shared World/Local group Move/Rotate/Scale handles and numeric delta preview/
  apply, plus uniform scaling. Centre is aggregate loaded root bounds; Origin
  and Local use the first normalized root; Custom is a shared world pivot.
- Snapshot ancestor metadata normalizes parent/child overlaps. Existing descendant
  world-offset rows are rebased with the ancestor delta; incompatible shear,
  missing identities or out-of-range results reject the complete operation.
- Group drafts are pure JSON patches. One atomic save/history step commits all
  roots and descendant compensation. Undo/Redo covers the entire change, and
  failed persistence retains saved state/history. No-op rows are skipped.
- Save axes/pivot persists project-wide shared tool settings in optional
  editor_tools sidecar metadata. Save Copy/reimport, panel reopen and Undo/Redo
  preserve the saved settings; authored GLB pivots stay unchanged.

Per the user's explicit instruction, NO JVM/native/GLES tests or rendered runtime
checks were run for this release. Android Kotlin compilation and C++ syntax
compilation are the only code verification, plus diff review. This release must
not inherit the previous release's test-pass claim. Phone UI, group gesture,
parent/child compensation, saved-tool history, performance and export verification
remain pending with the user. This is not a fully tested production DCC editor.
The 4096-node catalog limit, TRS/shear restrictions, approximate bound selection,
whole-model skin editing and independent world-space physics/light/emitter scope
remain. No new user assets, scene packages, ZIPs or phone test folders.

## Previous release, 2.9.0

Prism 2.9.0, versionCode 22 adds ray-bound selection and spatial handle tools,
starting from 92eaaee4813f96d0d8cf9859ec93866bf059494f (2.8.0).

- Preview snapshot exposes view/inverse-view-projection, evaluated node/model
  matrices, inverse node matrices, local/world bounds and active state. Picking
  intersects a clipped view segment in each mesh's local box and sorts surface
  hits, replacing screen-rectangle/centre-depth ordering. Hidden, singular and
  invalid rows are excluded. Repeated nearby taps within 1.5 seconds cycle the
  same ordered candidates; skinned rows deduplicate to whole-model selection.
- Handles offer World/Local directions and Origin/Centre/Custom world pivots.
  Whole-model Centre unions active loaded catalog bounds. Drag freezes its basis
  and pivot; rotation composes around the actual axis and Rotate/Scale compensate
  translation around the chosen pivot. Results persist as ordinary offset TRS,
  sharing Undo/Redo, clipboard and Save Copy. No sidecar schema change.
- Snap quantizes tool deltas (metres/degrees/scale ratio), preserving off-grid
  starting values. Pending fields must be applied/cancelled before dragging.
  Drag pauses playback, commits once on release and cancels on invalid results.
  Non-uniform axis scales requiring shear are rejected instead of producing a
  misleading transform. Numeric Scale or an aligned axis remains available.

Validation passes 66 editor JVM tests (13 new spatial tests), full Android Kotlin
compilation including MainActivity wiring, and the complete native/GLES regression
suite. Spatial catalog matrix/inverse/bounds/hidden-state checks run in the GLES
editor suite. Ten independent Kotlin-sidecar -> native world-matrix controls cover
model/node origin, centre and custom-pivot rotations, centre-pivot scaling and
local movement on actual renderer fixtures. git diff --check passes. Tests use
private generated fixtures; no user scene, GLB, ZIP or phone folder is delivered.

Limits: selection remains oriented mesh-bound picking, not triangles, alpha holes
or exact GPU-deformed skin/morph/wind/water surfaces. Catalog cap is 4096 nodes.
Pivot/axis choices are panel tool settings and reset on panel recreation; their
applied transforms are saved. Local axes can reflect authored/parent scale and
shear; unrepresentable axis scales are rejected. Visual edits still do not move
independent manual physics/light/emitter coordinates. Physics-driven live poses
can differ after authoritative replay. Wait for preview reload before another
spatial edit. Phone gesture/layout/performance and MediaCodec export remain
required checks; Mesa results do not establish Adreno 710 performance.

## Previous release, 2.8.0

Prism 2.8.0, versionCode 21 adds camera composition drafts, starting from
b4cf2db0f47d2a0b363d33bbb37f7da9c2a8dfd7 (2.7.0). Aim at selected mesh turns
from the entered camera position to the selection's catalog centre, transporting
screen-up with the direction change. Recenter translates camera and target
together, retaining orientation/distance. Relative numeric Roll and +/-5-degree
shortcuts edit screen tilt, while Level horizon restores world-Y upright except
at unstable vertical views. Lens/projection/clip/aspect stay intact. All actions
first produce the existing camera-only live draft, saved by Apply fixed camera
or Timeline Add/Update key. Cancel camera preview requests saved-preview reload
and explains using Use current view afterward to recapture evaluated fields.

Whole-model targets use the first catalog mesh, not aggregate bounds. Exact
node selection checks model/node/name. Offscreen catalog rows are allowed; their
visible flag also encodes clipping. Aim/Recenter use the displayed catalog centre
and require preview reload after geometry/time changes. They are not exact
skinned bounds, continuous Follow, automatic frame fitting or camera collision.
Invalid inputs/out-of-range results and undefined vertical horizons are rejected.

Validation passes 53 editor JVM tests, including eight composition regressions
covering relative roll/projection/lens preservation, horizon/pole handling,
opposite-view and 200 deterministic arbitrary-direction round trips, recenter
translation, target snapshot detachment, catalog identity/offscreen/malformed
input, camera limits, draft isolation and key/save/Undo round trips. Editor Kotlin
and Android UI wiring compile against Android API 35 framework classes;
git diff --check passes. Native renderer/physics and sidecar schema are unchanged.
Phone touch/layout, target feel, roll appearance and MediaCodec export remain
device checks.

## Previous release, 2.7.0

Prism 2.7.0, versionCode 20 adds a saved-transform value clipboard and selective
Paste/Reset, starting from c0778a204ee73da19271569a543a1aabe8da2e12 (2.6.0).
Objects can copy saved editor offsets, then paste All XYZ or just Position,
Rotation or Scale onto a whole model or static mesh node. Reset uses the same
component selector. Destination visibility, timing, source/copy/node identity,
other components, camera and effect tracks are preserved. Every changed
Paste/Reset is one persisted Undo/Redo step; equal values create no history or
node override and preserve redo. Copy has no persistence/history side effects.

The detached clipboard survives source removal, Undo and Discard within the
in-memory imported-project editor session (including panel close/reopen), but is
not serialized or retained by a new session after project reload/app restart. UI shows
the copied source and separates Duplicate model from Copy saved transform.
Unsaved transform fields or live drafts block Copy/Paste/Reset until Apply or
Cancel draft / fields restore. Cancel restores saved fields/preview without
changing edit history. These are numeric editor offsets, not world-space
alignment between different model origins or parent hierarchies.

Validation passes 45 editor JVM tests, including seven new clipboard/reset
regressions for detached values, model/node transfer, all/partial operations,
identity/visibility/timing/track preservation, save/reopen, Undo/Redo, no-op redo
retention, failed-save rollback and clipboard lifetime. Editor Kotlin and Android
UI wiring compile against Android API 35 framework classes; git diff --check
passes. Native renderer/physics and sidecar schema are unchanged. Phone layout,
keyboard/draft interactions, TalkBack and MediaCodec export remain device checks.

## Previous release, 2.6.0

Prism 2.6.0, versionCode 19 adds atomic camera-range Move/Copy on top of
2.5.0 at e4ca011c3ccfe24e1bc0810a20bf2649e68bf391. Timeline accepts inclusive
start/end times and a signed shift, with selected-key endpoint shortcuts. Move
vacates all selected source times; Copy retains originals. Stored shot pose,
roll/up, lens, gaps and easing/legacy cut metadata are preserved. Resulting keys
must remain within project duration, respect the 0.0001-second collision guard
and the 512-key cap. The whole operation is persisted as one Undo/Redo step;
zero-offset Move is a no-op. A selected shot follows its resulting time.
Model/effect tracks are independent. Range fields remain as entered.

Validation: 38 editor JVM tests pass, including six new range regressions for
source overlap, copy/negative shifts, endpoint keys, metadata, save/reopen,
Undo/Redo, no-op redo retention, collisions/invalid input, capacity and failed-save
rollback. Editor Kotlin sources and Android UI wiring compile against Android
API 35 framework classes. git diff --check passes. No native/schema change.
Phone numeric keyboard, layout, touch and final MediaCodec export still require
device validation. Moving ranges can change adjacent interpolation segments;
this does not add animation/VFX creation tracks or arbitrary camera curves.

## Previous release, 2.5.0

Prism 2.5.0, versionCode 18 adds confirmed removal of editor-created whole-model
copies, starting at c69754909da8822cac8d1b9e5dd006d46f526d31 (2.4.0).
Source models and individual nodes cannot be deleted. Removing a copy atomically
removes its node overrides, shifts later node/follow indices, and preserves
remaining copy IDs/transforms/timing plus camera/effect tracks. Follow targeting
the removed copy stops at its stored base camera. One-step Undo/Redo and saved
sidecar reload preserve these references. No source asset or phone file is
deleted. The UI confirms removal and explains source preservation and Follow.

Validation passes 32 editor JVM tests, including removal/reference/history and
failed-save rollback checks, plus Android Kotlin
compilation. Native/schema behavior is unchanged: source rows remain ordered and
only duplicate sidecar rows disappear. Phone layout, selection highlight after
reload and export remain device checks. No new scene, GLB, ZIP or test folder.

## Previous release, 2.4.0

Prism 2.4.0, versionCode 17 adds selective authored-track restoration to the
Timeline, starting from 2.3.0 at a2faa73ac08b04d526fc9039f88a8ade837d2fe3.
Restore model times removes only the selected model's timing override, returning
visibility and animation start to the source configuration. Restore selected
effect removes only that particle emitter's timing/enable override, restoring
its authored count/window. Other models, effects, transforms and camera keys
remain unchanged. Both are persisted, undoable operations; already-authored
tracks cause no write/history entry. Numeric drafts are cleared after restore;
use Read after preview reload to populate the source values. No native/schema
changes or new scene assets/packages/folders.

Validation passes 30 editor JVM tests for selective restore, duplicate models,
save/reopen, Undo/Redo, final-override removal and no-op/invalid handling, plus
Android Kotlin compilation and native configuration restoration checks. Renderer/physics unchanged; restoration reuses the
existing sidecar loader's absent-override behavior. Phone layout, restored
appearance and export remain device checks. This does not reset source JSON,
water timing or all project effects at once.

## Previous release, 2.3.0

Prism 2.3.0, versionCode 16 adds frame-accurate timeline navigation on top of
2.2.0 (6775342a48e856c1f94e4cf23affa3804b54a8fd). Start/End, ±1-frame and
Previous/Next camera-key controls share a validated frame-time mapper using
the selected preview FPS and the export's rounded frame count. Exact n/fps
seeks no longer truncate to the previous frame due to floating-point error.
The timeline shows a one-based frame number/count and FPS. Scrub/key seeks
clamp to valid rendered frames; keys sharing a displayed frame are skipped by
adjacent-key navigation to avoid getting stuck. Stored key times remain exact.

Validation passes 28 JVM tests, covering frame mapping/stepping at 24/30/48/60/120 FPS, long and
fractional durations, endpoint/same-frame key navigation and existing editor
history, plus Android Kotlin compilation. Native physics/renderer unchanged.
These are inspection controls, not additional physics substeps or retimed
animation. Seeking still replays simulation and can take time. Device layout,
rapid-tap feel and MediaCodec validation remain phone checks. No new scene,
asset, ZIP or phone test folder was created.

## Previous release, 2.2.0

Prism 2.2.0, versionCode 15 adds camera-key retiming/copying to the Timeline.
Starting branch was 2.1.1 at 7219cb6e5d7c7667def55bd55b871cd3a9163ecd.
Move selected key and Copy selected key use the stored shot, preserving pose,
roll/up, lens, clip/aspect and interpolation rather than stale camera fields.
Keys remain sorted; occupied destinations (0.0001 s tolerance), invalid times
and copies above the 512-key cap are rejected without changing disk/history.
Successful edits share atomic persistence and one-step Undo/Redo. A move to its
own time is a no-op. The UI selects the resulting key after the action.

Validation: 25 editor JVM tests and Android Kotlin compilation, including
move/copy round trips, rejected-edit rollback, legacy cut metadata and key limits.
No native/physics/schema changes, project/GLB/ZIP or phone folders. Model/effect
tracks do not shift with a camera key. Device layout/touch/export checks remain.

## Previous release, 2.1.1

Prism 2.1.1, versionCode 14 fixes transform-handle snapping from 2.1.0
(0d0932102c368339865c1f6d2ba5aa8e136fde9d). The selected axis is now carried
through live and committed drags. Only that axis is quantized; off-grid values
on the other axes remain exact. This prevents a sideways jump or unintended
rotation/resizing when grabbing one handle. JVM regressions exercise each axis
and mode, invalid axes, and save/undo preservation; Android Kotlin compilation
checks callback wiring. Native renderer/physics are unchanged. Phone gestures
still need device validation. The complete Hindi usage guide was also refreshed
in the user's saved file to cover the 2.x editor and current water configuration.

## Previous release, 2.1.0

Prism 2.1.0, versionCode 13 adds one connected editor-precision bundle on top
of 2.0.0 at b21e9f3eb049e9167645c607bfc4655401b72520.

- Camera-tab preview gestures: one-finger orbit, two-finger pan and pinch zoom.
  Gestures remain a protected live draft until Apply fixed camera or a timeline
  Add/Update key, so they do not silently replace authored camera work.
- Optional Fine/Medium/Coarse transform snap for Move/Rotate/Scale handles, plus
  an undoable Reset selected transform for whole models and static mesh nodes.
- Per-destination camera-key interpolation with Smooth, Linear and Cut choices.
  Old keys default to Smooth and the legacy cut boolean remains readable.

Validation includes 22 JVM tests, complete Android Kotlin compilation, the
native configuration/physics/material/water suite, and GLES editor image controls.
The real renderer path now checks Linear interpolation at 0.5 seconds. No scene,
GLB, ZIP or phone folder was created. Phone multi-touch feel, narrow layouts and
TalkBack still need testing on the installed APK. Gestures edit camera pose only;
they do not add camera collision or a spline path. Snapping remains world-axis
and does not resize independent manual physics/light/emitter coordinates.

## Previous release, 2.0.0

Prism 2.0.0, versionCode 12 combines six editor foundations requested together
by the user. Starting release was 1.9.0, versionCode 11 at
426fd52fa88aeed4cf6e7cd3fd8a0f53d1daf551.

- Evaluated preview-camera capture with roll/up, lens, aspect and clip range.
- Preview bounds picking and a static mesh-node list within a GLB. Skinned
  meshes remain whole-model selections; node edits retain identity guards.
- World-axis Move/Rotate/Scale screen handles, including projected rotation rings.
- Coalesced live slider/handle drafts reusing GPU assets, with a saved transaction
  on Apply or handle release. Geometry drafts pause body integration; Apply
  replays authoritative physics. Cancel/Undo/Done and Save Copy protect drafts.
- Camera key add/update/delete, smoothstep/cut transitions, and selected-mesh
  centre tracking. Original camera/cinema data stays unchanged.
- Timeline scrub/play, model visibility/animation-start windows and existing
  particle-emitter start/end/enable tracks, all sharing undo/save/discard.

The existing particle renderer now respects zero-count editor-muted tracks.
The user declined automatic water-interaction detection; marker/buoyancy opt-in
is unchanged. No new phone project, source asset, ZIP or scene package is created
or delivered. Temporary automated fixtures are private test data.

Validation includes 21 JVM editor tests, Android Kotlin compilation, JNI syntax
checking, native configuration tests and native/GLES regression/image controls.
The focused image controls cover capture, node move/hide, model windows, camera
interpolation/follow, muted VFX and cached live-transform reuse. See
scene_editor.md for operating details and limits.

Phone touch/layout/accessibility/performance and MediaCodec/SAF testing remain
required. Picking is bounds-based, not exact triangles; the catalog caps at 4096
loaded mesh nodes. Physics dimensions/world-space effects are not automatically
resized by a visual edit. Bone/skin editing, multi-select, node duplication,
custom pivots, arbitrary easing and full audio/animation/effect creation tracks
are still future work. Do not describe this as a finished DCC editor.

## Previous release, 1.9.0

Prism 1.9.0, versionCode 11 adds drag value bars beside the numeric editing
workflow requested by the user. Starting branch release was 1.8.1, versionCode
10, commit 8a024c264e8b70d68cd1c1b6c9771b74447561bc.

All 9 model transform and 8 camera fields have a number plus SeekBar and range
labels. Drag updates draft numbers to three decimals. Explicit Apply remains
the transaction boundary, producing one saved undo step and one preview reload.
Bars recenter on release and follow typed values without modifying their
precision. Invalid text disables the bar. Existing native bounds are respected,
including positive scale and the orthographic-height gap. See scene_editor.md.

Validation covers Android Kotlin compilation, 15 JVM editor/navigation/range
tests and git diff --check. Tests exercise signed coordinate windows, endpoints,
scale/lens limits, invalid anchors, repeated drags and existing shared history.
No renderer, physics or project schema changes were made. Drag/scroll gesture
handling, TalkBack and narrow-screen layout require phone checks. This ships
value dragging, not continuous live scene movement. Apply before closing or
switching objects to retain draft changes.

User explicitly declined automatic water-interaction detection. Keep marker or
buoyant-body opt-in behaviour. No scene project/asset/ZIP/phone test folder was
created or delivered. Camera capture, picking/gizmos and timeline remain next
editor work; do not claim those features as implemented.

## Previous release, 1.8.1

Prism 1.8.1, versionCode 10 improves editor usability following the user's report
that controls and their purpose were unclear. Starting release was 1.8.0,
versionCode 9 at 1703eb194e09a1bda9c6e0e31028cc95d56e1938.

The Scene Editor entry and primary actions now have Hindi/English labels. A
persistent Help button opens scrollable Hindi guidance for the active tab,
including examples, source preservation, whole-model selection and save/reimport
behaviour. XYZ labels remain visible above populated numeric fields. Camera
status explains whether original or fixed camera is active. Applying a first
fixed camera asks for confirmation of replacing the animated view for the whole
video. Discard confirms both state reset and history removal. Duplicate gives
feedback that the new copy overlaps its source until moved.

Validation uses Android Kotlin compilation against framework/AndroidX classes,
existing 11 JVM editor/navigation regressions and git diff --check. No native
rendering, physics or sidecar format changes were made. Phone layout, large font,
TalkBack and confirmation interactions still need device checks. Full app
localization, current-view camera capture, picking/gizmos and timeline editing
remain outstanding. This release does not address the water-render video report;
that needs its actual scene configuration and separate renderer investigation.

## Previous release, 1.8.0

Prism 1.8.0, versionCode 9 adds step navigation to the fixed camera editor.
Starting release was 1.7.0, versionCode 8, commit
277efbf0de4470c76a318e6bf18fb5ff83394e7e. Repository and branch remain
dolatrammpi-coder/android-gpu-fluid-renderer and feat/prism-render-studio.

Camera now has Orbit left/right/up/down, Pan left/right/up/down and Zoom in/out
buttons. Apply a fixed camera first. Navigation uses the entered camera fields,
applies one shared Undo/Redo operation, saves the working layer and refreshes
preview. Orbit uses the look-at target as pivot and clamps elevation to ±85°.
Pan uses view-relative axes. Perspective zoom dollies toward the target while
orthographic zoom changes only ortho height. Invalid/out-of-range results are
rejected before persistence. Authored camera restore and Save Copy still apply.

Validation passes 11 JVM editor/navigation tests and Android Kotlin compilation.
Private integration checks serialize the real Kotlin navigation/session output
and render it with the existing native export renderer. Orbit, pan and zoom
must each change more than 30 image pixels by at least 4 output codes. Native
source and shader bytes are unchanged from the fully tested 1.7 release, so its
verified renderer binary is reused for these focused image checks. No phone
scene, asset or package is delivered. Device UI, MediaCodec and SAF behaviour
still require phone checks. These Mesa images do not measure Adreno performance.

This is button navigation for a fixed shot throughout the video. It does not
capture the current embedded camera, add drag/pinch gestures, edit camera keys
or track animated objects. Numeric fields initially use the same default pose
as 1.7. Existing native clip ranges and camera bounds remain. Every edit reloads
preview and replays physics, which can be slow for large scenes.

Prism 1.7 introduced position/target/FOV/orthographic editing, authored-camera
restore and shared model/camera history. Its native config, DoF preservation
and full native/GLES regressions passed. Existing model edit layers are valid.
Source GLBs, camera tracks and focus/aperture animation remain intact.
See scene_editor.md for usage and detailed limits.

## Previous editor foundation

Prism 1.6.0 added numeric model transforms, selection highlight, hide/show,
duplicate, 50-step undo/redo, preview-time inspection and saving a complete new
folder. Edits are an independent scene_edits.json layer in the imported working
copy. The editor handles whole model entries, including their GLB animation and
camera. Internal node/bone editing and transform gizmos remain future work.
Manual world-space physics dimensions, lights and emitters remain independent
of model edits. Source folders stay unchanged.

## Roadmap direction

The saved full roadmap is Prism_App_Upgrade_Roadmap_Hindi.md. It has 15 areas.
Collision, wave interaction, water geometry, wet materials and editor foundations
have partial implementations. Rendering and diagnostics have targeted fixes.
No whole area should be treated as finished.

Next useful work includes device review of the combined editor, independent
1080p PNG rendering, animation mixing, camera paths, audio, performance,
export recovery and diagnostics.

## Ongoing work requested by the user

Continue app upgrades from the roadmap and raise versionName and versionCode
when shipping a validated change. Preserve other contributors' work and use
the same Prism feature branch and separate application package. Report the
commit and test results in Hindi. The user checks GitHub builds and artifacts.

Do not create or deliver new scene projects, GLB assets, ZIP packages or phone
test folders unless the user asks. App source, documentation and necessary
private automated-test data remain part of implementation. Keep a concise
record here of later shipped changes and outstanding limitations.

