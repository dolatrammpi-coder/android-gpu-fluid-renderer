# Prism upgrade progress

## Current release

Prism 1.6.0, versionCode 7 adds the first model editor. Source repository is
dolatrammpi-coder/android-gpu-fluid-renderer, branch feat/prism-render-studio.
The release has numeric transforms, selection highlight, hide/show, duplicate,
50-step undo/redo, preview-time inspection and saving a complete new folder.
Edits are an independent scene_edits.json layer in the imported working copy.

The editor handles whole model entries, including their GLB animation/camera.
Internal node/bone editing, transform gizmos and a full timeline remain future
work. Source folders stay unchanged. Manual world-space physics dimensions,
lights and emitters are preserved. Save Copy needs a phone check with its actual
Storage Access Framework provider. See scene_editor.md.

## Roadmap direction

The saved full roadmap is Prism_App_Upgrade_Roadmap_Hindi.md. It has 15 areas.
Collision, wave interaction, water geometry, wet materials and editor foundations
have partial implementations. Rendering and diagnostics have targeted fixes.
No whole area should be treated as finished.

Next useful work is camera editing, then timeline controls. Continue with
model selection/pivots and editor reliability when tests or user feedback reveal
issues. Other areas include lighting/shadows, animation clips and IK, VFX,
performance, reliable export, audio/captions and project diagnostics.

## Ongoing work requested by the user

Continue app upgrades from the roadmap and raise versionName and versionCode
when shipping a validated change. Preserve other contributors' work and use
the same Prism feature branch and application package. Report the commit and
test results in Hindi. The user checks GitHub builds and downloads artifacts.

Do not create or deliver new scene projects, GLB assets, ZIP packages or phone
test folders unless the user asks. App source, documentation and necessary
temporary automated-test data remain part of implementation. Keep a concise
record here of later shipped changes and outstanding limitations.
