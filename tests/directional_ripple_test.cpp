#include "CoupledWaterClock.h"
#include "ScenePhysics.h"
#include <cassert>
#include <iostream>
using namespace scenephysics;
using Trace=std::vector<glm::mat4>;
static Trace simulate(glm::vec2 source,bool response=true,bool reflected=false,int fps=120) {
    RigidBodyConfig b;b.nodeName="Receiver";b.buoyancyEnabled=true;b.waterEffects=false;
    b.radius=.2f;b.densityKgM3=450;b.floorY=-4;b.waveFollow=response;
    b.collisionShape="capsule";b.collisionHalfLength=.32f;b.collisionRadius=.14f;b.collisionAxis={1,0,0};
    ProjectConfig cfg;cfg.rigidBodies={b};
    gltfruntime::SceneAnimation scene;scene.nodes.resize(1);scene.order={0};
    scene.nodes[0].name="Receiver";scene.nodes[0].active=true;
    scene.nodes[0].bindPose.translation={0,-.013f,0};
    StaticCollider wall;wall.center={.65f,0,0};wall.halfExtents={.025f,1,4};
    std::vector<StaticCollider> solids;if(reflected)solids.push_back(wall);
    SurfaceWaveGrid grid;grid.initialize({-3,-3},{3,3},0,{},solids,112);
    std::vector<SurfaceWaveGrid::Source> pulses{{source,{},.3f,.8f,.1f,false}};
    CoupledWaterClock clock;ScenePhysicsSystem physics;Trace poses;
    auto tick=[&](float t,float) {
        physics.beginFrame(t);scene.sample(t);
        physics.stepAsset(cfg,0,scene,t,[&](glm::vec3 q,float) {
            const glm::vec2 p(q.x,q.z);WaterBodySample w{grid.contains(p),0,{}};
            const auto v=grid.sample(p);const auto flow=grid.horizontalVelocity(p);
            w.level=w.displacement=v.x;w.normal=glm::normalize(glm::vec3(-v.y,1,-v.z));
            w.waveVelocity={flow.x,grid.verticalVelocity(p),flow.y};w.velocity=w.waveVelocity;
            return w;
        },solids);
        poses.push_back(scene.nodes[0].world);
        grid.advance(t,pulses);return true;
    };
    for(int f=0;f<=fps*3;++f)assert(clock.advance(float(f)/fps,tick));
    return poses;
}
int main() {
    const auto quiet=simulate({-1,0},false);
    for(glm::vec2 direction:std::vector<glm::vec2>{{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}}) {
        const auto source=glm::normalize(direction);
        const auto out=simulate(source);
        float heave=0,tilt=0,drift=0;
        for(size_t i=30;i<out.size();++i) {
            heave=std::max(heave,std::fabs(out[i][3].y-quiet[i][3].y));
            tilt=std::max(tilt,glm::length(glm::vec2(out[i][1].x,out[i][1].z)));
            drift=std::max(drift,glm::length(glm::vec2(out[i][3].x,out[i][3].z)));
        }
        std::cout<<"Source "<<source.x<<","<<source.y<<" heave "<<heave<<" tilt "<<tilt<<" drift "<<drift<<std::endl;
        assert(heave>.0002f && tilt>.0002f && drift>.0001f);
        assert(heave<.25f && tilt<.6f && drift<.3f);
    }
    for(glm::vec2 source:std::vector<glm::vec2>{{1,0},{0,1}}) {
        const auto positive=simulate(source),negative=simulate(-source);
        for(size_t i=0;i<positive.size();++i) {
            const auto a=positive[i],b=negative[i];
            assert(std::fabs(a[3].x+b[3].x)<1e-5f && std::fabs(a[3].z+b[3].z)<1e-5f);
            assert(std::fabs(a[3].y-b[3].y)<1e-5f);
            assert(glm::length(glm::vec2(a[1].x+b[1].x,a[1].z+b[1].z))<1e-5f);
        }
    }
    const auto returned=simulate({-1,0},true,true),open=simulate({-1,0});
    float returnHeave=0,returnTilt=0;
    for(size_t i=160;i<returned.size();++i) {
        returnHeave=std::max(returnHeave,std::fabs(returned[i][3].y-open[i][3].y));
        returnTilt=std::max(returnTilt,glm::length(glm::vec3(returned[i][1]-open[i][1])));
    }
    std::cout<<"Reflected-only heave "<<returnHeave<<" tilt "<<returnTilt<<std::endl;
    assert(returnHeave>.0001f && returnTilt>.0002f);
    for(int fps:{24,30,60,120,240}) {
        const auto out=simulate({-1,0},true,true,fps);
        assert(out==returned);
    }
    std::cout<<"PASS: heave, pitch/roll and horizontal response from eight directions, isolated return, FPS"<<std::endl;
}
