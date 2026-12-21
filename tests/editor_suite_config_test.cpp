#include "ProjectConfig.h"
#include "json.hpp"
#include <filesystem>
#include <fstream>
#include <cassert>
#include <iostream>
#include <unistd.h>
using json=nlohmann::json;
int main(){
    char name[]="/tmp/prism-suite-XXXXXX";std::filesystem::path root=mkdtemp(name);
    std::ofstream(root/"scene.glb")<<"private fixture";
    const json project={{"version",1},{"renderAsset","scene.glb"},{"output",{{"seconds",2}}},
        {"physics",{{"emitters",json::array({{{"type","sparks"},{"count",30},{"start_time",0},{"end_time",1}}})}}}};
    std::ofstream(root/"project.json")<<project;
    json camera={{"position",{0,2,6}},{"target",{0,.5,0}},{"up",{1,0,0}},{"fov_deg",40},{"ortho_height",7},{"near",.01},{"far",500},{"aspect",.5625}};
    json layer=json::parse(R"({
      "version":1,"objects":[{"source_index":0,"timing":{"from":0.2,"until":1.8,"animation_start":0.3}}],
      "nodes":[{"model":0,"node":1,"name":"morph","visible":false,"transform":{"translation":[1,2,3],"rotation_deg":[0,90,0],"scale":[2,2,2]}}],
      "effects":[{"index":0,"from":0.4,"until":1.2,"enabled":false}],"follow":{"model":0,"node":1}
    })");
    layer["camera"]=camera;
    auto a=camera,b=camera;a["time"]=0;b["time"]=2;b["position"]={2,2,6};b["fov_deg"]=80;
    layer["camera_track"]=json::array({a,b});
    ProjectConfig cfg;assert(cfg.loadFromDirectory(root.string(),0,layer.dump()));
    assert(cfg.editorNodes.size()==1 && !cfg.editorNodes[0].visible);
    assert(cfg.models[0].visibleFrom==.2f && cfg.models[0].animationStart==.3f);
    assert(cfg.particleEmitters.size()==1 && cfg.particleEmitters[0].count==0);
    assert(cfg.editorFollowModel==0 && cfg.editorFollowNode==1 && !cfg.useEmbeddedCamera);
    const auto shot=cfg.editorShot(1);assert(std::fabs(shot.position.x-1)<1e-6 && shot.fovDeg==60 && shot.up==glm::vec3(1,0,0));
    layer["camera_track"][1]["easing"]="linear";assert(cfg.loadFromDirectory(root.string(),0,layer.dump()));assert(std::fabs(cfg.editorShot(.5).position.x-.5)<1e-6);
    layer["camera_track"][1]["cut"]=true;assert(cfg.loadFromDirectory(root.string(),0,layer.dump()));assert(cfg.editorShot(1).position.x==0);
    layer["_live_geometry"]=true;assert(cfg.loadFromDirectory(root.string(),0,layer.dump()) && cfg.editorLive);
    std::ofstream(root/"scene_edits.json")<<layer;assert(cfg.loadFromDirectory(root.string()) && !cfg.editorLive);
    for(const auto& field:{"node","camera","effect","timing","duplicate"}) {
        auto bad=layer;
        if(std::string(field)=="node")bad["nodes"][0]["transform"]["scale"]={0,1,1};
        if(std::string(field)=="camera")bad["camera"]["up"]={0,0,0};
        if(std::string(field)=="effect")bad["effects"][0]["index"]=4;
        if(std::string(field)=="timing")bad["objects"][0]["timing"]["until"]=.1;
        if(std::string(field)=="duplicate")bad["nodes"].push_back(bad["nodes"][0]);
        assert(!cfg.loadFromDirectory(root.string(),0,bad.dump()));
    }
    auto badCurve=layer;badCurve["camera_track"][1]["cut"]=false;badCurve["camera_track"][1]["easing"]="bounce";assert(!cfg.loadFromDirectory(root.string(),0,badCurve.dump()));
    auto restored=layer;restored["objects"][0].erase("timing");restored.erase("effects");
    std::ofstream(root/"scene_edits.json")<<restored;
    assert(cfg.loadFromDirectory(root.string()));
    assert(cfg.models[0].visibleFrom==0 && cfg.models[0].visibleUntil>1.8f && cfg.models[0].animationStart==0);
    assert(cfg.particleEmitters[0].count==30 && cfg.particleEmitters[0].startTime==0 && cfg.particleEmitters[0].endTime==1);
    assert(cfg.editorNodes.size()==1 && !cfg.editorNodes[0].visible && cfg.editorCameraKeys.size()==2);
    std::filesystem::remove_all(root);std::cout<<"PASS: editor camera curves/roll, node/model edits, track restore, effect mute, draft isolation and malformed input\n";
}
