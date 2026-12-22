# Lighting & Shadows Editor — Prism 2.16.0 (30)

**2.20.0** · [Keyframes, attachments, lamp handles, shadow coverage and HDR/KTX](studio_tools.md)

Open Scene Editor → Lighting. The tab strip scrolls horizontally on narrow
screens. The existing preview and shared edit-history/Save Copy workflow remain.
Wait for a loaded preview so the panel can capture source lighting. No new GLB
or scene package is needed. Older source environment fields remain supported.

## Sun, exposure and shadows

Edit Sun direction XYZ, linear/HDR RGB, intensity and exposure. Sun direction
points from the surface towards the sun; a nonzero vector is required and is
normalized on save. Daylight/Warm sunset fill sun/exposure fields; they retain
local lights and shadow settings. Intensity/RGB allow 0–1000000, exposure
0.001–1000000; practical artistic values are much smaller.

Sun shadows enabled toggles the existing GLB directional shadow pass. Off skips
shadow rendering/receiving; it does not free the allocated map. Softness is the
PCF sample-radius multiplier in map texels: 0 is a hard center comparison, 1
retains the old 3×3 filter footprint, range 0–8. The map remains 2048×2048 and
positive softness uses nine taps; large radii can show sparse sampling.

Minimum bias (default 0.0008) and slope bias (default 0.0028) are normalized
light-depth offsets, each 0–0.05. The comparison uses
`max(slopeBias * (1 - NdotL), minimumBias)`. Increase carefully for acne; too
much detaches shadows. Caster polygon offset remains the existing fixed value.
These are approximate shadow-map controls, not area-light ray tracing, new
cascades/contact shadows, point/spot shadow maps or a particle-fluid shadow
solver. Ambient occlusion/material shading can remain when cast shadows are off.

## Point and spot lights

Select a local light to edit position (world metres), RGB, intensity and range.
Add point light/Add spot light creates a detached form entry; Remove deletes the
selected form entry. Maximum four local lights. Spot direction points FROM the
light into the scene and cannot be zero; half angle is 1–89 degrees. Range is
0.001–1000000, intensity/RGB 0–1000000, positions ±1000000. Local fields are
disabled when no light is selected; spot direction/cone apply only to spots.
Switching lights retains the previous light's valid form fields. Invalid fields
must be fixed or cancelled before switching. These lights remain world-space;
model transforms/group edits do not attach them to objects. Add/remove/change
is saved only by Apply lighting, so an entire lighting setup is one Undo step.

## Preview, history and persistence

Auto preview debounces valid form changes by 250 ms. Invalid fields show a
message and leave the last valid preview intact. Preview lighting explicitly
sends the detached form without writing to disk/history. It uses the existing
live-layer path and cached scene resources; it does not disable geometry physics
or restart simulation. Existing repeated-frame physics rules still apply.

Apply lighting validates/normalizes values and saves one shared history entry.
The normal committed-edit path reloads/replays the preview. Undo/Redo/Discard,
Save Copy/reimport preserve the optional project-wide `lighting` sidecar object.
Copying/removing a model does not copy/remove scene lighting. Cancel lighting
draft, Undo-before-Apply, tab switching or closing an uncommitted preview return
to saved state; pending preview callbacks are cancelled. Unsaved field changes
protect Done/Save Copy through the editor's existing draft checks.

Restore authored lighting removes ONLY the lighting override; it restores the
source environment/current-style defaults, preserving geometry, camera, tracks,
physics and all other edits. Restore is itself undoable when an override existed.
HDRI/IBL/sky paths, fog and other environment settings are not part of this editor.
Lighting animation/keyframes, per-object light linking and light gizmos are not
included. This is project-wide lighting configuration, not a lighting sequencer.

## Source and sidecar configuration

Source `environment` now optionally accepts `shadows_enabled`, `shadow_softness`,
`shadow_bias` and `shadow_slope_bias`, with the same defaults/ranges above.
Existing sun/exposure/local_lights source fields retain their existing behaviour.

The version-1 scene_edits.json lighting override is a full snapshot. Merge this
object with the existing `version`, `objects` and other required sidecar data;
this fragment is not a complete source project or standalone editor layer:

```json
{
  "lighting": {
    "sun_direction": [0.52, 0.74, 0.42],
    "sun_color": [1, 0.96, 0.89],
    "sun_intensity": 3.4,
    "exposure": 1.05,
    "shadows_enabled": true,
    "shadow_softness": 1,
    "shadow_bias": 0.0008,
    "shadow_slope_bias": 0.0028,
    "local_lights": [
      {"type":"point","position":[0,2,0],"direction":[0,-1,0],"color":[1,1,1],"intensity":1,"range":10,"cone_degrees":35}
    ]
  }
}
```

Empty local_lights explicitly removes source local lights while the override is
active. Keep all nine lighting fields in an override; partial/malformed values
are rejected. Unknown resource paths cannot be injected through this object.
Older apps ignore the new optional lighting field and can render differently.

## Shader and device compatibility

The bundled PBR shader exposes the new PCF/bias uniforms. Editor status reports
GPU shadow-target readiness and missing sun/local/shadow/exposure uniforms; an
intentional custom shader can ignore controls. Restore authored values or update
that shader's supported uniforms as appropriate. Exposure is a global post-pass
control; the actual effect depends on that pass exposing uExposure.

Installing/importing with this APK refreshes app-managed _engine_ shaders through
the existing importer. For a retained old working copy, Save Copy before a source
reload, then reopen/import the saved project with the new APK. Preserve deliberate
custom shader files. New shading uniforms cannot change an old custom fragment
that ignores them. Source GLBs/materials remain unchanged.

Verification is compile-only at the user's instruction: Android Kotlin, host C++
syntax, bundled GLSL shader compile/link on Mesa and diff/source review. No test
suites or rendered-frame/runtime behaviour checks were run; the GLSL check only
compiles/links a program and draws no frames. This is not an Android NDK/APK link
or phone GPU validation. Check tab navigation, typing/auto-preview cancellation,
local-light switching, shadow toggles/acne/peter-panning, custom shaders,
history/Save Copy round trips and final MediaCodec output on the phone.
