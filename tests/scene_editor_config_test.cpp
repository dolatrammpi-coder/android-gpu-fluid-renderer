#include "ProjectConfig.h"
#include <glm/gtc/matrix_transform.hpp>
#include <fstream>
#include <filesystem>
#include <cassert>
#include <iostream>
#include <unistd.h>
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
    for(auto bad:{R"({"version":7,"objects":[]})",R"({"version":1,"objects":[{"source_index":5},{}]})",
                  R"({"version":1,"objects":[{"source_index":0},{"source_index":1},{"source_index":1,"copy_id":"wood"}]})",
                  R"({"version":1,"objects":[{"source_index":0},{"source_index":1,"transform":{"scale":[0,1,1]}}]})"}){
        write(root/"scene_edits.json",bad);assert(!cfg.loadFromDirectory(root.string()));
    }
    fs::remove(root/"scene_edits.json");assert(cfg.loadFromDirectory(root.string()) && cfg.models.size()==2);
    fs::remove_all(root);
    std::cout<<"PASS: editor source identity, additive transforms, visibility, collider copies, invalid-layer rejection and source preservation"<<std::endl;
}
