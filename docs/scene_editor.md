# Prism 2.19 integrated scene editor

**2.20.0** · [Materials, Bones, advanced lighting and particles](studio_tools.md)

Open a project and tap Scene Editor / बदलाव करें. Objects, Camera, Timeline, Lighting and VFX
share one edit layer, undo/redo history and Save Copy workflow. Final rendering
continues on the phone GPU. No source GLB or original phone folder is rewritten.

## Preview PNG and linked defaults (2.19.1)

New working layers persist linked-physics defaults before the native preview
reload. Existing layers retain their mode. Save preview PNG pauses a ready
saved-state editor frame and opens the PNG destination picker. Termux/MCP can
request the same GPU frame with image metadata; see [preview_png.md](preview_png.md).

## Termux / MCP control (2.19)

Toggle Control API / MCP ON for local port 8085, without a token. Read saved and
evaluated scene state, apply revision-checked batch edits, select/seek/play, use
history and open Save Copy. Phone drafts must be applied/cancelled before control
mutations. See [control_api.md](control_api.md) for commands and limitations.

## VFX animation and linking (2.18)

In Objects choose a model or mesh, then VFX → Link selected model / mesh.
Set local offset/rotation and Preview/Apply. Attached particle systems, including
existing particles, follow the current evaluated frame. World Position resumes
on Detach. VFX project-time keys author color, size, birth velocity and intensity;
use Timeline/Preview Go for the playhead, or enter key seconds directly.
Read key fills fields; Add/update captures them; Delete/Clear removes keys.
Apply saves the complete emitter including its keys/link as one shared Undo.
See [vfx_motion.md](vfx_motion.md) for exact behavior and device-check limits.

## VFX emitters (2.17)

Scene Editor → VFX (swipe the tab strip on narrow phones). Choose an existing
emitter or New Smoke/Dust/Sparks/Embers/Pollen, then edit world position, emitter
movement velocity, initial particle velocity, RGBA, total particle budget,
spread, gravity/drag/floor, size/lifetime and start/end/enable. Preview here
shows an unsaved draft at the current time; Play VFX preview advances it.
Apply emitter is one shared Undo step, including changed ambient pollen.
Save Copy keeps the layer. Duplicate/Remove target saved emitters. Restore
selected authored emitter restores the whole source emitter; Timeline Restore
selected effect restores only its timing/enable. Restore ALL authored VFX also
removes editor-created emitters and restores ambient pollen.
See [vfx_editor.md](vfx_editor.md) for bounds, legacy compatibility, identity,
particle semantics, live-draft cancellation and compile-only validation.

## Lighting & Shadows (2.16)

Scene Editor → Lighting (swipe the tab strip on narrow phones). Edit sun
XYZ/linear RGB/intensity, exposure, up to four point/spot lights, shadow On/Off,
PCF softness and minimum/slope bias. Valid fields can auto-preview; Apply saves
one shared Undo step. Restore authored removes only lighting overrides.
Undo/Redo/Discard and Save Copy preserve the optional scene-wide lighting layer.
See [lighting_editor.md](lighting_editor.md) for source/sidecar fields, live-draft
cancellation, shader compatibility, limits and compile-only validation.

## Multi-selection and shared transforms

Enable Multi-select / Group handles. Choose group opens model/static-node
checkboxes; Add/remove selected and preview taps toggle members, and Select all
loaded models selects active catalog models. Clear group empties membership.
The group list and cyan bounds identify members. Membership uses stable source/
copy identity plus node/name, surviving panel recreation in the same imported
session; it is not serialized across project reload/app restart. Limit: 128
selected members. An unavailable, removed, hidden or changed root blocks the
whole operation and requires reload/reselection, rather than editing a partial
group. Skinned geometry remains whole-model selection.

Ancestor roots cover their selected children, so a model plus one of its nodes,
or a mesh parent plus its descendant, is transformed once. Existing descendant
world-offset edits are conjugated into the ancestor's new frame; incompatible
shear or limits reject the entire group. Related descendant edit rows can change
as compensation while their relative visual placement is preserved.

Group handles and numeric Group delta use a shared pivot and shared axis basis.
Centre unions active loaded bounds under every root; Origin and Local axes use
the first normalized root. Custom is a shared world point. Move accepts metres,
Rotate degrees, Scale a positive axis factor, and Uniform a positive factor on
all three axes. Uniform is available numerically when axis scaling would require
shear. The existing axis-scale shear guard remains in force. Numeric fields
below continue to inspect a single current selection; Apply transform is blocked
while a group is active to avoid applying those absolute values to everyone.
Other single-object controls keep their labelled scope.

