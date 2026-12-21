#include "SurfaceWaveGrid.h"
#include <cassert>
#include <iostream>
using namespace scenephysics;
using Source=SurfaceWaveGrid::Source;
static StaticCollider wall() {
    StaticCollider w;w.center={0,0,0};w.halfExtents={.006f,1,4};return w;
}
static SurfaceWaveGrid make(std::vector<StaticCollider> objects,glm::vec2 flow={},int n=192) {
    SurfaceWaveGrid g;g.initialize({-4,-3},{4,3},0,flow,objects,n);return g;
}
static float energy(const SurfaceWaveGrid& g,glm::vec2 p) {
    auto a=g.sample(p);return std::fabs(a.x)+.025f*glm::length(glm::vec2(a.y,a.z));
}
int main() {
    std::vector<Source> pulse{{{-1,0},{},.22f,1,.05f,false}};
    auto open=make({}),closed=make({wall()});
    StaticCollider rock;rock.sphere=true;rock.center={.6f,0,0};rock.radius=.6f;
    auto round=make({rock});
    float back=0,rockBack=0,direct=0,shadow=0,around=0;
    for(int i=1;i<=240;++i) {
        const float t=i/120.f;
        open.advance(t,pulse);closed.advance(t,pulse);round.advance(t,pulse);
        assert(energy(closed,{.4f,0})==0);
        assert(energy(round,{.6f,0})==0);
        if(t>.72f && t<1.1f) {
            const float a=open.sample(glm::vec2(-.55f,0)).x;
            back=std::max(back,std::fabs(closed.sample(glm::vec2(-.55f,0)).x-a));
            rockBack=std::max(rockBack,std::fabs(round.sample(glm::vec2(-.55f,0)).x-a));
        }
        if(t<1.46f) {
            direct=std::max(direct,energy(open,{1.4f,0}));
            shadow=std::max(shadow,energy(round,{1.4f,0}));
        } else around=std::max(around,energy(round,{1.4f,0}));
    }
    std::cout<<"Wall return "<<back<<", rock return "<<rockBack<<", direct "<<direct
             <<", shadow "<<shadow<<", around "<<around<<std::endl;
    assert(back>.002f && rockBack>.001f && direct>.001f && shadow<direct*.35f && around>.0002f);
    // A finite source and a current aimed straight through a thin wall must
    // never seed the opposite side, including at the preview resolution.
    for(int n:{144,224}) {
        auto g=make({wall()},{.3f,0},n);
        g.advance(.8f,{{{-.08f,0},{},.38f,1,.05f,false}});
        assert(energy(g,{-.25f,0})>0 && energy(g,{.15f,0})==0);
        assert(glm::length(g.horizontalVelocity({.15f,0}))==0);
    }
    // A fractional impact discovered between 120 FPS samples must survive.
    auto fractional=make({});
    fractional.advance(.5f,{});
    fractional.advance(61.f/120,{{{-1,0},{},.22f,1,.501f,false}});
    assert(energy(fractional,{-1,0})>.01f);
    auto above=wall();above.center.y=2;
    auto bridge=make({above});bridge.advance(.8f,pulse);
    assert(energy(bridge,{.35f,0})>.0005f);
    SurfaceWaveGrid shallow;
    shallow.initialize({-4,-3},{4,3},0,{}, {},192,[](glm::vec2 p){
        return std::fabs(p.x)<.12f?0.f:.14f;});
    shallow.advance(1.2f,pulse);assert(energy(shallow,{.3f,0})==0);
    std::vector<Source> wakes;
    for(int i=1;i<40;++i)wakes.push_back({{-1.f+i*.02f,0},{1,0},.22f,.7f,i*.05f,true});
    auto reference=make({rock},{.3f,0});reference.advance(2,wakes);
    for(int fps:{24,30,60,120}) {
        auto g=make({rock},{.3f,0});
        for(int f=0;f<=fps*2;++f)g.advance(float(f)/fps,wakes);
        assert(!g.advance(2,wakes));
        for(int i=0;i<g.size.x*g.size.y;++i)assert(g.sample(i)==reference.sample(i));
        for(glm::vec2 point:std::vector<glm::vec2>{{-.5f,0},{.2f,1},{1,0}}) {
            assert(g.horizontalVelocity(point)==reference.horizontalVelocity(point));
            assert(g.verticalVelocity(point)==reference.verticalVelocity(point));
        }
        g.advance(0,{});assert(energy(g,{-.5f,0})==0);
        g.advance(2,wakes);assert(g.sample(glm::vec2(-.5f,0))==reference.sample(glm::vec2(-.5f,0)));
    }
    auto slow=make({}),fast=make({});
    slow.advance(.1f,{{{0,0},{},.25f,.25f,.1f,false}});
    fast.advance(.1f,{{{0,0},{},.25f,1,.1f,false}});
    assert(fast.sample(glm::vec2(0)).w>slow.sample(glm::vec2(0)).w*8);
    std::cout<<"PASS: reflection, diffraction, thin walls, dry shore, foam, replay and FPS"<<std::endl;
}
