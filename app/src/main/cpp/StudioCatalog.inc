std::string GltfSceneRenderer::studioCatalog(const ProjectConfig& cfg) const {
    using json=nlohmann::json;
    auto materials=json::array(),bones=json::array();
    auto v=[](glm::vec3 p){return json::array({p.x,p.y,p.z});};
    bool truncated=false;
    for(const auto& a:impl_->assets) {
        const auto& model=cfg.models[a.modelIndex];
        const auto key=model.editorCopyId.empty()?"source:"+std::to_string(model.editorSourceIndex<0?int(a.modelIndex):model.editorSourceIndex):"copy:"+model.editorCopyId;
        std::set<int> seen;
        for(const auto& mesh:a.meshes)for(const auto& p:mesh) {
            if(!seen.insert(p.slot).second)continue;
            if(materials.size()>=2048){truncated=true;continue;}
            const auto& m=p.material;
            materials.push_back({{"model_key",key},{"slot",p.slot},{"name",p.materialName},
                {"color",v(m.baseColor)},{"opacity",m.baseColor.w},{"roughness",m.roughness},
                {"metallic",m.metallic},{"emissive",v(m.emissiveFactor)},
                {"authored",{{"color",v(p.originalColor)},{"opacity",p.originalColor.w},{"roughness",p.originalRoughness},
                    {"metallic",p.originalMetallic},{"emissive",v(p.originalEmission)}}}});
        }
        const auto joints=studio::joints(a.timeline);
        for(int i:joints) {
            if(bones.size()>=4096){truncated=true;break;}
            const auto& n=a.timeline.nodes[i];int chain=0;
            for(int j=n.parent;chain<8 && joints.count(j);j=a.timeline.nodes[j].parent)++chain;
            bones.push_back({{"model_key",key},{"node",i},{"name",n.name},{"parent",n.parent},
                {"max_chain",chain},{"position",v(n.world[3])}});
        }
    }
    return json({{"materials",materials},{"bones",bones},{"truncated",truncated}}).dump();
}

void GltfSceneRenderer::evaluateLights(ProjectConfig& cfg,float time) const {
    if(!cfg.sunKeys.empty()) {
        const auto k=studio::light(cfg.sunKeys,time);
        cfg.sunColor=k.color;cfg.sunIntensity=k.intensity;cfg.sunDir=k.direction;cfg.exposure=k.exposure;
    }
    for(size_t i=0;i<std::min(cfg.lightTracks.size(),cfg.lights.size());++i) {
        auto& lamp=cfg.lights[i];const auto& track=cfg.lightTracks[i];
        if(!track.keys.empty()) {
            const auto k=studio::light(track.keys,time);
            lamp.color=k.color;lamp.intensity=k.intensity;lamp.position=k.position;lamp.range=k.range;
            if(lamp.outerCos>-1) {
                lamp.direction=k.direction;lamp.outerCos=std::cos(glm::radians(k.cone));
                lamp.innerCos=std::cos(glm::radians(.8f*k.cone));
            }
        }
        if(track.model<0)continue;
        glm::mat4 frame(1);
        if(!impl_->attachment(track.model,track.node,track.name,frame)){lamp.intensity=0;continue;}
        lamp.position=glm::vec3(frame*glm::vec4(lamp.position,1));
        lamp.direction=studio::safeDir(glm::mat3(frame)*lamp.direction,lamp.direction);
    }
}