Preview group delta freezes the original poses and pivot. Apply group delta
(or handle release) saves all root/descendant rows in one atomic transaction and
one Undo step. Cancel group draft/Undo-before-Apply abandons the live preview.
No-op rows are skipped. Validation or persistence failure leaves the saved layer
and history intact. Change numeric mode only after cancelling an existing group
draft. Source geometry/assets are not rewritten. Linked physics follows committed transforms as described below. Live drafts
remain geometry-only; lights/emitters keep their authored coordinates.

Save axes/pivot records World/Local, Origin/Centre/Custom and custom XYZ in the
optional editor_tools metadata. This is a project-wide shared tool pivot, not a
change to the authored GLB origin. Saving settings is undoable and Save Copy
preserves them. The native renderer ignores this UI metadata; final transforms
continue to use existing offset TRS.

## Clip sequences and crossfades (2.15)

Objects → Whole model → Timeline → Clip sequence / action chain. Load the model
at the current preview time to discover its embedded clips. Choose a clip, trim
From/Until (-1=full clip), speed, Loop and Timeline Start/End. Add sequence segment
creates an independent segment. Start/End define its project-time window; trim
uses source-clip seconds. A clip shorter than the window holds its final pose
unless Loop wraps it inside the trim. Start = now fills the current project
second; Append after last proposes a one-second segment after the last one.

Example in an eight-second project: Idle at 0-2, Walk at 2-5, Run at 5-8. First
fade must be zero; set Walk/Run incoming fades to 0.25 seconds. Enable preview
transport with the existing ▶/Pause control. The animations must already exist
in the same GLB; sequencing does not generate new actions.

Select a segment and Read selected segment to fill its fields, then Update
selected segment to save. Go to segment start seeks the preview. Move/Copy
selected to Start uses the entered Start and preserves the stored segment's
length/clip/trim/speed/loop/fade. End is recomputed for Move/Copy. Overlapping
windows, out-of-project results and fade longer than the incoming window reject
the whole edit without overwriting other segments. Delete selected segment is
undoable; deleting the first resets the next segment's fade to zero. Deleting
the last removes the sequence.

Crossfade begins AT the incoming segment's Start and finishes Fade seconds
later. It blends the previous segment's held END pose into the advancing
incoming animation using smoothstep. Translation, scale and morph weights mix
locally; rotations slerp along the shortest path, followed by hierarchy/skin
world-matrix rebuild. A gap holds the previous end pose; before the first window
its first trimmed pose holds. After the last window its end pose holds. Zero
fade cuts. This is not two simultaneously advancing overlapping clips, gait
phase matching, foot locking, root-motion extraction or rig retargeting. Clips
with mismatched authored root motion can still slide; use compatible clips.

Enable sequence takes priority over saved single-clip playback; Mute/Remove
sequence restores that model's existing authored/single-clip settings. Single-
clip edits are blocked while a sequence is enabled. Root Position/Rotation/Scale
keys continue independently. Preview/export, node editing and exact rigid-body
handoff use the same sequence sampler. After detach physics takes over the body.
Static node-collider/shoreline-fitting restrictions consider every referenced
animated clip, even if the first sequence clip has no animation channels.

Sequence edits share Undo/Redo/Discard and Save Copy/reimport. Model duplication
makes an independent deep copy; removing a copy removes its sequence in the
same history transaction. Stable model/copy and segment IDs protect identity.
Metadata is `clip_sequences:[{model_key,enabled,segments:[{id,index,speed,loop,
from,until,start,end,fade}]}]` in scene_edits.json version 1. Limits: 128 sequences,
32 segments/model, 2048 segments total, 256 selectable embedded clips and the
existing 4 MiB sidecar. Referenced clips are cached per loaded model, increasing
memory with distinct clips/animation data; there is no cross-model cache reuse.
Older app versions ignore this field and render differently.

2.15 verification is compile-only under the standing feature-upgrade no-tests
instruction. Phone playback/crossfades, morph/skin poses, physics release, memory,
copy/history/save round trips and MediaCodec export need on-device review.

## Embedded animation clips (2.14)

Choose Objects → Whole model, then Timeline → Animation clips. The model must
be loaded at the current preview time to discover its GLB/glTF animation names
and durations. Models without embedded animations show No embedded animation
clips. The app does not create walking or other body motions from a static mesh.

Choose a clip, speed (0.01-100), source trim From/Until seconds, Loop and Timeline
start seconds. Until=-1 means the selected clip's full duration. Trim = full clip
fills 0/-1. Clip start = now fills the current project time. Apply clip settings
resets source phase to trim start and persists this model's selection. Before
start it holds the first trimmed pose; after the trimmed duration it either
holds the final pose or loops inside the trimmed interval. Nonzero speed never
changes root keyframe timing: the existing root Position/Rotation/Scale track
can move a character while its selected body animation plays.

