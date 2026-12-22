# Prism Control API + MCP — introduced in 2.19.0 (33)

**2.20.0** · [MCP paths and Termux material example](studio_tools.md)

2.19.1 adds [preview PNG screenshots and physics-state consistency](preview_png.md).

On the phone import a project, open Scene Editor and let preview load. Toggle
**Control API / MCP** ON. It listens on **127.0.0.1:8085**, without a token,
password, login, pairing or account. OFF/destroy closes the listener and sockets.
The listener is intentionally local to the phone; it does not bind Wi-Fi/mobile
interfaces. No server restart, root or Android permission prompt is needed.
Port conflicts are reported in the UI; no automatic alternate port is used.

Termux and Prism must run on the same Android device/profile. Android may kill
a background app; keep Prism alive (split-screen is useful). On pause the app
releases the GPU preview as before. Read/edit/history commands can still operate
while its Activity remains alive; resume Prism to render/evaluate new frames.
Preview catalog may be empty, stale, truncated, or from the last rendered time.
Always inspect `preview_ready`, `preview_status`, snapshot time and `draft`.

## Termux setup and commands

Install Python/curl in Termux and copy `tools/prismctl.py` from this repository:

```bash
pkg install python curl
python prismctl.py tools
python prismctl.py state > state.json
python prismctl.py select source:0
python prismctl.py object source:0 '{"translation":[1,0,0],"rotation_deg":[0,30,0],"scale":[1,1,1]}'
python prismctl.py camera '{"position":[0,2,6],"target":[0,1,0],"up":[0,1,0],"fov_deg":45,"ortho_height":0}'
python prismctl.py seek 2
python prismctl.py play
python prismctl.py pause
python prismctl.py undo
python prismctl.py redo
python prismctl.py log
python prismctl.py save-copy
```

`camera` deliberately removes saved camera_track/follow in the same Undo step.
`object` resolves source:N/copy:ID to the current array slot before editing.
For mesh selection: `select source:0 4 'Exact node name'`. Pick IDs/names from
state's layer/preview catalog. Copy IDs are stable; array positions can shift.
Plain `set`/`patch` applies exactly the supplied operations; they do not perform
model-copy reference cleanup. Use the phone model-copy controls for those edits,
or include all needed dependent changes in the same validated patch.

For lighting, preserve the saved tracks and local coordinates when editing a field.

```bash
python - <<'PY'
import json
s=json.load(open('state.json'))
l=s['layer'].get('lighting',s['snapshot']['lighting']['authored'])
l['sun_intensity']=2
l['sun_color']=[1,.75,.5]
json.dump(l,open('light.json','w'))
PY
python prismctl.py set /lighting @light.json
```

The CLI `set PATH JSON` adds/replaces an object member. It does not create missing
parent objects; set the whole `/lighting`, `/vfx`, etc. initially. Color/alpha,
local lights, shadows, VFX/link/keys, object/node transforms, physics links,
model/camera keys, clip settings/sequences all use their existing documented
version-1 edit-layer schemas. Read `scene_editor.md`, `lighting_editor.md`,
`vfx_editor.md`, `vfx_motion.md` and animation guides before composing overrides.
Existing source JSON/GLBs stay intact. Source-only renderer parameters that have
no editor override are readable in `source_configs` but are not writable here.

Batch camera motion (one Undo; adjust values to your scene):

```bash
cat > motion.json <<'JSON'
[{"op":"add","path":"/camera_track","value":[
 {"time":0,"position":[0,2,6],"target":[0,1,0],"up":[0,1,0],"fov_deg":45,"ortho_height":0,"easing":"smooth"},
 {"time":5,"position":[0,1.5,3],"target":[0,1,0],"up":[0,1,0],"fov_deg":45,"ortho_height":0,"easing":"linear"}
]}]
JSON
python prismctl.py validate @motion.json
python prismctl.py patch @motion.json
```

The example requires at least 5 seconds of project duration; clear an existing
follow setting in the same batch when replacing a follow camera. For VFX, copy a
full `settings` row from snapshot.vfx.emitters and supply `/vfx` with its emitters
array, preserving other rows. Source:N emitter keys refer to original emitter
slots, independently of source:N model keys. Read source `authored` rows when
restoring the emitter; removing its override restores its full authored state.

## HTTP contract

| Route | Purpose |
| --- | --- |
| GET /health | Server/version/port; works before project import |
| GET /v1/tools | Discover commands and JSON input schemas |
| GET /v1/state | Same result as scene.get |
| POST /v1/call | `{ "command":"scene.get", "arguments":{} }` |
| POST /mcp | Stateless Streamable HTTP JSON-RPC MCP |

```bash
curl -s http://127.0.0.1:8085/health
curl -s http://127.0.0.1:8085/v1/state
curl -s http://127.0.0.1:8085/v1/call -H 'Content-Type: application/json' \
  -d '{"command":"preview.seek","arguments":{"seconds":2}}'
```

