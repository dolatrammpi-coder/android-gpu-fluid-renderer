# Prism scene and camera editor

Open a project, then tap Scene Editor. Each imported model entry is one object.
The list includes the project renderAsset as Scene root, followed by models in
their imported order. A single GLB can contain many meshes, characters and cameras.
They move together in this first editor. Individual node/bone editing and touch
gizmos are future work.

## Controls

- Select an object to highlight its visible geometry in preview.
- Enter XYZ position offsets in metres, rotation offsets in degrees and scale
  multipliers. Tap Apply transform once to apply the whole change.
- Rotation and scale use the imported model origin as pivot. Original matrices,
  GLB animation channels and mesh bytes remain intact.
- Hide/Show changes editor visibility. The original timeline visibility window
  still applies. Use Preview time and Go to inspect later shots.
- Duplicate creates an independent model entry referencing the same asset.
- Undo/Redo stores up to 50 operations during the current editing session.
- Discard this editing session returns to the state when the editor was opened.
- Done returns to the normal render controls with the working edits active.
- Save Copy asks for a new name and destination parent folder, then creates an
  unzipped project folder with all assets and the edit layer.

The preview reloads at the chosen timestamp after an edit. This reload also
replays physics from the beginning, so a model's initial placement and its later
physical pose can differ. Large projects can take time to reload. Duplicate
models currently load their own GPU resources.

## Saving and source preservation

Edits are stored in scene_edits.json inside the app's private imported working
copy. The original phone folder and source ZIP stay untouched. Save Copy copies
the complete project, including external textures and custom shaders, into a new
folder and gives its manifest the chosen project name. An existing destination
name is rejected. Importing/reloading another source replaces the working copy,
so use Save Copy to keep edits before reimporting.

The saved project remains compatible with Open Folder and exports with the same
edit layer. Selection highlight is preview-only. Export sessions start without
any selection. Custom shaders can override the preview highlight.

## Fixed camera controls in Prism 1.7.0

Open Scene Editor, then Camera. Enter camera position and look-at target XYZ in
world metres. Enter vertical FOV in degrees. Ortho height 0 uses perspective,
and a positive height uses orthographic framing in metres. Tap Apply fixed
camera to use that shot for the entire video, in both preview and MP4 export.
Model highlights are cleared while the Camera tab is selected.

The initial camera fields are a default pose. They do not capture the active
GLB camera or sample an authored camera track. An existing saved editor camera
does populate the fields. Use Restore authored camera to return to the original
embedded camera or JSON camera track. Both actions share the model editor's
50-step Undo/Redo and session discard. Save Copy includes the camera edit.

Camera edits use world Y as up. Coincident and near-vertical views are rejected
to avoid invalid view matrices. XYZ is limited to ±10000 m, target distance to
at least 0.01 m, FOV to 2–178 degrees, and nonzero ortho height to 0.01–1000 m.
The existing renderer clip range remains 0.05–200 m for perspective and
0.0005–200 m for orthographic. Large scenes can still be clipped. Numeric camera
placement does not add orbit gestures, roll, tracking or camera keyframe editing.
Authored focus/aperture animation is retained even while the shot is overridden.

## Camera navigation in Prism 1.8.0

Apply fixed camera first, then use the step buttons in the Camera tab. Each
button uses the visible numeric fields, including any numbers you just entered,
and immediately applies the result to preview and the saved edit layer. Undo
reverts the whole operation. No source camera is overwritten.

- Orbit left/right changes azimuth by 5 degrees about the look-at target.
- Orbit up/down changes elevation by 5 degrees, clamped to ±85 degrees.
- Pan moves camera and target together along view-relative right/up axes. The
  step is 5% of target distance for perspective or 5% of orthographic height.
- Zoom in multiplies perspective target distance or orthographic height by 0.9.
  Zoom out divides by 0.9. Perspective FOV stays constant. Orthographic camera
  position stays constant. Repeated zoom is bounded to 0.02–1000 m target distance
  or 0.01–1000 m orthographic height. Existing render clipping still applies.

Out-of-bounds results show an error and leave saved edits/history intact.
Buttons require an active fixed camera to avoid replacing an authored animated
camera accidentally. These are tap controls, with no drag/pinch gestures or
capture of the active GLB view. The fixed shot applies throughout the video.
Reloading preview replays physics, so allow time for larger scenes.