Read saved clip restores fields from saved settings. Pause saved clip here
computes the current source phase and saves a frozen pose for this model. Resume
saved clip now reanchors that phase at the current project time. Timeline's
existing ▶/Pause controls preview transport; Resume does not start global
transport. Clip Pause is a persistent freeze, not multiple scheduled pause
intervals. Apply restarts the configured clip phase, clearing a paused offset.
No setting is saved merely by changing a field/spinner; press Apply.

Restore authored clip settings removes only this model's clip override and uses
the project's original global animation index/loop and model animation-start
setting. It preserves root keys, nodes, physics links and other edits. Model
duplication deep-copies its clip settings independently. Removing an editor copy
removes its clip override atomically with that copy. All changes participate in
shared Undo/Redo, session Discard and Save Copy/reimport. No source GLB rewrite
or replacement project is needed.

Metadata: `animation_clips:[{model_key,index,speed,loop,from,until,start,playing,
offset}]` in scene_edits.json version 1. Indices are zero-based, at most 256
listed clips/model and 1024 model overrides. Trim/start/offset are bounded to
7200 seconds; invalid/non-increasing trim or missing clips fail explicitly.
Zero-duration clips can hold their pose with full-duration trim. Clip discovery
checks input timing; full channel/output compatibility is checked when loaded.
Older apps ignore these overrides and may render different motion.

Preview/export and linked-physics handoff use the same per-model source clock.
Bodies inherit their chosen clip's edited pose at detach, then run simulation
rather than continuing that clip's transform for the detached subtree. Root
keys, clip start and model visibility windows remain independent. Changing a
clip can change selected body names/poses in the authored animation but does
not change physics opt-ins/material settings. Existing static-node collider
restrictions for animated GLBs remain. These single-clip controls do not blend clips; use the sequence controls above
for incoming crossfades. Retargeting, skeletal pose editing and IK remain future work.

2.14 verification is compile-only under the standing no-tests instruction:
Android Kotlin and host C++ syntax with diff review. Phone animation/trim/loop,
history/copy, physics release and MediaCodec export require on-device review.

## Model animation tracks (2.13)

In Objects choose a Whole model, then open Timeline → Model animation. Set key
seconds and the nine Position/Rotation/Scale offsets. Read saved model offsets
fills these fields from the model's static editor values. Add / Update model
key inserts a key or replaces the key within 0.0001 s of that time. Choose
another time/pose and add a second key to animate. Use existing Timeline play,
frame stepping and scrub controls to inspect the result.

Choose a key in the model list and Read selected model key to edit its pose and
curve fields. Go to model key additionally seeks to its frame. Previous/Next
model key navigate from the current preview time. Enter a new time and use Move
or Copy selected model key to preserve pose/easing; an occupied destination is
rejected. Delete selected model key deletes the selected stored key, regardless
of the time field. Each action is one shared Undo/Redo operation. Removing the
last key removes its track. Mute preserves keys and restores the model's static
editor offsets; Enable returns the animation. Remove model track is undoable.

Easing is INTO the destination key, matching camera-key segment semantics.
Smooth uses smoothstep, Linear constant interpolation, and Cut holds the previous
pose until this key. Bezier uses editable X1/Y1/X2/Y2 controls in [0,1], solving
normalized time X for progress Y. The graph shows normalized time horizontally
and progress vertically, with Bezier control handles; edit the numeric controls
to change it. These limits exclude overshoot and keep positive scale bounded.
First/last keyed poses hold before/after the track. Position and scale interpolate
component-wise. Rotation uses the shortest quaternion path, not separate Euler
curves or repeated turns; add intermediate keys for longer rotations.

Model keys use the same offset units/imported origin as static editing. An
ENABLED track replaces all nine static model editor offsets. Whole-model static
Apply/Paste/Reset/group commits and drafts are blocked on an animated model;
edit its keys or mute the track first. Node offsets remain applied above the
sampled model root. Whole-model animation also moves any authored cameras and
skinned geometry contained in that GLB. It does not edit bones or blend clips.

Duplicate model makes an independent deep copy of its existing track. Each
source/copy has its own exact stable identity; adding a source track later does
not add tracks to older copies. Removing an editor copy removes its track in
that same Undo step without shifting other targets. Save Copy/reimport and
Undo/Redo preserve keys, mute and Bezier controls. Discard restores session-open
tracks. Source animation/assets stay unchanged. Metadata is optional
`model_tracks:[{model_key,enabled,keys:[{time,translation,rotation_deg,scale,
easing,bezier}]}]` in scene_edits.json version 1. Limits are 128 tracks, 512 keys
per model and 4096 total keys, within the existing 4 MiB sidecar. Time is absolute
project seconds, independent of the GLB animation-start setting. Existing model
visibility windows still decide whether an animated model is loaded/displayed.
Older apps can ignore this field and render differently.

