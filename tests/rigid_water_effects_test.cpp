#include "ScenePhysics.h"
#include "WaterSplashMotion.h"
#include <cassert>
#include <iostream>
using namespace scenephysics;

static void near(float a,float b) { assert(std::fabs(a-b)<2e-4f); }
struct Result { std::vector<WaterDisturbance> events; glm::mat4 pose; };
static Result simulate(int fps, bool wet=true, bool effects=true, bool collision=true,
                       float current=.3f, bool jump=false, bool fast=false) {
    ProjectConfig cfg; RigidBodyConfig body;
    body.nodeName="Wood";body.floorY=-10;body.radius=.4f;body.buoyancyEnabled=true;
    body.densityKgM3=450;body.waterEffects=effects;
    body.collisionShape="capsule";body.collisionRadius=.18f;body.collisionHalfLength=.65f;
    if(fast){body.initialVelocity={3,0,0};body.waterLinearDrag=.1f;body.waterDragCoefficient=.05f;}
    const int duration=fast?1:8;
    cfg.rigidBodies={body};
    gltfruntime::SceneAnimation scene;scene.nodes.resize(1);scene.order={0};
    scene.nodes[0].active=true;scene.nodes[0].name="Wood";
    scene.nodes[0].bindPose.translation={-1.8f,.03f,0};
    StaticCollider bank;bank.center={.8f,0,0};bank.halfExtents={.15f,2,2};
    std::vector<StaticCollider> statics;if(collision)statics.push_back(bank);
    ScenePhysicsSystem physics;
    auto frame=[&](float t){physics.beginFrame(t);scene.sample(t);
        physics.stepAsset(cfg,0,scene,t,[&](const glm::vec3&,float){return WaterBodySample{wet,0,{current,0,0}};},statics);};
    if(jump) {frame(0);frame(float(duration));} else for(int f=0;f<=duration*fps;++f)frame(float(f)/fps);
    Result out{physics.waterEvents(),scene.nodes[0].world};
    frame(float(duration));assert(physics.waterEvents().size()==out.events.size());
    frame(0);assert(physics.waterEvents().empty());near(scene.nodes[0].world[3].x,-1.8f);
    frame(float(duration));assert(physics.waterEvents().size()==out.events.size());
    return out;
}
static void same(const Result& a,const Result& b) {
    for(int c=0;c<4;++c)for(int r=0;r<4;++r)near(a.pose[c][r],b.pose[c][r]);
    assert(a.events.size()==b.events.size());
    for(size_t i=0;i<a.events.size();++i) {
        const auto& x=a.events[i];const auto& y=b.events[i];
        assert(x.kind==y.kind && x.body==y.body);near(x.time,y.time);near(x.strength,y.strength);
        near(glm::length(x.origin-y.origin),0);near(glm::length(x.direction-y.direction),0);
    }
}
static void checkDrying() {
    ProjectConfig cfg; RigidBodyConfig body;
    body.nodeName="Wood";body.floorY=-1;body.radius=.2f;body.buoyancyEnabled=true;
    cfg.rigidBodies={body};
    gltfruntime::SceneAnimation scene;scene.nodes.resize(1);scene.order={0};
    scene.nodes[0].active=true;scene.nodes[0].name="Wood";
    ScenePhysicsSystem physics;
    auto wetness=[&](float t) {
        physics.beginFrame(t);scene.sample(t);
        physics.stepAsset(cfg,0,scene,t,[](const glm::vec3&,float tick){
            return WaterBodySample{tick<=.5f,0,{0,0,0}};},{});
        return physics.wetMaterial(0,0,0).y;
    };
    near(wetness(0),0);near(wetness(.5f),1);
    near(wetness(2.5f),.5f);near(wetness(4.6f),0);
    near(wetness(0),0);
}
int main() {
    checkDrying();
    const auto bank=simulate(120);
    int wakes=0,collisions=0;
    for(const auto& e:bank.events) {
        if(e.kind==WaterDisturbanceKind::Wake){++wakes;assert(e.direction.x<-.9f);}
        if(e.kind==WaterDisturbanceKind::Collision){++collisions;assert(e.time>6 && e.time<8);assert(e.impulseSpeed>.18f);}
    }
    const auto fast=simulate(120,true,true,true,.3f,false,true);
    bool fastSpray=false;
    for(const auto& e:fast.events)if(e.kind==WaterDisturbanceKind::Collision){
        assert(e.impulseSpeed>2);assert(e.time>.4f && e.time<.8f);
        prism::SplashImpact hit{{e.origin.x,e.origin.y,e.origin.z},
            {e.velocity.x,0,e.velocity.z},e.radius,e.time,42,e.impulseSpeed};
        float peak=0;
        for(int f=1;f<120;++f)for(int d=0;d<prism::splashDropletCount(hit);++d){
            prism::SplashDroplet drop;
            if(prism::sampleSplashDroplet(hit,d,e.time+float(f)/120,drop))peak=std::max(peak,drop.position[1]-e.origin.y);
        }
        assert(peak>.15f);fastSpray=true;
    }
    assert(fastSpray);
    for(int fps:{24,30,60})same(fast,simulate(fps,true,true,true,.3f,false,true));
    assert(wakes>5 && collisions==1); // resting contact must not spray every tick
    for(int fps:{24,30,60})same(bank,simulate(fps));
    same(bank,simulate(120,true,true,true,.3f,true)); // seek/replay
    const auto off = simulate(120,true,false);
    for(int c=0;c<4;++c)for(int r=0;r<4;++r)near(bank.pose[c][r],off.pose[c][r]);
    same(off,simulate(30,true,false));
    assert(simulate(60,true,false).events.empty());
    assert(simulate(60,false).events.empty());
    assert(simulate(60,true,true,false,0).events.empty());
    assert(simulate(60,true,true,false).events.empty()); // free log converges to current: no fake wake
    // Surface entry, dry contact, submersion, resting-water and rotation gates.
    RigidBodyConfig body;body.buoyancyEnabled=true;body.radius=.4f;
    RigidWaterEffectState state;std::vector<WaterDisturbance> events;
    auto emit=[&](const WaterDisturbance& e){events.push_back(e);};
    WaterBodySample water{true,0,{0,0,0}};
    emitRigidWaterEffects(body,1,state,1,{0,.5f,0},{0,.3f,0},{1,0,0,0},{0,-2,0},{0,0,0},{0,-2,0},water,water,{},emit);
    assert(events.size()==1 && events[0].kind==WaterDisturbanceKind::Entry);
    events.clear();state={};
    emitRigidWaterEffects(body,1,state,1,{0,-2,0},{0,-2,0},{1,0,0,0},{1,0,0},{0,0,0},{1,0,0},water,water,{},emit);
    assert(events.empty());
    // Horizontal collision spray has finite, ballistic droplets, but wakes have none.
    prism::SplashImpact hit{{0,0,0},{1.5f,0,0},.2f,0,42,1.5f};
    assert(prism::splashDropletCount(hit)>0);
    prism::SplashDroplet drop;assert(prism::sampleSplashDroplet(hit,0,.05f,drop));
    assert(drop.position[1]>0 && drop.velocity[1]>0);
    assert(!prism::sampleSplashDroplet(hit,0,2.5f,drop));
    hit.surfaceImpulse=0;assert(prism::splashDropletCount(hit)==0);
    std::cout<<"PASS: fixed-tick wake and collision/entry spray, relative current, dry/deep/off gates, duplicate samples, seek, rewind and 24/30/60/120 FPS\n";
}
