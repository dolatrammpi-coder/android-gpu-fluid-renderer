#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
build_dir="$(mktemp -d)"
trap 'rm -rf "$build_dir"' EXIT
python3 tests/generate_smoke_projects.py "$build_dir/fixtures"
renderer=app/src/main/cpp
c++ -std=c++17 -O1 -DGLM_FORCE_DEPTH_ZERO_TO_ONE -DTINYGLTF_NO_FS -DTINYGLTF_NO_STB_IMAGE_WRITE     -I "$renderer" -I "$renderer/third_party/glm" -I "$renderer/third_party/tinygltf" -I ios/PrismIOS     ios/tests/SceneSmoke.cpp ios/PrismIOS/PrismScene.cpp "$renderer/ProjectConfig.cpp" -o "$build_dir/scene-test"
"$build_dir/scene-test" "$build_dir/fixtures"