Preview/export share the same sampler. Linked manual proxy centres/sizes follow
the evaluated root; static node-bounds colliders follow evaluated geometry.
Moving static proxies are sampled at physics ticks; this does not add moving-
platform velocity transfer or continuous collision against a swept moving mesh.
Rigid bodies sample the keyed pose at their exact detach/visibility handoff;
linked physics mode also derives proxy dimensions at that time. After release,
the dynamic body follows simulation rather than continuing its animation track.
Other nodes in the model can continue their keyed movement. Existing static
mesh, TRS/shear, proxy and world-environment limitations still apply. Moving
shoreline-fitting terrain/water can require expensive fitting rebuilds; actor
motion alone does not force that rebuild.

2.13 validation is compile-only: Android Kotlin and host C++ syntax, with source/
diff review. Feature tests and rendered/device playback checks are not run under
the user's standing instruction. The full 2.12.1 native regression pass predates
these changes. Check phone playback, key/curve edits, copy/history/Save Copy,
physics handoff and final MediaCodec output before relying on a scene.

## Objects, picking and transform handles

Choose a whole imported model from the first list. Choose a static mesh node
inside that GLB from the second list, or tap its rendered surface in the preview. Skinned
meshes select their whole model; joint/bone and skinned-mesh node editing are
not exposed. No-mesh grouping nodes are not in the picker. Whole-model duplicate
continues to reference the original asset. Node duplication is not supported.

Remove selected copy deletes a whole-model editor duplicate after confirmation.
Original model rows cannot be removed; use Hide instead. Removal drops that
copy's node edits and remaps later node/follow model indices, preserving their
object identities. Follow targeting the removed copy stops and returns to its
stored base camera (not a capture of the last followed frame). Other camera,
particle-effect and model edits remain intact. Undo restores the copy and all
references in one operation; Save Copy/reimport retains removal. No GLB/texture
file is deleted, and the original phone folder stays unchanged.

Choose Move, Rotate or Scale, then World or Local axes. World uses world XYZ;
Local uses normalized evaluated model-root or static-node matrix columns, so
rotation/animation/parent transforms orient the handles. Mirrored axes retain
their direction. Numeric fields still represent the existing world-offset TRS;
local movement can therefore change more than one numeric XYZ component.

Choose Origin (imported model/node origin), Centre (world AABB centre), or Custom
(world XYZ metres) as the handle pivot. Whole-model Centre unions active loaded
catalog mesh bounds; the 4096-node catalog cap still applies. Enter a custom
pivot and press Update handles to redraw. Changing tool settings does not edit
the object or create history. Save axes/pivot persists axis space, pivot mode and custom world XYZ in the
project edit layer, independently of the transformed geometry. Saved settings
return on panel recreation, Save Copy/reimport and Undo/Redo; unsaved tool
choices remain temporary. The resulting compensated transforms remain exportable.
A custom world pivot stays fixed; Centre/Origin are evaluated for each new drag.

Drag freezes the captured axes, pivot, origin and snap step. Rotate and Scale
compensate translation to operate around that pivot, then save ordinary offset
TRS through the existing session transaction. Local/world rotations use composed
rotations rather than adding a world angle to an unrelated Euler component.
Non-uniform axis scaling is accepted only when its result fits positive-scale
TRS without shear; otherwise the drag is cancelled with an explanation. Numeric
Scale or an aligned handle remains available. Degenerate/behind-view pivots,
singular transforms, invalid fields and out-of-range results disable/reject the
affected handle; use numeric fields, another view or another pivot.

Snap quantizes the gesture delta, not the absolute numeric fields: Fine uses
0.1 m / 5 degrees / 0.05 scale-ratio increments; Medium uses 0.5 m / 15 degrees /
0.1; Coarse uses 1 m / 45 degrees / 0.25. World Move leaves unrelated numeric
axes unchanged; Local Move preserves the intended vector rather than snapping
its world components independently. Off-grid starting values are preserved.
Apply/Cancel pending fields before starting a handle and wait for preview reload.
A handle drag pauses playback; release is one saved Undo transaction. Equal
start/end values do not save a new node override. Cancel/rejected operations
restore the saved preview. Reset selected part still offers All/Position/Rotation/
Scale independently of tool-axis/pivot choices.

Copy saved transform stores the selected whole model or static mesh-node editor
offsets in an in-memory clipboard. Apply source fields first, then copy, choose
the destination and choose All XYZ, Position, Rotation or Scale before Paste
transform. Copy always captures all three saved components; the selector controls
Paste and Reset. The source label/node is shown for reference. Duplicate model
continues to create a model instance separately.

