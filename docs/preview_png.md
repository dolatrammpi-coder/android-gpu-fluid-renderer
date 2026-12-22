# Physics state consistency and preview PNG — Prism 2.19.1 (34)

## Linked physics mismatch

A new SceneEditorSession supplied `physics_linked:true` in memory, while the
native configuration loader read no scene_edits.json and defaulted to false.
The initial default layer was not persisted until a later edit. Opening the
editor did not require a reload, so the already-ready original preview could
continue with false. This explains the observed true/false split without a
reporting error in the native physics catalog.

New sessions now persist their default working layer immediately, before the
first editor preview reload. Opening/reopening the editor forces a configuration
reload and clears the old snapshot. This does not create an Undo step or modify
original source GLBs/manifests; it creates scene_edits.json in the imported
working copy. Existing saved layers retain their authored flag; older layers
with no flag still use legacy false, without automatic migration to true.

Snapshots publish render revision/epoch/draft metadata only while their source
revision is still current. `scene.get` exposes `snapshot_current`,
`physics_linked_expected`, `physics_linked_rendered`, and
`physics_linked_consistent` (null until a current saved-state frame is available).
`preview_ready` now requires a current saved-state snapshot, not just an old
successfully loaded renderer. A mismatching real frame remains visible as false;
the report never rewrites the native `linked` value to match the editor.

## PNG capture

Open Scene Editor, wait for ready preview and apply/cancel any draft. Keep Prism
resumed (remote Termux commands do not require opening the Termux UI). Use
**Save preview PNG / फोटो सहेजें** to capture and choose an Android document
location. Cancelling the picker leaves no saved PNG. Source project files and
edit history are not changed; playback pauses at the current frame.

Termux client:

```bash
python prismctl.py screenshot preview.png
```

The client refuses to overwrite an existing file. It prints metadata and saves
PNG bytes decoded from the API response. `screenshot` is the only CLI helper
that writes this capture locally; arbitrary filename paths are handled by
Termux itself, not by an Android app filesystem API.

HTTP command (same /v1/call route as other controls):

```json
{"command":"preview.screenshot","arguments":{"max_width":1024,"max_height":1024}}
```

MCP call:

```json
{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"preview.screenshot","arguments":{}}}
```

REST returns `png_base64`, `mime_type:image/png`, width/height, source dimensions,
project, frame, seconds, render_revision and that rendered frame's snapshot.
MCP returns actual image/png image content plus text/structured metadata, without
duplicating the base64 in structuredContent. This lets an image-capable MCP
client show the visual preview directly. GET /v1/tools and tools/list discover
the new command. Port remains 127.0.0.1:8085 with no token/login.

The screenshot reads the final default framebuffer after rendering, before its
buffer swap, on the GLES thread. It restores the read framebuffer binding,
flips OpenGL's bottom-up rows, converts RGBA to Android ARGB and compresses PNG
off the GL/UI threads. It captures the GPU scene at the reported frame, including
any native rendered overlays, not Android buttons or Java handle overlays.
This is a preview screenshot, not a full export-resolution render.

Default output fits within 1024×1024, preserves aspect ratio and never upscales.
Optional integer bounds are 64–2048 each. Source surfaces above 4 megapixels or
PNG data above 8 MiB return errors; reduce preview/output bounds. Only one capture
pipeline runs at once. Capture rejects drafts, import/export, unavailable/paused
preview, or changed project/revision while queued. It pauses playback and asks
for a newly rendered frame. If backgrounded before capture, it fails; an already
captured frame may finish encoding with its original metadata.

The API waits up to 30 seconds; on timeout it cancels its own queued capture.
Encoding already in progress may finish, but the response is discarded. GPU
errors, encoder failures and lifecycle failures report ok:false. In the phone
UI, a foreground capture opens the Android PNG destination picker; if the app
pauses before completion, retry when resumed. No capture is silently written
into the scene directory, shared storage or Library.

## Validation

No tests, live scene mutation, screenshot requests or rendered-frame checks
were run, per request. Checks use Android Kotlin compilation, Python client
syntax and diff review. Existing draft/restore test assertions now check the unchanged persisted baseline
instead of expecting an absent sidecar; those tests were not executed.
Existing native renderer code is unchanged in this
release. Phone validation of initial-layer reload/legacy layers, PNG orientation,
color/alpha, exact frame matching, lifecycle/errors, SAF saving and real MCP
image clients remains pending. No complete Android APK/NDK link is claimed.

## 2.21.0 full-resolution mode

Use resolution 1080p on preview.screenshot or the Save 1080p PNG button.
It redraws the current scene into a 1080×1920 or 1920×1080 target, independent
of the displayed preview size. Default preview mode follows the earlier rules.
[Capture details](realistic_motion.md) describe memory and device limits.
