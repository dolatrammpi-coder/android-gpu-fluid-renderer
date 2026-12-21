# Prism 1.6.0 basic model editor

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

## Physics and camera scope

Node-derived static colliders follow model transforms and editor visibility.
Duplicates also receive matching node-derived collider entries with a unique
model ID. Named rigid-body configurations continue to apply to each matching
node in each model instance. Existing manual world-space collision shapes,
physics radii, floor heights, lights, emitters and authored camera tracks are
kept in their original units and positions. Scaling a visual model does not
automatically resize those physical dimensions. A camera inside a GLB moves
with that whole model when embedded-camera rendering is enabled.

## Edit layer format

Version 1 has an objects array. The first N rows correspond to the original N
model entries in source order. They have source_index and an empty copy_id.
Additional rows identify a source_index and a unique copy_id for a duplicate.
Rows have visible and transform with translation, rotation_deg and scale arrays.
The native loader validates the source indices, copy IDs, scale and collider
budget. The layer adds no arbitrary asset paths.

## Validation

SceneEditorSessionTest exercises transform history, hide/copy, undo/redo,
serialization, source preservation, malformed layers and copy naming.
The Android Kotlin sources are type-checked locally against Android framework
and AndroidX dependencies. Native config tests verify transform composition,
visibility, collision binding copies and invalid inputs. GLES image controls
check move/hide/copy and the preview highlight. Run the full native suite with
tests/run_native_tests.sh. Device interaction and SAF provider behaviour need
the installed APK on the phone.