Paste preserves the destination identity, visibility, timing and all other
components/tracks. Each changed Paste/Reset is one saved Undo/Redo operation;
an already-equal component is a no-op and preserves redo history, including for
an untouched node. Copy adds no history and writes no edit layer. The clipboard
is a detached value snapshot: source edits/removal, Undo and Discard do not change
it. The clipboard survives panel close/reopen while the same imported-project
session is retained; recreating that session (project reload/app restart) clears
it. Save Copy does not store it.

Copy/Paste/Reset require saved transform fields and no live draft. Apply first,
or use Cancel draft / fields लौटाएँ to cancel preview drafts and reload saved
fields without changing history. Pasting/resetting is immediate; no second Apply
is needed. Values are numeric offsets in each selection's existing editor space,
not a world-space alignment tool. Different authored origins/parents can produce
different world placements. Visual transform edits keep the existing physics
scope described below.

Exact surface picking is now the default. A tap pauses playback and queues an
on-demand ID pass on the preview's owning GL thread, using cached evaluated
camera/scene state. The pass draws the actual primitive modes/indices with the
same project vertex shader, morph buffers, joint matrices, wind, water-wave and
shoreline geometry. A wrapper calls the original fragment main, retaining its
UV/material alpha masks, discard rules and depth writes, before replacing the
final output with a per-draw ID. Triangle holes, backface culling, sidedness and
animated silhouettes therefore affect the hit rather than a bounding proxy.
GPU picking is not restricted by the 4096-row bounds-catalog cap; a hit outside
that catalog can still be selected, but catalog-dependent handles/group tools
retain their existing cap and availability guards.

