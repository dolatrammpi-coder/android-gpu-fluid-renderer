#include "ScenePhysics.h"
#include <cassert>
#include <cmath>
#include <iostream>

using namespace scenephysics;
static void near(float a,float b,float epsilon=3e-4f) {
    if(std::fabs(a-b)>epsilon) {std::cerr<<a<<" != "<<b<<'\n';std::abort();}
}
static RigidBodyConfig plank() {
    RigidBodyConfig b;b.nodeName="Wood";b.floorY=-100;b.radius=.4f;
    b.collisionShape="capsule";b.collisionRadius=.16f;b.collisionHalfLength=.55f;
    b.buoyancyEnabled=true;b.densityKgM3=450;b.restitution=.05f;b.friction=.4f;
    return b;
}
static void geometryAndSweep() {
    const glm::quat identity(1,0,0,0);
    auto b=plank();b.collisionHalfLength=.8f;b.collisionRadius=.12f;
    StaticCollider box;box.center={1.5f,0,0};box.halfExtents=glm::vec3(.2f);
    near(staticContact(collisionProxy(b,glm::vec3(0),identity),box).gap,.38f);
    StaticCollider rock;rock.sphere=true;rock.center={.7f,0,.25f};rock.radius=.2f;
    assert(staticContact(collisionProxy(b,glm::vec3(0),identity),rock).gap<0); // tip, center alone misses
    b.collisionShape="sphere";b.collisionRadius=.1f;b.restitution=0;b.friction=0;
    box.center=glm::vec3(0);box.halfExtents={.01f,2,2};box.restitution=0;
    glm::vec3 p(-2,0,0),v(1000,0,0),w(0);
    moveAgainstStatics(b,identity,p,v,w,1.f/120,{box});
    assert(p.x<-.110f);near(v.x,0);
    rock.center=glm::vec3(0);rock.radius=.1f;rock.restitution=0;
    p={-2,0,0};v={1000,0,0};w=glm::vec3(0);
    moveAgainstStatics(b,identity,p,v,w,1.f/120,{rock});assert(p.x<-.2f);
    b.collisionShape="capsule";b.collisionHalfLength=.8f;
    p={-3,0,0};v={1000,0,0};w=glm::vec3(0);
    moveAgainstStatics(b,identity,p,v,w,1.f/120,{box});assert(p.x<-.91f);
    // A parallel broadside contact must use the middle of the face, not
    // arbitrarily spin the plank by choosing its first endpoint.
    box.halfExtents={3,2,.01f};p={0,0,-1};v={0,0,3};w=glm::vec3(0);
    moveAgainstStatics(b,identity,p,v,w,.5f,{box});assert(p.z<-.11f);near(glm::length(w),0);
    // Initial overlaps must resolve with finite coordinates, including a rock
    // centered on the capsule segment and a body embedded in a box.
    b=plank();p=glm::vec3(0);v=w=glm::vec3(0);
    separateStatics(b,identity,p,v,w,{rock});
    assert(staticContact(collisionProxy(b,p,identity),rock).gap>=.0009f);
    box.halfExtents=glm::vec3(1);p=glm::vec3(0);
    separateStatics(b,identity,p,v,w,{box});
    assert(staticContact(collisionProxy(b,p,identity),box).gap>=.0009f);
    // Rotation can move a long tip into a stone even when the center is clear.
    p={0,0,.7f};const auto rotation=glm::angleAxis(1.5707963f,glm::vec3(0,1,0));
    separateStatics(b,rotation,p,v,w,{rock});
    assert(staticContact(collisionProxy(b,p,rotation),rock).gap>=.0009f);
    // Friction removes contact energy; it does not arbitrarily reverse tangent velocity.
    b.collisionShape="sphere";b.collisionRadius=.2f;b.restitution=0;b.friction=1;
    StaticContact hit;hit.normal={-1,0,0};hit.point={.2f,0,0};
    box.friction=1;v={2,0,1};w=glm::vec3(0);
    staticImpulse(b,box,hit,glm::vec3(0),identity,v,w);
    assert(v.x<1e-5f && v.z>=0 && v.z<1 && std::fabs(w.y)>0);
    const float energy=.5f*glm::dot(v,v)+.5f*(.4f*.2f*.2f)*glm::dot(w,w);
    assert(energy<2.5f);
    // Glancing translation along a frictionless wall remains free to slide.
    b.friction=0;box.halfExtents={.01f,2,2};p={-1,0,0};v={4,0,2};w=glm::vec3(0);
    moveAgainstStatics(b,identity,p,v,w,.5f,{box});assert(p.x<-.2f && p.z>.5f);
}

