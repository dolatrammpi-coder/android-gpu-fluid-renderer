// Keep the sampled attachment per particle, never one matrix per elapsed tick.
struct Birth {
    int tick;
    size_t emitter;
    int particle;
};
std::vector<Birth> births;
std::vector<std::vector<glm::mat4>> frames;
size_t cursor=0;
void resetBirths() {
    births.clear();frames.clear();cursor=0;
}
void planBirths(const ProjectConfig& cfg) {
    if(!cfg.hasTrail || !frames.empty())return;
    frames.resize(cfg.particleEmitters.size());
    for(size_t i=0;i<frames.size();++i) {
        const auto& e=cfg.particleEmitters[i];
        if(!e.worldTrail || !e.editorEnabled || e.editorRemoved)continue;
        const int count=std::clamp(e.count,0,640);
        frames[i].resize(count,glm::mat4(0));
        for(int j=0;j<count;++j) {
            const float time=scenephysics::birthTime(e,i,j);
            births.push_back({scenephysics::SurfaceWaveGrid::ticks(time),i,j});
        }
    }
    std::sort(births.begin(),births.end(),[](const Birth& a,const Birth& b){return a.tick<b.tick;});
}
bool particleFrame(const ProjectConfig& cfg,size_t emitter,int particle,glm::mat4& frame) const {
    if(particle>=0) {
        if(emitter>=frames.size() || size_t(particle)>=frames[emitter].size())return false;
        frame=frames[emitter][particle];return frame[3][3]!=0;
    }
    const auto& e=cfg.particleEmitters[emitter];
    for(const auto& a:assets) {
        const auto& m=cfg.models[a.modelIndex];
        if(e.modelKey==(m.editorCopyId.empty()?"source:"+std::to_string(m.editorSourceIndex):"copy:"+m.editorCopyId))
            return attachment(int(a.modelIndex),e.node,e.nodeName,frame);
    }
    return false;
}
void recordBirths(const ProjectConfig& cfg,int tick) {
    while(cursor<births.size() && births[cursor].tick<=tick) {
        const auto& event=births[cursor++];
        particleFrame(cfg,event.emitter,-1,frames[event.emitter][event.particle]);
    }
}
const studio::ParticleMesh* collisionTarget(const ParticleEmitterConfig& e,glm::mat4& inverse) const {
    glm::mat4 frame(1);
    if(e.collisionModel<0 || !attachment(e.collisionModel,e.collisionNode,e.collisionName,frame) ||
        std::fabs(glm::determinant(frame))<1e-12f)return nullptr;
    for(const auto& a:assets)if(int(a.modelIndex)==e.collisionModel) {
        const auto& node=a.timeline.nodes[e.collisionNode];
        const auto found=a.collisions.find(node.mesh);
        if(node.skin>=0 || found==a.collisions.end())return nullptr;
        inverse=glm::inverse(frame);return &found->second;
    }
    return nullptr;
}