Selection policies are Exact surface (final material alpha >=5%), Exact fine
transparency (>=0.1%, still respecting the original shader's discard), and Exact
solid/masked (skip BLEND and refracting/transmission draws). Nearest qualifying
surface writes depth without colour blending. Quick nearby taps within 1.5 s
exclude previously hit object identities and find the next qualifying surface;
after the last layer the cycle wraps, with a 128-object cycle bound. Static hits
select a node; skinned hits remain whole-model editing and exclude that model
on the next cycle. Selection policy is temporary panel state.

Picking uses a single-sample preview pixel, with the full-size viewport and a
one-pixel scissor so alpha texture LOD/derivatives follow the preview projection.
It selects geometry before postprocessing, not a blurred/bloomed edge or the
image of an object reflected/refracted by another material. Particles, sky and
compute-fluid surfaces have no GLB mesh identity and are not selectable meshes.
Refraction/transmission geometry itself is selectable, or can be skipped by
solid/masked policy. The picking program is lazily linked from the actual project
shader pair; compatible custom fragments must expose one vec4 colour output.
Unsupported/failed shader or framebuffer/readback returns an explicit error,
never an automatic bounding-box substitute. Project fragments with unusual
side effects or nonstandard output contracts need their own compatibility review.

A separate RGBA8/depth target, disabled blend/dither/sample coverage, GL-state
restoration and preview revision/frame/draft guards isolate picking from normal
preview and export. Picks neither sample animation nor advance simulation.
Resources are released with the scene/context. First-tap shader compilation and
synchronous one-pixel readback can cause latency; phone measurements remain due.

Bounds is an explicit approximate fallback. It retains clipped ray/local-box
intersection, surface-distance ordering and overlap cycling. This fallback,
selection outlines and tool pivots remain approximate for GPU-deformed geometry;
the node list is also available. No exact mode silently falls back to these.

Static mesh-node offsets are composed after authored animation in hierarchy
order, before rigid-body integration. Child nodes inherit parent edits. Node
identity includes model entry, GLB node index and original name, and a changed
identity fails loading rather than editing a different mesh silently. The first
N model rows remain tied to source order; duplicates are appended with unique IDs.

## Live draft and Apply

Model and camera sliders now update a live preview draft. Transform handles also
update a draft while moving, then commit one complete undo step on release.
Numeric typing alone does not render a new draft until a slider/handle is used
or Apply is pressed. Model sliders still need Apply transform to persist their
fields. Camera sliders need Apply fixed camera, or Add/Update key in Timeline
for a camera-key edit. Apply fixed camera clears the editor camera track/follow
and confirms this transition. Invalid draft values leave the saved layer intact.

Live drafts reuse loaded GPU assets. Geometry editing pauses body integration
and samples authored animation at the selected time, so a simulated body's live
pose can differ from the final physical pose. Camera-only drafts keep the
existing body state. Apply reloads the working project and replays physics from
zero to the selected time, restoring authoritative preview/export behaviour.
Large projects and late timestamps can take time. This is not a real-time
physical manipulation solver. Water markers and buoyant-body opt-in remain
required; automatic water-interaction detection has not been added.

Undo/Redo spans up to 50 saved operations, bounded to about 32 MiB of snapshot
text storage. The edit layer is limited to 4 MiB, matching the native loader. Cancelled handle gestures restore the
saved state. Switching tabs/objects or seeking cancels the rendered draft. Camera
fields can be retained as a proposed key pose when moving to Timeline. Save Copy
blocks an unsaved live draft and asks you to Apply first. Done warns before
abandoning a live draft. Typed but unapplied numbers should also be applied before
leaving. Discard restores the session's starting state and clears its history.

## Camera capture, navigation, keys and tracking

Use current view captures the evaluated GLB or JSON camera at the displayed
preview frame. The first ready editor snapshot also seeds camera fields when
there is no fixed editor camera/track. Capture retains orientation/up (including
roll), projection mode, vertical FOV/ortho height, aspect and clip range. Capture
fills fields; it does not itself replace the project camera or create a key.
An infinite far plane is bounded to 10000 m in the captured editor camera.

Position/target XYZ are world metres. Ortho height 0 means perspective. Orbit,
Pan and Zoom buttons apply the entered pose as a fixed shot and clear an editor
camera track. Pan follows the captured view axes, including roll. Navigation
retains the existing bounded step sizes and supported camera ranges. Restore
authored camera clears the editor fixed shot, track and follow, returning to the
original project camera. Original focus/aperture/cinema keys remain intact.

While the Camera tab is open, drag one finger over the preview to orbit. Drag
two fingers to pan and pinch them to zoom. These gestures update the camera
fields and a live draft; they do not silently replace the project camera. Press
Apply fixed camera for one fixed shot, or use Add/Update key in Timeline to save
the pose at a time. Undo before Apply cancels the draft. Gesture deltas are
bounded to the same camera validation ranges as numeric/button navigation.

Camera composition actions use the current Camera-tab fields and create a live
draft. Aim at selected mesh keeps camera position and turns toward the Objects
selection's catalog bounds centre; its screen-up is transported with the view
turn rather than forcing a world-Y horizon. Exactly opposite turns use the old
screen-up as their deterministic half-turn axis. Recenter on selected mesh moves
camera and target together, preserving orientation, viewing distance and lens.
These actions preserve FOV, projection, clip range and aspect.

A whole-model selection uses its first catalog mesh, matching the existing Follow
target convention; it does not compute a combined whole-model centre. Static
node selection checks model/node/name identity. Offscreen catalog entries remain
usable, since the catalog's visible flag also reflects camera clipping. This
centre is evaluated at the displayed frame and is approximate for skinned/morph
geometry. Wait for preview reload after editing/seeking; an absent target reports
an error. Aim/Recenter are one-shot composition, not continuous tracking, fitting
the object's size to the frame, or exact surface picking.

Roll draft by degrees applies a relative signed delta from -180 to 180 degrees;
Roll -5/+5 are shortcuts. Positive roll turns camera-up toward the original
screen-right. Level horizon projects world Y into the image plane; vertical or
nearly vertical views have no stable horizon and are rejected with an Orbit
suggestion. Invalid/out-of-bounds results are rejected rather than clamped.
Apply fixed camera saves the draft as a fixed shot using the existing confirmation;
Timeline Add/Update key stores it at a key time. Roll/up survives key move/copy,
save/reopen and Undo/Redo. Undo before Apply or Cancel camera preview requests the saved-preview reload
without changing persistent history. After reload, Use current view refills fields
from the evaluated saved view (fields can still reflect the last draft snapshot
until recapture). No authored camera/track is
changed until explicit Apply or Add/Update key.

In Timeline, enter key seconds and press Add/Update key to store Camera-tab
fields. Keys are sorted, with up to 512 unique times. Updating the same time
replaces its key. Go to selected key seeks and fills that pose into camera fields
for editing. Delete key removes it. Each destination key offers Smooth, Linear
or Cut. Smooth uses smoothstep, Linear moves at constant interpolation speed,
and Cut holds the previous shot until the destination key. Switching perspective/orthographic
projection is a cut. Clip/aspect changes use the previous key until the next
key. Camera keys do not yet have spline/path or custom Bezier controls; model
keys have their separate Bezier controls described above.

To retime an existing camera shot, select its key in the list, enter the new
seconds, then press Move selected key. Copy selected key duplicates that stored
shot at the entered time. Both preserve the stored pose, roll, lens and easing;
they do not read the current camera fields or easing selector. A destination
within 0.0001 s of an existing key is rejected instead of overwriting it. Move
keeps key count constant; Copy respects the 512-key limit. Each successful action
is one saved Undo operation. Use Add/Update key when replacing a pose instead.
Retiming changes neighbouring camera segments only; model/effect timing is not
shifted. Terminal keys at project duration are allowed, although the preview
seeks to the last available frame before the end. Phone layout still needs checks.

Camera range moves or copies all stored camera keys between Range start and
Range end, including both endpoints. Type the endpoints or use Start/End =
selected key. Shift by seconds is signed: +2 moves later, -2 moves earlier.
Move camera range vacates the selected source times before checking the result;
Copy camera range retains every original key. Gaps, poses, roll/up, lens, easing
and legacy cut metadata are preserved. A single-time range selects one key.

Every resulting key must stay between zero and project duration (terminal keys
are allowed). Keys within 0.0001 seconds of each other and copies exceeding 512
keys reject the entire operation. A zero-offset Move is a no-op; zero-offset
Copy collides and is rejected. Successful changes persist as one Undo/Redo step
and survive Save Copy/reimport. The selected shot follows its moved/copied time
when it belongs to the range. Range fields stay as entered for the next action.
Camera fields are not sampled, and model/effect timing is not shifted. Adjacent
camera interpolation segments can change when a range moves across other keys.

Follow selected mesh replaces the editor camera track with a fixed camera offset
following the selected node's world bounds centre. With a whole model selected,
its first loaded mesh is used. This follows node/rig transforms, with approximate
mesh bounds rather than skinned-vertex bounds. It does not add camera collision,
look-ahead or a smoothing spring. Stop follow captures the current followed view as a fixed shot; Restore authored
camera returns the original authored camera. Hidden/unloaded targets hold the
base shot instead of inventing a position.

Camera validation retains finite XYZ limits ±10000 m, target distance at least
0.01 m, vertical FOV 2–178 degrees and ortho height 0 or 0.01–1000 m. Captured up
must not be parallel to view direction. Navigation can clamp pitch and distance;
use numeric editing for supported views outside the navigation defaults.

## Timeline tracks

The scrub bar selects a time on release and Play/Pause previews the project.
The time display reflects the actual displayed frame. Seeking can replay water
and rigid-body simulation, so late times may take longer.

Start/End jump to the first/last exportable frame. −1 frame and +1 frame step
at the selected preview FPS; frame numbers in the display start at 1. Previous
camera key and Next camera key select/load a stored editor key and seek to its
displayed frame. A key between frame times maps to the preceding frame, while
its original time remains in the key field. Keys in the same displayed frame
are skipped by these navigation buttons; use the key list to inspect each one.
Terminal keys at duration map to the last frame. At either end the controls
remain bounded. They pause playback and cancel rendered drafts like other seeks.

Read model times fills the currently selected whole model's visibility From,
Until and animation start. Apply model times saves all three. Visibility Until
is exclusive. Animation start offsets the existing project-wide GLB clip; this
is not per-model clip selection, blending or IK. A node inherits its model's
visibility window. Read effect fills an existing physics.emitters particle VFX
track. Apply effect changes its start/end and enable state. Muting skips emission
without renumbering tracks. The panel does not create new emitters or schedule
water-contact events, particle-water flow, audio or subtitles.

Restore model times removes the selected whole model's editor visibility and
animation-start override. Restore selected effect removes only the selected
particle emitter's editor time/enable override, including a mute. The source
configuration then supplies those values/count again. Neither action changes
other tracks, transforms or camera keys, and each can be undone/redone after
saving. A track with no override is left unchanged without adding history.
After a restore the numeric fields clear; wait for the preview reload then use
Read model times or Read effect to inspect the authored values. This also works
on a reimported Save Copy: authored means the source JSON, not the session's
starting sidecar. Discard session has different scope and restores all edits to
their state when the editor session opened.

## Saving, compatibility and physical scope

The app's private imported working folder stores scene_edits.json. Save Copy
creates a new named project folder with all original assets, external textures,
custom shaders and this layer. Existing destination names are rejected. Reimport
replaces the private working copy, so Save Copy before reimporting. Selection
highlight, handles, snapshots and transient live-draft flags are preview-only.
They are never written into a final MP4. Export starts its own clean session.

Version 1 sidecars remain readable. The optional fields nodes, camera_track,
follow, effects and per-object timing require Prism 2.0 for their behaviour.
Older app versions can ignore these additions and produce a different video.
Camera capture adds optional up/near/far/aspect to camera/key objects. Objects
continue to store source_index/copy_id/visible/transform, with optional timing.
Prism 2.1 adds optional `easing` values `smooth`, `linear` and `cut` to camera
keys; missing values and older `cut` booleans remain compatible. No arbitrary
asset paths are added by the editor.

## Physics-aware editing (2.12)

New edit layers enable Physics follows edits. Existing layers keep legacy
physics dimensions; enable the checkbox and press Apply physics mode to migrate
explicitly. Undo restores the previous mode. Existing projects/GLBs can be used
without replacement files. Save Copy stores optional `physics_linked` and
`physics_links` fields in the version-1 edit layer; older app versions ignore
these fields and can produce different physics.

Configured rigid bodies automatically follow matching model/node edits in linked
mode. Optional source `rigid_bodies[].model_id` scopes the node name to a model;
without it the existing matching-node-name behaviour remains. Linked release
pose is sampled at the exact handoff with ancestor/node/group offsets included.
Body buoyancy radius, collision radius, capsule half-length and axis derive from
the editor delta relative to the original pose. Source dimensions are already
world metres: authoring/model scale is not applied twice. Each instance/copy
caches its own derived settings, never mutating shared source physics. Apply,
Undo/Redo, rewind and export rebuild from the source, avoiding cumulative scale.
A released body subsequently moves under simulation.

Link physics item to selected model lists configured bodies/static colliders.
The selected model owns the link even when the current selection is a mesh node;
a body keeps its configured node name, and a node collider keeps its configured
node. The target must contain that name. A source-model link includes its editor
copies; select a copy for an exclusive binding. Restore source physics binding
removes the override. Binding replaces the scope of that physics row, not a new
collider/body. Stable source/copy keys survive model-index changes. Removing an
editor copy also removes its exclusive bindings in the same Undo step. Existing
unbound manual world colliders must be explicitly bound to follow model edits.
No new collider/body geometry is authored by this control.

Manual static boxes/spheres transform their original world centre and padded
size through the edit delta. Source `static_colliders[].model_id` may now be used
without `node` to bind a manual proxy. Existing model+node colliders derive bounds
from static unskinned/unmorphed mesh geometry, including editor transforms and
scaled padding. Optional `from_node_bounds:false` retains manual world dimensions
for a model+node link, transformed only by the editor delta at that sample.
Unbound manual world proxies retain their authored placement. Hide/timing omits
linked model instances from collision participation.

Nonuniform resize uses conservative enclosing spheres/capsules, not ellipsoids;
rotated boxes stay enclosing world AABBs. Source node-bound spheres enclose the
whole evaluated box. Capsule endpoints follow transformed length/direction while
the round radius uses a conservative maximum stretch. Invalid, singular,
mirrored or sheared body release TRS reports an error. Effective body collision
radius below the solver minimum of 0.001 m is rejected instead of inflated. Ambiguous/missing scoped
body names and multiple bodies assigned to the same node are rejected in linked
mode. Expanded active static proxies are limited to 256; source body/collider
lists are each limited to 256. Physics status lists resolved static centre/size
and detached body collision radius/half-length (up to 256 body instances).

Body-link options can additionally move/resize its floor/container or transform
initial velocity/spin. Defaults preserve world environment and motion. Source
JSON can opt in with `editor_link_environment` / `editor_link_motion`; sidecar
body bindings use optional `environment` / `motion` booleans. Floor linking
rejects a tilted plane; rotated containers conservatively use world AABBs.
Gravity, density and material settings stay authored. Buoyancy and water markers
remain explicit opt-ins. Lights, emitters, spring-bone parameters, joint/soft-body
physics and arbitrary mesh collision shapes are outside this milestone.

Live drag shows visual geometry only. Apply transform/group commits offsets and
replays physics in a clean preview. Inspect after Apply and check export on the
phone. World/local axes and all shared pivots use the same committed path.
Static node scale stays positive, 0.001–1000. Whole-model offsets remain additive
around the imported origin; static node editing does not edit bones.

## Validation and remaining limits

2.12 follows the user's no-tests instruction: Android Kotlin compilation and
host C++ syntax checks only, with diff/source review. No runtime scene or render
checks were run. Phone layout, mode/binding dialogs, collisions, group/copy
replay, Undo/Redo and MediaCodec export need on-device review. A syntax check
is not an Android NDK/APK link.


Historical pre-2.10 test coverage (not rerun for 2.12): EditorSuiteTest covers captured roll/lens serialization, node history, pure
(non-persistent) drafts, model/effect/follow history, key ordering/replacement and
invalid-state rollback, touch camera math and transform snapping, alongside the
existing editor/navigation/slider tests. Native configuration tests cover
smooth/linear/cut tracks, lens/up, node identity inputs,
model/effect timing, muting and draft isolation. The native/GLES suite exercises
captured-view image preservation, node transforms/hiding, cached live transforms,
tracking, camera interpolation and VFX mute through the actual renderer.

Android Kotlin compilation and JNI C++ syntax are checked locally. Device multi-touch
accuracy, rotation rings, scrolling, large fonts, TalkBack, memory/latency and
MediaCodec export still require the installed phone APK. Mesa image checks are
correctness checks, not Adreno performance claims. This is an integrated basic
editor, not a production DCC editor. GPU driver/runtime picking validation, editable skin/bones,
node duplication, authored GLB pivots, shear editing, camera Bezier easing, camera path
curves and full audio/animation/VFX creation tracks remain future work.

