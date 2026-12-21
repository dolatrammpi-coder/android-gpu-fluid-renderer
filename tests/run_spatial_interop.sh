#!/usr/bin/env bash
set -euo pipefail
: "${RENDERER_TEST_BUILD:?Set native regression build directory}"
: "${PRISM_SPATIAL_TEST_CLASSPATH:?Set compiled test jar plus Kotlin stdlib and org.json jars}"
java -cp "$PRISM_SPATIAL_TEST_CLASSPATH" com.shivakashyap.prismrender.EditorSpatialInterop "$RENDERER_TEST_BUILD"
for node in -1 1; do
 for operation in origin_rotate centre_rotate custom_rotate centre_scale local_move; do
  name="spatial_${node}_$operation"
  PRISM_STYLE=0 PRISM_EDITOR_DUMP=1 LIBGL_ALWAYS_SOFTWARE=1 "$RENDERER_TEST_BUILD/smoke_gles" \
   "$RENDERER_TEST_BUILD/$name" "$RENDERER_TEST_BUILD/$name" .5
 done
done
python3 - "$RENDERER_TEST_BUILD" <<'PY'
from pathlib import Path
import json,sys
root=Path(sys.argv[1])
for node in (-1,1):
 for operation in ('origin_rotate','centre_rotate','custom_rotate','centre_scale','local_move'):
  name=f'spatial_{node}_{operation}'
  snapshot=json.loads((root/f'{name}_0.json').read_text())
  row=next(n for n in snapshot['nodes'] if n['model']==0 and n['node']==1)
  expected=json.loads((root/f'{name}_expected.json').read_text())['matrix']
  error=max(abs(a-b) for a,b in zip(row['world_matrix'],expected))
  assert error<2e-4,(name,error,row['world_matrix'],expected)
  print('PASS Kotlin sidecar -> native evaluated world transform',name,error)
PY
