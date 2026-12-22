# VFX Emitter Editor — introduced in Prism 2.17.0 (31)

**2.20.0** · [Fire, world trails, particle curves and rigid mesh collision](studio_tools.md)

Prism 2.18 adds optional [animation and attachment](vfx_motion.md); the world-space
description below applies to emitters without these optional fields.

Open Scene Editor → VFX; swipe the tab strip on a narrow phone. The editor uses
the existing deterministic GLES point-particle renderer in preview and export.
No replacement project, GLB or scene ZIP is required.

## Workflow

1. Wait for the preview, then choose a saved emitter or New Smoke, Dust, Sparks,
   Embers or Pollen. New creates an unsaved draft with a stable identity. Preset
   selection fills initial defaults; changing Type later keeps entered values.
2. Edit name/enable, world XYZ, straight emitter velocity, initial particle
   velocity, linear RGB/alpha, total Count, Spread, Size, Lifetime, gravity Y,
   Drag, floor Y and emission Start/End. Position = selected mesh centre copies
   the current Objects selection centre once; it does not attach to that mesh.
3. Preview here shows the draft at the current project time. Play VFX preview
   evaluates that draft over time; the same button pauses without discarding it.
   Auto preview is optional and debounced by 250 ms; it pauses playback so that
   editing does not fight the transport. Invalid input keeps the last valid GPU
   state and reports the error. At Start, particles may not yet have spawned.
4. Apply emitter saves one shared history step, including a changed ambient
   pollen count. Undo/Redo, session Discard and Save Copy/reimport preserve the
   full emitter layer. Save Copy requires drafts to be applied or cancelled.
5. Duplicate/Remove operate on saved emitters and require a clean form. A
   duplicate gets a new ID/particle pattern at the same position; change Position
   to separate it. Source removal is reversible and does not delete source JSON.

Cancel VFX draft, Undo before Apply, changing tabs, preview Go/Timeline seek and
closing the panel discard live preview changes. Detached panels and tab changes
cancel scheduled preview callbacks. Use saved state to seek, then Preview again
at the new time. Draft playback stays active only while explicitly played;
normal Timeline transport uses saved state.

Ambient forest pollen has independent Apply/Restore controls (integer 0–256).
It floats near the camera using the existing wind/sun inputs, independently of
the Pollen emitter preset. Zero disables this ambient layer. Ambient-only edits
can be applied even when the project has no configured emitters.

## Timing, identity and restoration

Count is the total deterministic particle budget distributed across the window,
not a particles-per-second rate. Lifetime is seconds per particle. End finishes
births; already born particles can survive/fade up to End + Lifetime, limited by
the project end. Enable=false hides the entire emitter including its tail.
Count=0 emits nothing while preserving the independent Enable setting.

Smoke has stratified spawn times; other types use the existing hashed timing.
Emitter velocity translates each birth origin from Position by elapsed time
since Start. Particle velocity/spread, drag, gravity and the horizontal floor
then affect individual particles. These are point sprites with existing size,
alpha fade and smoke growth, not volumetric smoke, simulated fire, mesh
collisions, light emitters, model attachments or arbitrary animation curves.

- Restore selected authored emitter removes all overrides for that source,
  including old Timeline timing/mute. Removed source rows remain available here
  for restoration. Created emitters have no authored version; Remove them.
- Timeline lists live source and created emitters by stable key. Apply effect
  changes only that emitter's timing/enable. Restore selected effect restores
  only a source emitter's authored timing/enable while keeping its other edits;
  created emitters show an explicit error for authored timing restore.
- Restore ALL authored VFX clears emitter overrides, removals, created emitters,
  ambient overrides and legacy effect timing/mute, in one Undo step. Other
  model/camera/lighting/physics/animation edits are retained.
- Original emitter slots never shift when a source is removed. Created IDs seed
  their random pattern independently of list position, so adding/removing a
  different emitter does not change retained emitter trajectories. Editing an
  emitter preserves its ID; duplication deliberately gets a distinct pattern.

## Sidecar and compatibility

The optional `vfx` object lives in the existing version-1 `scene_edits.json`:
`ambient_pollen` is optional; `emitters` is an array of full parameter overrides
or source removal tombstones. Keys are `source:N` (original source array index)
or `copy:<unique-id>` (editor-created). A removed source row contains only its
key and `removed:true`; deleting a created row removes that emitter.

A full row contains `key`, optional `name`, `type`, `enabled`, `position`,
`emitter_velocity`, `velocity`, `start_time`, `end_time`, `count`, `spread`,
`gravity`, `drag`, `floor_y`, four-component `color`, `size` and `lifetime`.
`use_authored_timing:true` on a source row restores original timing/enable after
reading its stored fields, retaining all other overridden parameters. Explicit
VFX/Timeline timing edits clear this flag. Full VFX rows take precedence over a
legacy `effects` row for the same source. Editor actions remove that redundant
legacy row; untouched projects retain old timing/mute behavior and original
source particle seeds.

Source `physics.emitters` parsing/defaults remain compatible; optional `name`
is now read. Source settings and ambient count are captured before any sidecar
is applied. Source names default to type + ordinal. Runtime/source settings can
exceed editor bounds without being rewritten: explicit full editing requires
values to fit the bounds below. Runtime Count was already capped at 640; the
catalog displays that effective configured budget, including when legacy mute
sets runtime Count to zero. Source rows outside the catalog budget still render.

| Field | Full editor override bound |
| --- | --- |
| Sidecar entries | 256, including source tombstones |
| Snapshot/UI catalog | First 768 source emitters plus all created entries; truncation status shown |
| Key / name | 125 / 120 UTF-8 bytes; unique keys; source must exist |
| Type | smoke, dust, sparks, embers, pollen |
| Start / End | 0 ≤ Start < End ≤ project duration (up to 7200 s) |
| Count / ambient count | Integer 0–640 / 0–256 |
| Position / floor Y | −1,000,000…1,000,000 m |
| Initial / emitter velocity | Each component −10,000…10,000 m/s |
| Spread | 0…10,000 |
| Gravity Y / drag | −1000…1000 / 0…100 |
| Size / Lifetime | 0.001…1000 / 0.1…7200 s |
| Color | Four finite numbers; RGB 0…1,000,000, alpha 0…1 |

This is global world-space VFX: copying/removing a model does not copy/remove an
emitter. Preview drafts use the full effective layer with `_live_geometry:false`
so physics follows its normal replay path. Emission is evaluated analytically
at project time rather than accumulated per UI frame. Sub-50 ms windows now
use their actual positive span instead of the former 50 ms minimum. Preview and export read
the same effective emitter settings. No JNI method or external dependency was
added.

## Validation

Per request, no tests or rendered-frame checks were run. Validation uses Android
Kotlin compilation, host C++ syntax compilation and whitespace/diff review.
These checks do not produce/link an Android APK/NDK build. Phone UI, draft
playback/cancellation, appearance, saved history/copy/reimport and MP4 export
still require device validation; historical test passes do not validate 2.17.0.
