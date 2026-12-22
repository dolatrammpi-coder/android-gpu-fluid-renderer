# VFX Animation & Model Linking — Prism 2.18.0 (32)

**2.20.0** · [World trails, life curves and triangle collisions](studio_tools.md)

Objects selection supplies the target for VFX → Link selected model / mesh.
The link is a draft until Apply emitter. Offset is local metres, Rotation is
XYZ Euler degrees. Position is retained for later Detach but ignored while
linked. Offset is applied before local rotation; inherited model/node scale
affects origins/velocity but not sprite size. Node links use node index + name,
including skinned mesh-node frames (not individual deformed triangles/bones).
Model links use model root transforms; choose the body's mesh node for physics.

By default the current evaluated target frame moves all particles, including
particles already alive. Enable World trail to sample the birth pose. Gravity,
horizontal floor and smoke curl remain world-space. Hidden/unloaded targets
suppress their system; changed/missing node identity suppresses it until relinked.
Detach uses the retained world Position fields rather than converting the
current linked position; preview and adjust Position before Apply.

VFX keys use absolute project seconds, independent of emission Start/End. Select
Timeline time (or Preview Go) and return to VFX, or enter key seconds directly.
Set particle Color, Size, Velocity and key Intensity, then Add/update VFX key.
Matching float project time updates that key atomically. Read selected fills
the fields/time/intensity; edit and Add/update to commit it into the draft.
Delete selected or Clear removes keys. Apply emitter persists the whole draft;
Preview/Play uses it without saving. Cancel/Undo of draft resets the form.
Read key changes form fields and therefore must be applied/cancelled afterwards.

All channels use linear interpolation and endpoint hold. At least one key
replaces the corresponding base channels; no keys uses the base parameters.
Color/size evaluate at current render time, affecting existing particles.
Initial velocity and emission intensity evaluate at particle birth time.
Intensity is 0–1 deterministic thinning of Count, not particles/second; zero
stops births without hiding existing particles. Emitter Enable=false hides the
whole system. Use Color alpha to animate a whole-system fade. Preserved stable
emitter/particle seeds make repeated seeks deterministic.

Optional full emitter fields in version-1 scene_edits.json:

- `attachment`: `model_key` (source:N/copy:ID), `node` (-1 model, else mesh node),
  `name`, `offset` XYZ and `rotation_deg` XYZ. Vectors are finite ±1e6.
- `keys`: up to 128 rows, strictly increasing float-distinct `time` within the
  project; each has `color` RGBA, `size`, `velocity` XYZ and `intensity` 0–1.
  Channel bounds match the VFX base editor. Omitted keys/link retain old behavior.

Undo/Redo/Discard, duplicate emitter and Save Copy/reimport preserve both fields.
Duplicate emitter retains its link and keys but receives a new particle seed.
Timing-only restore retains them; full authored restore removes the overrides.
Removing a linked model copy is blocked by session validation until detach; its
Undo state stays intact. Model duplication does not duplicate attached emitters.

No new JNI/dependency/source scene is required. Preview and export use the same
analytic evaluator and current scene matrices. Validation is compile/diff only;
no tests or rendered-frame checks were run by request. APK/NDK linking, phone
UI/attachment/animation behavior, history/reimport and MP4 export need device
validation. Prior test passes do not establish this release's correctness.