struct Result {glm::vec3 position;glm::quat rotation;float maxTilt;};
static Result drift(int fps,bool bank,bool collide=true,bool reverseOrder=false) {
    ProjectConfig cfg;auto body=plank();cfg.rigidBodies={body};
    gltfruntime::SceneAnimation asset;asset.nodes.resize(1);asset.order={0};
    asset.nodes[0].name="Wood";asset.nodes[0].active=true;asset.nodes[0].bindPose.translation={-1.8f,.03f,.18f};
    StaticCollider obstacle;
    if(bank) {obstacle.center={.8f,0,0};obstacle.halfExtents={.08f,2,3};}
    else {obstacle.sphere=true;obstacle.center={.3f,0,0};obstacle.radius=.45f;}
    std::vector<StaticCollider> colliders;if(collide)colliders.push_back(obstacle);
    // Far-away collider must not change results or depend on list order.
    StaticCollider far;far.center={30,0,0};far.halfExtents=glm::vec3(1);
    if(reverseOrder)colliders.insert(colliders.begin(),far);else colliders.push_back(far);
    ScenePhysicsSystem physics;float maxTilt=0;
    auto frame=[&](float time) {
        physics.beginFrame(time);asset.sample(time);
        physics.stepAsset(cfg,0,asset,time,[](const glm::vec3&,float){return WaterBodySample{true,0,{.5f,0,0}};},colliders);
    };
    for(int f=0;f<=10*fps;++f) {
        frame(float(f)/fps);
        const auto q=glm::quat_cast(glm::mat3(asset.nodes[0].world));
        maxTilt=std::max(maxTilt,glm::length(glm::vec3(q.x,q.y,q.z)));
        if(collide) assert(staticContact(collisionProxy(body,glm::vec3(asset.nodes[0].world[3]),q),obstacle).gap>-.0005f);
    }
    const auto matrix=asset.nodes[0].world;frame(10);
    for(int c=0;c<4;++c)for(int r=0;r<4;++r)near(matrix[c][r],asset.nodes[0].world[c][r]);
    frame(0);near(asset.nodes[0].world[3].x,-1.8f);
    return {glm::vec3(matrix[3]),glm::quat_cast(glm::mat3(matrix)),maxTilt};
}
int main() {
    geometryAndSweep();
    const auto bank=drift(120,true),rock=drift(120,false),free=drift(120,true,false);
    assert(bank.position.x<.12f && free.position.x>2);
    assert(rock.maxTilt>.01f && std::fabs(rock.position.z-.18f)>.02f);
    for(int fps:{24,30,60}) {
        const auto a=drift(fps,true),b=drift(fps,false);
        near(a.position.x,bank.position.x);near(b.position.x,rock.position.x);
        near(b.position.z,rock.position.z);near(std::fabs(glm::dot(b.rotation,rock.rotation)),1);
    }
    near(drift(60,true,true,true).position.x,bank.position.x);
    std::cout<<"PASS: capsule tips, bank/rock sweeps, high speed, overlap, friction, sliding, rotation, replay and 24/30/60/120 FPS\n";
    std::cout<<"Bank x="<<bank.position.x<<"; free x="<<free.position.x<<"; rock x/z="<<rock.position.x<<'/'<<rock.position.z<<'\n';
}
