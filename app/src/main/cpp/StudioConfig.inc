// Included in ProjectConfig.cpp's anonymous namespace. Reader checks all JSON
// types before extraction because Android builds with exceptions disabled.
struct StudioReader {
    Reader& r;
    ProjectConfig& cfg;
    const std::vector<ModelEntry>& models;
    int model(const json& row) const {
        const auto key=r.text(row,"model_key");
        for(size_t i=0;i<models.size();++i) {
            const auto& m=models[i];
            if(key==(m.editorCopyId.empty()?"source:"+std::to_string(m.editorSourceIndex):"copy:"+m.editorCopyId))return int(i);
        }
        r.fail("Unknown studio model: "+key);return -1;
    }
    float scalar(const json& row,const char* key,float lo=0,float hi=1) const {
        const float x=r.number(row,key,lo-1);
        if(x<lo || x>hi)r.fail(std::string("Invalid studio ")+key);
        return x;
    }
    glm::vec3 vector(const json& row,const char* key,float lo=-1e6f,float hi=1e6f) const {
        const auto v=r.vec3(row,key,glm::vec3(0));
        if(member(row,key).is_null() || glm::any(glm::lessThan(v,glm::vec3(lo))) ||
           glm::any(glm::greaterThan(v,glm::vec3(hi))))r.fail(std::string("Invalid studio ")+key);
        return v;
    }
    template<class F> void list(const json& row,const char* key,size_t limit,F read) const {
        if(!row.contains(key))return;
        const auto& values=member(row,key);
        if(!values.is_array() || values.size()>limit){r.fail(std::string("Invalid studio array: ")+key);return;}
        for(const auto& value:values)if(r.ok() && r.object(value,key,true))read(value);
    }
    template<class F> void keys(const json& row,F read) const {
        float previous=-1;
        list(row,"keys",128,[&](const json& k){
            const auto time=scalar(k,"time",0,cfg.durationSec);
            if(time<=previous)r.fail("Studio keys must be strictly increasing");
            previous=time;read(k,time);
        });
    }
    void read(const json& doc) const {
        std::set<std::pair<int,int>> slots,joints;
        list(doc,"materials",1024,[&](const json& row){
            SurfaceEdit e;e.model=model(row);e.slot=r.integer(row,"slot",-2);e.name=r.text(row,"name");
            if(e.slot< -1 || !slots.emplace(e.model,e.slot).second || !member(row,"name").is_string())r.fail("Invalid/duplicate material slot");
            e.color=vector(row,"color",0,1);e.emissive=vector(row,"emissive",0);
            e.roughness=scalar(row,"roughness");e.metallic=scalar(row,"metallic");e.opacity=scalar(row,"opacity");
            cfg.surfaces.push_back(e);
        });
        list(doc,"poses",512,[&](const json& row){
            JointEdit e;e.model=model(row);e.node=r.integer(row,"node",-1);e.name=r.text(row,"name");e.chain=r.integer(row,"ik_chain",0);
            if(e.node<0 || !joints.emplace(e.model,e.node).second || !member(row,"name").is_string() || e.chain<0 || e.chain>8)r.fail("Invalid/duplicate pose joint or IK chain");
            if(row.contains("limits_min") || row.contains("limits_max")) {
                e.minimum=vector(row,"limits_min",-180,180);e.maximum=vector(row,"limits_max",-180,180);e.limits=true;
                if(glm::any(glm::greaterThan(e.minimum,e.maximum)))r.fail("Joint min exceeds max");
            }
            e.usePole=row.contains("pole");if(e.usePole)e.pole=vector(row,"pole");
            e.smooth=r.boolean(row,"smooth",false);
            if(row.contains("weight"))e.weight=scalar(row,"weight");
            if(row.contains("lag"))e.lag=scalar(row,"lag",0,.3f);
            if(row.contains("lag_strength"))e.lagStrength=scalar(row,"lag_strength");
            if(row.contains("lock_from") || row.contains("lock_until")) {
                e.lockFrom=scalar(row,"lock_from",0,cfg.durationSec);
                e.lockUntil=scalar(row,"lock_until",0,cfg.durationSec);
                if(e.lockUntil<=e.lockFrom || !e.chain)r.fail("Foot lock needs a chain and increasing interval");
            }
            if(row.contains("fade"))e.fade=scalar(row,"fade",0,2);
            const auto pose=[&](const json& v,float t){
                PoseKey k;k.time=t;k.degrees=vector(v,"rotation_deg");if(e.chain)k.target=vector(v,"target");return k;
            };
            static_cast<PoseKey&>(e)=pose(row,0);
            keys(row,[&](const json& k,float t){e.keys.push_back(pose(k,t));});
            cfg.jointEdits.push_back(std::move(e));
        });
    }
    void lighting(const json& value) const {
        if(value.contains("shadow_extent"))cfg.shadowExtent=scalar(value,"shadow_extent",1,10000);
        const auto hdr=r.text(value,"environment");
        if(!hdr.empty()) {
            const auto ext=hdr.substr(hdr.size()>4?hdr.size()-4:0);
            if(ext!=".hdr" && ext!=".ktx" && ext!=".HDR" && ext!=".KTX")r.fail("Choose a project HDR/KTX environment");
            cfg.hdriPath=cfg.iblPath=r.path(hdr);
        }
        const auto readKeys=[&](const json& row,bool sun,bool spot,std::vector<LightKey>& output){
            keys(row,[&](const json& k,float t){
                LightKey v;v.time=t;v.color=vector(k,"color",0);v.intensity=scalar(k,"intensity",0,1e6f);
                if(sun || spot) {
                    vector(k,"direction");v.direction=r.direction(k,"direction",v.direction);
                }
                if(sun)v.exposure=scalar(k,"exposure",.001f,1e6f);
                else {
                    v.position=vector(k,"position");v.range=scalar(k,"range",.001f,1e6f);
                    if(spot)v.cone=scalar(k,"cone_degrees",1,89);
                }
                output.push_back(v);
            });
        };
        readKeys(value,true,false,cfg.sunKeys);
        list(value,"local_lights",4,[&](const json& row){
            LightTrack track;
            if(row.contains("attachment")) {
                const auto& a=member(row,"attachment");
                track.model=model(a);track.node=r.integer(a,"node",-1);track.name=r.text(a,"name");
                if(track.node< -1 || (track.node>=0 && !member(a,"name").is_string()))r.fail("Invalid lamp target");
            }
            readKeys(row,false,r.text(row,"type")=="spot",track.keys);
            cfg.lightTracks.push_back(std::move(track));
        });
    }
    void particles(const json& row,ParticleEmitterConfig& c) const {
        c.worldTrail=r.boolean(row,"world_trail",false);
        if(c.worldTrail && c.modelKey.empty())r.fail("World trails need an attached emitter");
        float previous=-1;
        list(row,"life_curve",32,[&](const json& k){
            ParticleLifeKey p;p.age=scalar(k,"age");p.opacity=scalar(k,"opacity");p.size=scalar(k,"size",0,32);
            p.tint=vector(k,"tint",0,32);
            if(p.age<=previous)r.fail("Particle ages must increase");
            previous=p.age;c.lifeCurve.push_back(p);
        });
        if(row.contains("collision")) {
            const auto& target=member(row,"collision");
            c.collisionModel=model(target);c.collisionKey=r.text(target,"model_key");
            c.collisionNode=r.integer(target,"node",-1);c.collisionName=r.text(target,"name");
            if(c.collisionNode<0 || !member(target,"name").is_string())r.fail("Choose a triangle mesh for particle collisions");
            c.bounce=scalar(target,"bounce");
        }
    }
};