## Physics and camera scope

Node-derived static colliders follow model transforms and editor visibility.
Duplicates also receive matching node-derived collider entries with a unique
model ID. Named rigid-body configurations continue to apply to each matching
node in each model instance. Existing manual world-space collision shapes,
physics radii, floor heights, lights, emitters and authored camera tracks are
kept in their original units and positions. The fixed editor camera temporarily
takes priority over both embedded cameras and authored position/lens tracks.
Scaling a visual model does not
automatically resize those physical dimensions. A camera inside a GLB moves
with that whole model when embedded-camera rendering is enabled.

## Edit layer format

Version 1 has an objects array. The first N rows correspond to the original N
model entries in source order. They have source_index and an empty copy_id.
Additional rows identify a source_index and a unique copy_id for a duplicate.
Rows have visible and transform with translation, rotation_deg and scale arrays.
The native loader validates the source indices, copy IDs, scale and collider
budget. The layer adds no arbitrary asset paths.

Prism 1.7 adds an optional camera object with position and target XYZ arrays,
fov_deg and ortho_height. All four fields are required when enabled. A missing
or null camera restores authored camera behaviour. Existing 1.6 model edit layers
remain valid. Older app versions ignore the camera object, so use 1.7 or later
to render a project with camera edits. Source camera and cinema keys are retained.

## Validation

SceneEditorSessionTest exercises transform history, hide/copy, undo/redo,
serialization, source preservation, malformed layers and copy naming.
Camera checks include mixed model/camera history, reload, authored-camera
restore, invalid lens/direction input and failed-save rollback.
The Android Kotlin sources are type-checked locally against Android framework
and AndroidX dependencies. Native config tests verify transform composition,
visibility, collision binding copies and invalid inputs. GLES image controls
check move/hide/copy and the preview highlight. Camera image controls exercise
the export renderer,
verify the fixed shot replaces a GLB camera, distinguish panning and perspective
framing, and require an exact image match after restoring the authored camera.
Run the full native suite with
tests/run_native_tests.sh. Device interaction and SAF provider behaviour need
the installed APK on the phone.

CameraNavigationTest adds target/radius preservation, pole limits, view-relative
pan, perspective/orthographic zoom, navigation bounds and saved-history checks.


## Help and labels in Prism 1.8.1

Open Scene Editor / बदलाव करें. The persistent कैसे इस्तेमाल करें? / Help
button opens a scrollable Hindi explanation for the active Models or Camera
tab. Guidance includes the Y=1 m move example, scale values, whole-GLB scope,
copy overlap, preview replay and Save Copy before reimporting. XYZ labels remain
above each populated field, so the axis is visible while editing numbers.

The first Apply fixed camera asks whether to replace the authored view with a
fixed shot for the entire video. Cancel keeps the existing camera and history.
After a fixed camera is active, its adjustments apply normally. Restore authored
camera remains available. Discard also asks before resetting the session and
clearing its Undo/Redo history. Default camera fields still do not capture the
imported camera. The UI is partially bilingual, not fully localized.


## Drag value bars in Prism 1.9.0

Every model position/rotation/scale field and camera position/target/FOV/ortho
field has a drag bar below its number. Dragging updates the draft number to
three decimals. Tap Apply transform or Apply fixed camera to save the entire
edit and refresh preview as one undo operation. Dragging alone does not save or
reload physics. Apply before changing object, using other editor actions or
closing the editor if you want to retain the draft.

Bars show their current minimum and maximum. On release they recenter around
the new value, allowing repeated small drags over a large coordinate range.
Position and camera coordinate windows extend 5 m either side, model rotation
90 degrees either side, scale 1 either side, camera FOV up to 88 degrees either
side and ortho height 5 m either side, clipped to existing valid field bounds.
Scale stays positive and orthographic values snap past the invalid 0–0.01 gap.
A value of 0 for ortho remains perspective. Direct typing retains full numeric
precision; no rounding is done until the bar itself is used. Invalid text
disables that bar until a valid number is entered. Preview-time seeking still
uses its number field and Go button.

Existing camera direction and full transform validation still runs on Apply.
A bar does not turn whole-model editing into node picking or add live transform
gizmos. Touch handling in the scroll panel, large fonts and accessibility
interaction still need checks on the installed phone APK.
