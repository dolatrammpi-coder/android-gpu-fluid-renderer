# Prism 1.4.0 water geometry and wave-return comparison

The Roadmap item for a moving water surface now applies to horizontal, unskinned,
unmorphed water primitives with a shared wave field in Natural or Natural Pro.
The renderer refines the existing triangles and displaces vertices vertically
using the same signed impact height and ambient swell sampled by buoyancy.
The original GLB bytes stay intact. Water without a shared field retains the
previous shading path. Custom PBR shaders keep their own behaviour.

## Quality and limits

Preview refinement has an 8,192-vertex budget per primitive. Export has a
32,768-vertex budget. An edge has at most 128 subdivisions. Existing dense
meshes are preserved. Each original face is subdivided with the same count,
keeping holes, winding, UVs and boundaries. This mesh budget changes rendering
detail. The physical water grid and its 120 Hz clock stay identical between
preview and export.

Sculpted, vertical, skinned or morphed water uses its authored geometry.
Fitted shorelines receive a refined generated surface with displacement tapered
to zero in shallow water. Refraction does not add the height twice.
The surface remains a height field. Breaking crests, overhangs, droplet
collisions and a volumetric fluid solver are outside this implementation.

To keep the water geometry flat while retaining wave shading and body response,
set this field inside the existing physics block.

```json
{"water_waves":{"geometry_enabled":false}}
```

## Isolated phone test

Generate a project directly in phone storage with the standard-library script.
Use a fresh destination. It refuses to overwrite an existing folder.

```bash
python tests/generate_reflected_wave_test.py /storage/emulated/0/CodedShorts3D/projects/Prism_Wave_Return_Closed
```

Use --variant open, --variant no_response or --variant flat and distinct folder
names for comparisons. The --suite option builds closed/open/no_response/flat
subfolders for native testing with bundled shaders. --check verifies the
manifest, timeline and the five generated GLBs.

| Variant | Controlled change |
| --- | --- |
| closed | Full-width wall, one descending source, responsive amber receiver |
| open | Invisible wall proxy raised above water, visible geometry unchanged |
| no_response | Receiver's wave following disabled, water field unchanged |
| flat | Vertex displacement disabled, water and body physics unchanged |

The source enters once near 0.9 seconds. Watch the first wave, then the returning
wave over the next few seconds. The receiver has no current or initial velocity,
and it does not emit its own waves. Its initial collision extent is separated
from the wall. The wall spans the entire water patch, so waves cannot travel
around its ends. The bed extends beyond the camera view to remove the old
rectangular bed-edge colour boundary.

The fixed oblique camera and 1080x1920 output show both crest height and receiver
movement. Default output is 10 seconds at 120 FPS. Use the same FPS, look and
resolution when comparing the variants.

## Validation

A mesh regression checks the vertex budget, triangle area/winding, UV
interpolation and sculpted-water fallback. A transform-feedback test runs the
actual bundled vertex shader, comparing height against the shared ambient wave
equation and a known texture height, including shore taper and the disabled
control. GLES image controls compare the closed and raised wall, receiver
response and flat surface with the same camera and source. The existing clock,
collision, material and wave tests continue to run in tests/run_native_tests.sh.