| Command / MCP tool name | Arguments |
| --- | --- |
| scene.get | none |
| scene.patch / scene.validate | revision:string, ops:array |
| scene.select | model_key:string, optional node:integer/name:string |
| preview.screenshot | optional max_width/max_height integers; PNG + frame metadata |
| preview.seek | seconds:number within project |
| preview.play | playing:boolean |
| history.undo / history.redo | revision:string |
| project.save_copy | none; opens Android name/destination picker |
| server.log | none; last 100 command outcomes |

`scene.get` returns saved `layer`, evaluated `snapshot`, source config subset,
project/fps/duration, revision and preview status. State can be read with a draft
present, but mutations reject until the phone draft is applied/cancelled.
Commands reject during import/export. Writes compare the supplied revision with
the actual session document/project, including UI edits. A stale revision
requires a fresh read; no blind retries. CLI helpers obtain a fresh revision and
do not retry failed writes. When constructing ops from an older saved state, use
`call scene.patch` with that same state revision instead of the fresh-lease patch
helper, so stale array indices are rejected. Revision is a concurrency marker,
not authentication.

Patch supports JSON Pointer `~0`/`~1` and array indices/append `-`, with
add/replace/remove only (not the full RFC 6902 operation set). 1–256 ops, maximum
4 MiB request/layer; no arbitrary file access or shell execution. Patches affect
only the optional editor layer, not project version/source manifests. Kotlin
session validation and the native ProjectConfig parser both run before one
persist/history step. Validate is a dry run. Renderer/GLB runtime errors may
still occur later: successful save reports GPU reload pending, not render success.
Read status again after the phone preview renders. Previous shader and renderer
limitations remain. Save Copy requires the phone destination picker; no silent
video export, project import or arbitrary destination write is exposed.

REST application errors return `{ok:false,error:...}` (typically HTTP 200).
Malformed HTTP returns 400. Requests are serialized, queue bounded to eight,
headers to 16 KiB and socket reads to 10 seconds. Commands queued on a busy UI
cancel before starting after 15 seconds; already executing commands return their
actual outcome. A client disconnect can lose a successful response: re-read
state/revision before retrying. A timeout is not a rollback guarantee.

## MCP client configuration

For a client running in Termux with remote HTTP MCP support, configure server
URL `http://127.0.0.1:8085/mcp`, transport Streamable HTTP, no auth headers.
Configuration field names depend on the client. A client on another machine or
this ChatGPT workspace cannot reach your phone's localhost directly. There is
no public tunnel/ChatGPT connector installed by this release.

```bash
curl -s http://127.0.0.1:8085/mcp -H 'Content-Type: application/json' \
 -H 'Accept: application/json, text/event-stream' \
 -d '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"termux","version":"1"}}}'
curl -s http://127.0.0.1:8085/mcp -H 'Content-Type: application/json' \
 -d '{"jsonrpc":"2.0","method":"notifications/initialized"}'
curl -s http://127.0.0.1:8085/mcp -H 'Content-Type: application/json' \
 -d '{"jsonrpc":"2.0","id":2,"method":"tools/list"}'
curl -s http://127.0.0.1:8085/mcp -H 'Content-Type: application/json' \
 -d '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"scene.get","arguments":{}}}'
```

Protocol version 2025-11-25, JSON responses, no MCP session ID or server streams.
GET /mcp returns 405 as permitted for servers without an SSE listening stream.
Notifications return 202; initialize/ping/tools/list/tools/call supported.
Tools return structuredContent plus serialized text and isError for command
failures. No resources/prompts/subscriptions/tasks capabilities are advertised.
Browser Origin, if supplied, must be local; no CORS grant is supplied. No token,
login, secret storage or remote connection account is present.

## Validation

Per request, no tests, live API/MCP requests or rendered-frame checks were run.
Checks are Android Kotlin compilation, native validation-helper/config syntax,
Python client syntax and diff review. This is not a complete Android NDK/APK
link or MCP interoperability certification. Device port reachability, Termux,
background lifecycle, transactions, UI history/Save Copy and real MCP clients
still require phone validation.

## Fullscreen preview in 2.20.1

Use the Fullscreen preview button or send the following command while Prism is
foreground. The command opens the scene editor if needed and refuses drafts.
The preview fills the available display with aspect-preserving black margins.
MCP scene edits continue while controls are hidden. Back or the overlay button
returns to the editor. A new capture after layout uses the larger GPU surface.

```bash
python prismctl.py call preview.fullscreen '{"enabled":true}'
python prismctl.py call preview.fullscreen '{"enabled":false}'
```

Wait for scene.get preview_ready after resizing. Its preview_width and
preview_height describe the actual surface. This feature does not add an
independent fixed-resolution PNG renderer.

## Motion and 1080p capture in 2.21.0

See [joint constraints, authored contacts and capture commands](realistic_motion.md).
The preview.screenshot resolution argument accepts preview or 1080p.
