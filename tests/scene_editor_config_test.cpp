#include "ProjectConfig.h"
#include <glm/gtc/matrix_transform.hpp>
#include <fstream>
#include <filesystem>
#include <cassert>
#include <iostream>
#include <unistd.h>
#include "json.hpp"
namespace fs=std::filesystem;
static void write(fs::path path,const std::string& text){std::ofstream(path)<<text;}
int main(){
    char name[]="/tmp/prism-editor-XXXXXX";fs::path root=mkdtemp(name);
    write(root/"bed.glb","x");write(root/"wood.glb","x");
    const std::string project=R"({"version":1,"renderAsset":"bed.glb","models":[{"id":"wood","path":"wood.glb","transform":{"translation":[2,0,0]}}],"physics":{"static_colliders":[{"shape":"box","model_id":"wood","node":"Wood"}]}})";
    write(root/"project.json",project);
    ProjectConfig cfg;assert(cfg.loadFromDirectory(root.string()));
    assert(cfg.models.size()==2 && !cfg.models[0].editorHidden);
    const std::string edits=R"({"version":1,"objects":[
      {"source_index":0,"visible":false},
      {"source_index":1,"transform":{"translation":[1,0,0],"scale":[2,2,2]}},
      {"source_index":1,"copy_id":"editor_copy_test","transform":{"translation":[0,3,0]}}
    ]})";
    write(root/"scene_edits.json",edits);
    assert(cfg.loadFromDirectory(root.string()));
    assert(cfg.models.size()==3 && cfg.models[0].editorHidden);
    assert(std::fabs(cfg.models[1].modelTransform[3].x-3)<1e-6);
    assert(std::fabs(cfg.models[2].modelTransform[3].x-2)<1e-6 && std::fabs(cfg.models[2].modelTransform[3].y-3)<1e-6);
    assert(cfg.models[2].id=="editor_copy_test");
    assert(cfg.staticColliders.size()==2 && cfg.staticColliders[1].modelId=="editor_copy_test");
    std::ifstream source(root/"project.json");std::string bytes((std::istreambuf_iterator<char>(source)),{});
    assert(bytes==project);
    auto cameraProject=nlohmann::json::parse(project);
    cameraProject["cinema"]={{"dof_enabled",true}};
    cameraProject["camera_keyframes"]=nlohmann::json::parse(R"([
        {"time":0,"position":[3,4,8],"target":[0,1,0],"fov_deg":55,"focus_distance":2,"aperture":0.3},
        {"time":3,"position":[4,4,8],"target":[0,1,0],"fov_deg":60,"focus_distance":4,"aperture":0.5}])");
    write(root/"project.json",cameraProject.dump());
    auto cameraLayer=nlohmann::json::parse(edits);
    const auto camera=nlohmann::json::parse(R"({"position":[0,2,6],"target":[0,0.5,0],"fov_deg":40,"ortho_height":7})");
    cameraLayer["camera"]=camera;
    write(root/"scene_edits.json",cameraLayer.dump());
    assert(cfg.loadFromDirectory(root.string()) && cfg.editorCameraEnabled && !cfg.useEmbeddedCamera);
    assert(cfg.models.size()==3 && cfg.models[0].editorHidden);
    assert(cfg.cameraKeys.size()==2); // Preserve original camera focus pulls.
    float focus,aperture,bloom,clay;
    cfg.evaluateCinema(1.5f,6.f,focus,aperture,bloom,clay);
    assert(std::fabs(focus-3.f)<1e-5f && std::fabs(aperture-.4f)<1e-5f);
    for(float time:{0.f,2.f,10.f}) {
        glm::vec3 p,t;float fov,ortho;
        cfg.evaluateCamera(time,p,t,fov,&ortho);
        assert(p==glm::vec3(0,2,6) && t==glm::vec3(0,.5,0) && fov==40 && ortho==7);
    }
    cameraLayer["camera"]["ortho_height"]=0;
    write(root/"scene_edits.json",cameraLayer.dump());
    assert(cfg.loadFromDirectory(root.string()) && cfg.editorCamera.orthoHeight==0);
    for(const char* bad:{R"({})",R"([])",R"(false)",
        R"({"position":[0,2,6],"target":[0,2,6],"fov_deg":40,"ortho_height":0})",
        R"({"position":[0,2,6],"target":[0,0,6],"fov_deg":40,"ortho_height":0})",
        R"({"position":[0,2,6],"target":[0,0,0],"fov_deg":"40","ortho_height":0})",
        R"({"position":[0,2,6],"target":[0,0,0],"fov_deg":179,"ortho_height":0})",
        R"({"position":[0,2,6],"target":[0,0,0],"fov_deg":40,"ortho_height":-1})",
        R"({"position":[0,2,6],"target":[0,0,0],"fov_deg":40,"ortho_height":0.001})",
        R"({"position":[0,2,10001],"target":[0,0,0],"fov_deg":40,"ortho_height":0})"}) {
        cameraLayer["camera"]=nlohmann::json::parse(bad);
        write(root/"scene_edits.json",cameraLayer.dump());assert(!cfg.loadFromDirectory(root.string()));
    }
    cameraLayer["camera"]=nullptr;
    write(root/"scene_edits.json",cameraLayer.dump());
    assert(cfg.loadFromDirectory(root.string()) && !cfg.editorCameraEnabled && cfg.useEmbeddedCamera);
    glm::vec3 p,t;float fov;
    cfg.evaluateCamera(0,p,t,fov);
    assert(p==glm::vec3(3,4,8) && fov==55);
    for(auto bad:{R"({"version":7,"objects":[]})",R"({"version":1,"objects":[{"source_index":5},{}]})",
                  R"({"version":1,"objects":[{"source_index":0},{"source_index":1},{"source_index":1,"copy_id":"wood"}]})",
                  R"({"version":1,"objects":[{"source_index":0},{"source_index":1,"transform":{"scale":[0,1,1]}}]})"}){
        write(root/"scene_edits.json",bad);assert(!cfg.loadFromDirectory(root.string()));
    }
    fs::remove(root/"scene_edits.json");assert(cfg.loadFromDirectory(root.string()) && cfg.models.size()==2);
    fs::remove_all(root);
    std::cout<<"PASS: editor transforms, collider copies, fixed camera/projection, authored-camera restore and invalid-layer rejection"<<std::endl;
}
