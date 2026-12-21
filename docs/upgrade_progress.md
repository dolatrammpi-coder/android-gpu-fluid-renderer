# Prism upgrade progress

## Current release

Prism 1.7.0, versionCode 8 adds a fixed camera editor to the existing model
editor. Source repository is dolatrammpi-coder/android-gpu-fluid-renderer,
branch feat/prism-render-studio. Starting release was 1.6.0, versionCode 7,
commit f5a67f69e64c2deaa662ba5c6bb80d8f7c23cb19.

Scene Editor has Models and Camera tabs. Camera accepts world position, look-at
target, vertical FOV and orthographic height. Apply fixed camera sets one shot
for the entire video in preview and export. Restore authored camera recovers
embedded/JSON camera behaviour. Shared 50-step Undo/Redo, session discard,
working-copy persistence and Save Copy include the camera layer. Camera mode
clears model selection highlights. Existing camera focus/aperture tracks survive
an override, and existing model layers without a camera remain valid.

Camera values are validated in Kotlin and the native loader. Near-zero and
near-vertical directions are rejected. The initial fields are a default pose,
not a capture of the GLB camera. Touch orbit/pan/zoom, roll, keyframe editing,
easing and tracking remain future work. Existing near/far clip limits remain.
See scene_editor.md for controls and limits.

Validation covers six JVM editor tests, Android Kotlin type-checking, native
configuration and camera/DoF preservation tests, and the full native/GLES
regression suite. Image controls exercise the actual export renderer, compare
fixed and authored views, check camera panning and perspective framing, and
require exact restoration of the original embedded-camera image. These local
Mesa checks establish correctness, not Adreno performance. APK UI interaction,
MediaCodec export on the phone and actual SAF Save Copy provider behaviour
remain phone checks. No Actions/build monitoring or artifact download is needed.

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

Next useful camera work is capturing the evaluated preview view, then bounded
orbit/pan/zoom controls before camera keyframe and timeline editing. Preserve the
source camera track and shared edit history. Continue editor reliability fixes
when phone feedback or tests reveal issues. Other areas include lighting/shadows,
animation clips and IK, VFX, performance, export recovery, audio and diagnostics.

## Ongoing work requested by the user

Continue app upgrades from the roadmap and raise versionName and versionCode
when shipping a validated change. Preserve other contributors' work and use
the same Prism feature branch and separate application package. Report the
commit and test results in Hindi. The user checks GitHub builds and artifacts.

Do not create or deliver new scene projects, GLB assets, ZIP packages or phone
test folders unless the user asks. App source, documentation and necessary
private automated-test data remain part of implementation. Keep a concise
record here of later shipped changes and outstanding limitations.
