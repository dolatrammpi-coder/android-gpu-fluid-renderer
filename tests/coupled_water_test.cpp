#include "CoupledWaterClock.h"
#include "ScenePhysics.h"
#include <cassert>
#include <iostream>
using namespace scenephysics;
struct Run {glm::mat4 pose[2];float heave=0, tilt=0, peak=0;};
static Run simulate(int fps,bool feedback=true,bool reverse=false,bool jump=false,float duration=5) {
    ProjectConfig cfg;
    RigidBodyConfig rb;rb.nodeName="Log";rb.buoyancyEnabled=true;rb.radius=.2f;
    rb.floorY=-3;rb.densityKgM3=450;rb.collisionHalfLength=.3f;
    rb.collisionShape="capsule";rb.collisionRadius=.15f;rb.collisionAxis={1,0,0};
    cfg.rigidBodies={rb};
    gltfruntime::SceneAnimation scene[2];
    for(int i=0;i<2;++i) {
        auto& a=scene[i];a.nodes.resize(1);a.order={0};
        a.nodes[0].active=true;a.nodes[0].name="Log";
        a.nodes[0].bindPose.translation={i?-.2f:-1.4f,0,i?.4f:0};
    }
    StaticCollider wall;wall.center={.7f,0,0};wall.halfExtents={.03f,1,3};
    SurfaceWaveGrid grid;grid.initialize({-3,-2},{3,2},0,{}, {wall},96);
    CoupledWaterClock clock;ScenePhysicsSystem physics;Run result;
    std::vector<SurfaceWaveGrid::Source> sources{{{-1,0},{},.3f,.6f,.1f,false}};
    auto tick=[&](float t,float) {
        physics.beginFrame(t);
        for(int n=0;n<2;++n) {
            const int i=reverse?1-n:n;
            scene[i].sample(t);
            physics.stepAsset(cfg,i,scene[i],t,[&](const glm::vec3& point,float) {
                glm::vec2 p(point.x,point.z);
                WaterBodySample w{grid.contains(p),0,{}};
                if(feedback) {
                    auto v=grid.sample(p);
                    w.level=w.displacement=v.x;
                    w.normal=glm::normalize(glm::vec3(-v.y,1,-v.z));
                    const auto flow=grid.horizontalVelocity(p);
                    w.waveVelocity={flow.x,grid.verticalVelocity(p),flow.y};
                    w.velocity=w.waveVelocity;
                }
                return w;
            },{wall});
        }
        sources.resize(1);
        for(const auto& e:physics.waterEvents())sources.push_back({
            {e.origin.x,e.origin.z},e.direction,e.radius,e.strength,e.time,
            e.kind==WaterDisturbanceKind::Wake});
        std::stable_sort(sources.begin(),sources.end(),[](const auto& a,const auto& b){return a.time<b.time;});
        grid.advance(t,sources);
        if(t>.12f) {
            result.heave=std::max(result.heave,std::fabs(scene[1].nodes[0].world[3].y+.01336f));
            result.tilt=std::max(result.tilt,std::fabs(scene[1].nodes[0].world[0].y));
        }
        for(int i=0;i<2;++i)for(int c=0;c<4;++c)for(int r=0;r<4;++r)
            assert(std::isfinite(scene[i].nodes[0].world[c][r]));
        result.peak=std::max(result.peak,std::fabs(grid.sample(glm::vec2(-.25f,0)).x));
        return true;
    };
    if(jump)assert(clock.advance(duration,tick));
    else for(int f=0;f<=int(duration*fps);++f)assert(clock.advance(float(f)/fps,tick));
    for(int i=0;i<2;++i)result.pose[i]=scene[i].nodes[0].world;
    auto before=result.peak;
    assert(clock.advance(duration,tick));assert(before==result.peak);
    return result;
}
int main() {
    const auto ref=simulate(120),flat=simulate(120,false);
    std::cout<<"Receiver heave="<<ref.heave<<" tilt="<<ref.tilt<<" peak wave="<<ref.peak<<std::endl;
    assert(ref.tilt>.001f && ref.tilt>flat.tilt+.001f);
    assert(ref.peak>0 && ref.peak<.201f);
    for(int fps:{24,30,60,120,240})for(bool reverse:{false,true}) {
        auto r=simulate(fps,true,reverse);
        for(int i=0;i<2;++i)for(int c=0;c<4;++c)for(int k=0;k<4;++k)
            assert(std::fabs(r.pose[i][c][k]-ref.pose[i][c][k])<1e-6f);
        assert(r.peak==ref.peak && r.tilt==ref.tilt);
    }
    auto jumped=simulate(120,true,false,true);
    assert(jumped.tilt==ref.tilt && jumped.peak==ref.peak);
    const auto settled=simulate(30,true,false,false,24);
    assert(settled.peak<.201f);
    for(const auto& pose:settled.pose) {
        assert(std::fabs(pose[3].x)<2.8f && std::fabs(pose[3].z)<2);
        assert(std::fabs(pose[3].y)<.35f);
    }
    std::cout<<"PASS: shared wave feedback, reflected-pulse response, model order, duplicate and jump, 24/30/60/120/240 FPS"<<std::endl;
}
