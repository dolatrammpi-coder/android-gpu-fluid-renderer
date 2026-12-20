#include "ProjectConfig.h"
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>

namespace fs = std::filesystem;
static void write(const fs::path& root, const std::string& name, const std::string& text = "x") {
    fs::create_directories((root / name).parent_path());
    std::ofstream(root / name) << text;
}
static bool near(float a, float b) { return std::abs(a-b) < 1e-5f; }
int main(int argc, char** argv) {
    char temp[] = "/tmp/fluid-config-XXXXXX";
    fs::path dir = mkdtemp(temp);
    write(dir, "assets/scene.glb"); write(dir, "env/ibl.ktx"); write(dir, "env/sky.ktx");
    write(dir, "project.json", R"({"version":1,"renderAsset":"assets/scene.glb","output":{"width":720,"fps":30,"seconds":60,"profile":2},"environment":{"ibl":"env/ibl.ktx","sky":"env/sky.ktx"}})");
    ProjectConfig cfg;
    assert(cfg.loadFromDirectory(dir.string()));
    assert(!cfg.fluidEnabled && cfg.useEmbeddedCamera);
    assert(cfg.models.size() == 1 && cfg.defaultHeight == 1280 && cfg.totalFrames == 1800);
    assert(cfg.iblPath == (dir/"env/ibl.ktx").string());
    assert(cfg.loadFromDirectory(dir.string()) && cfg.models.size() == 1); // repeat import resets state

    write(dir, "fluid/emitter.json", R"({"direction":[1,-0.2,0]})");
    write(dir, "fluid/simulation.json", R"({"quality_presets":{"MEDIUM":{"primary_particles":14000,"secondary_splash_particles":3500,"fluid_buffer_scale":1.0}}})");
    write(dir, "fluid/collision.json", "{}");
    write(dir, "fluid/wetness.json", R"({"resolution":[256,256]})");
    write(dir, "water-timeline.json", R"({"emitter_keyframes":[{"time":1,"active":true,"flow_scale":1},{"time":0,"active":false,"flow_scale":0}]})");
    write(dir, "project.json", R"({"renderAsset":"assets/scene.glb","output":{"width":1080,"fps":24,"seconds":60},"water":{"enabled":true,"start_seconds":42,"end_seconds":54,"timeline":"water-timeline.json","disable_baked_nodes":["BakedJet"],"terrain_nodes":["Soil"]}})");
    assert(cfg.loadFromDirectory(dir.string()));
    assert(cfg.fluidEnabled && near(cfg.fluidTimeOffsetSec, 42) && cfg.totalFrames == 1440);
    assert(cfg.defaultHeight == 1920 && cfg.models[0].disabledNodeNames[0] == "BakedJet");
    assert(cfg.models[0].wetTerrainNodeNames[0] == "Soil");
    assert(cfg.presetMedium.primaryParticles == 14000 && cfg.presetMedium.splashParticles == 3500);
    bool active; float flow;
    cfg.evaluateEmitter(.75f, active, flow); assert(!active && near(flow, 0));
    cfg.evaluateEmitter(1, active, flow); assert(active && near(flow, 1));
    cfg.evaluateEmitter(12, active, flow); assert(!active && near(flow, 0));

    write(dir, "project.json", R"({"renderAsset":"../escape.glb"})");
    assert(!cfg.loadFromDirectory(dir.string()) && !cfg.getLastError().empty());
    write(dir, "project.json", R"({"renderAsset":"assets/scene.glb","output":{"width":"oops"}})");
    assert(!cfg.loadFromDirectory(dir.string())); // must return an error under JSON_NOEXCEPTION
    write(dir, "project.json", R"({"renderAsset":"missing.glb"})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "project.json", R"({"renderAsset":"assets/scene.glb","water":{"enabled":"true"}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    fs::remove(dir / "project.json");
    write(dir, "manifest.json", R"({"project_name":"Water","output_defaults":{"width":720,"height":1280,"fps":30,"duration_seconds":5},"entry_files":{"scene":"scene.json","timeline":"timeline.json"}})");
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb","transform":{"position":[1,2,3],"rotation_deg":[0,90,0],"scale":[1,1,1]}}]})");
    write(dir, "timeline.json", R"({"duration_seconds":11,"fps":30,"total_frames":330})");
    assert(cfg.loadFromDirectory(dir.string()));
    assert(cfg.fluidEnabled && !cfg.useEmbeddedCamera && cfg.totalFrames == 330);
    assert(near(cfg.models[0].modelTransform[3].x, 1));
    auto transformed = cfg.models[0].modelTransform * glm::vec4(0,0,1,1);
    assert(near(transformed.x, 2) && near(transformed.y, 2) && near(transformed.z, 3));
    write(dir, "fluid/simulation.json", R"({"grid_cell_size_m":0})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "fluid/simulation.json", "{}");
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"rigid_bodies":[{"node":"Wood","radius":0.4,"buoyancy":{"enabled":true,"density_kg_m3":450,"water_density_kg_m3":1000,"linear_drag":2,"drag_coefficient":0.9,"angular_drag":3}}]}})");
    assert(cfg.loadFromDirectory(dir.string()));
    assert(cfg.rigidBodies.size() == 1 && cfg.rigidBodies[0].buoyancyEnabled);
    assert(near(cfg.rigidBodies[0].densityKgM3, 450));
    assert(near(cfg.rigidBodies[0].waterLinearDrag, 2) && near(cfg.rigidBodies[0].waterDragCoefficient, .9f));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"rigid_bodies":[{"node":"Wood","buoyancy":{"enabled":true,"density_kg_m3":0}}]}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"rigid_bodies":[{"node":"Wood","buoyancy":{"enabled":true,"linear_drag":-1}}]}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"water_waves":{"amplitude_m":0.1,"wavelength_m":3.5,"direction":[1,0,0],"speed_scale":0.7},"rigid_bodies":[{"node":"Wood","buoyancy":{"enabled":true,"wave_follow":false,"surface_effects":false,"wave_tilt_strength":0.5}}]}})");
    assert(cfg.loadFromDirectory(dir.string()));
    assert(near(cfg.waterWaves.amplitude,.1f) && near(cfg.waterWaves.speed,.7f));
    assert(!cfg.rigidBodies[0].waterEffects);
    assert(!cfg.rigidBodies[0].waveFollow && near(cfg.rigidBodies[0].waveTiltStrength,.5f));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"water_waves":{"wavelength_m":0}}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"water_waves":{"direction":[0,1,0]}}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"water_current":{"direction":[2,0,0],"speed_m_s":0.4}}})");
    assert(cfg.loadFromDirectory(dir.string()));
    assert(near(cfg.waterCurrent.velocity().x,.4f) && near(cfg.waterCurrent.velocity().z,0));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"water_current":{"speed_m_s":-1}}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"water_current":{"direction":[0,1,0]}}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "scene.json", R"({"models":[{"id":"scene","path":"assets/scene.glb"}],"physics":{"static_colliders":[{"shape":"box","center":[1,0,0],"half_extents":[0.1,1,2]},{"shape":"sphere","model_id":"scene","node":"Rock"}],"rigid_bodies":[{"node":"Wood","collision":{"shape":"capsule","radius_m":0.15,"half_length_m":0.65,"axis":[1,0,0]}}]}})");
    assert(cfg.loadFromDirectory(dir.string()));
    assert(cfg.staticColliders.size()==2 && cfg.staticColliders[1].nodeName=="Rock");
    assert(cfg.rigidBodies[0].collisionShape=="capsule" && near(cfg.rigidBodies[0].collisionHalfLength,.65f));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"static_colliders":[{"shape":"box","half_extents":[0,1,1]}]}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"static_colliders":[{"shape":"sphere","node":"Rock"}]}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    write(dir, "scene.json", R"({"models":[{"path":"assets/scene.glb"}],"physics":{"rigid_bodies":[{"node":"Wood","collision":{"shape":"capsule","radius_m":0}}]}})");
    assert(!cfg.loadFromDirectory(dir.string()));
    fs::remove_all(dir);
    for (int i = 1; i < argc; ++i) {
        if (!cfg.loadFromDirectory(argv[i])) { std::cerr << argv[i] << ": " << cfg.getLastError() << '\n'; return 1; }
        std::cout << "Loaded " << cfg.projectName << " (" << cfg.totalFrames << " frames, water=" << cfg.fluidEnabled << ")\n";
    }
    std::cout << "Project configuration regression checks passed\n";
}
