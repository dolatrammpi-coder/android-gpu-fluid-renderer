#include "PrismScene.hpp"
#include <cassert>
#include <iostream>

int main(int argc, char** argv) {
    assert(argc == 2);
    std::filesystem::path root(argv[1]);
    std::filesystem::path glb, project;
    for (const auto& item : std::filesystem::recursive_directory_iterator(root)) {
        if (item.path().extension() == ".glb") glb = item.path();
        if (item.path().filename() == "project.json") project = item.path().parent_path();
    }
    assert(!glb.empty() && !project.empty());
    std::string error;
    prismios::Scene raw;
    if (!raw.load(glb, error)) { std::cerr << error << '\n'; return 1; }
    assert(raw.config.defaultWidth == 1080 && raw.config.durationSec == 1.f);
    raw.sample(0);
    const auto first = raw.camera(9.f/16.f, 0).position;
    raw.sample(1);
    const auto last = raw.camera(9.f/16.f, 1).position;
    assert(glm::length(first - last) > 0.1f);
    bool sawSkin = false, sawMorph = false;
    for (const auto& asset : raw.assets) for (const auto& meshes : asset.meshes) for (const auto& mesh : meshes) {
        sawSkin |= mesh.hasSkin;
        sawMorph |= mesh.targetCount == 1;
    }
    assert(sawSkin && sawMorph);
    prismios::Scene packaged;
    if (!packaged.load(project, error)) { std::cerr << error << '\n'; return 1; }
    assert(packaged.project && !packaged.assets.empty());
    prismios::Scene missing;
    assert(!missing.load(root / "missing.glb", error) && !error.empty());
    std::cout << "iOS scene import, animation, cameras and rejection checks passed\n";
}
