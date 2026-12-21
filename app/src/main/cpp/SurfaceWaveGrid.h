#pragma once
#include "StaticCollision.h"
#include <cstdint>
#include <functional>

namespace scenephysics {

// Damped, linear surface waves. Each wet face exchanges equal and opposite
// flux. Missing faces model impermeable boundaries (zero normal derivative).
class SurfaceWaveGrid {
    struct Cell {
        float h=0, v=0, foam=0, ux=0, uz=0;
    };
    struct Face {
        int left, right, down, up;
        float speed2, loss;
    };
    struct Tap {int i;float shape,weight;};
    std::vector<Tap> footprint;
    std::vector<Cell> cells, next;
    std::vector<Face> faces;
    std::vector<int> open;
    glm::vec2 spacing{}, drift{};
    int tick=0;
    static constexpr float dt=1.f/120;
    int index(glm::ivec2 p) const { return p.y*size.x+p.x; }
    glm::ivec2 coord(glm::vec2 point) const {
        return glm::clamp(glm::ivec2((point-lower)/spacing),glm::ivec2(0),size-1);
    }
    glm::vec2 pointAt(int x,int y) const {
        return lower+(glm::vec2(x,y)+.5f)*spacing;
    }

    void propagate() {
        const float sx=size.x>1?dt*dt/(spacing.x*spacing.x):0;
        const float sz=size.y>1?dt*dt/(spacing.y*spacing.y):0;
        // v is displacement per tick. Limit the transport Courant number and
        // upwind both h and v, so current cannot carry waves across a solid.
        for (int i:open) {
            const Face& f=faces[i];
            const auto& a=cells[i];
            auto flux=[&](int j) {return std::min(f.speed2,faces[j].speed2)*(cells[j].h-a.h);};
            float accel=(flux(f.left)+flux(f.right))*sx+(flux(f.down)+flux(f.up))*sz;
            auto& b=next[i];
            b.v=(a.v+accel)*f.loss;
            b.h=(a.h+b.v)*.9985f;
            b.foam=a.foam*.984f;
            // Integrate the horizontal parcel acceleration from the same
            // pressure gradient that transports the height disturbance.
            b.ux=(f.left==i || f.right==i)?0.f:
                (a.ux-9.81f*dt*(cells[f.right].h-cells[f.left].h)/spacing.x*.5f)*f.loss;
            b.uz=(f.down==i || f.up==i)?0.f:
                (a.uz-9.81f*dt*(cells[f.up].h-cells[f.down].h)/spacing.y*.5f)*f.loss;
        }
        const float ax=std::fabs(drift.x), az=std::fabs(drift.y);
        if (ax+az<1e-7f) {cells.swap(next);return;}
        for(int i:open) {
            const auto& f=faces[i];
            const auto& x=next[drift.x>0?f.left:f.right];
            const auto& z=next[drift.y>0?f.down:f.up];
            const auto& b=next[i];
            cells[i]={b.h+ax*(x.h-b.h)+az*(z.h-b.h),
                      b.v+ax*(x.v-b.v)+az*(z.v-b.v),
                      b.foam+ax*(x.foam-b.foam)+az*(z.foam-b.foam),
                      b.ux+ax*(x.ux-b.ux)+az*(z.ux-b.ux),
                      b.uz+ax*(x.uz-b.uz)+az*(z.uz-b.uz)};
        }
    }
public:
    glm::ivec2 size{};
    glm::vec2 lower{},upper{};
    struct Source {
        glm::vec2 point, direction;
        float radius, strength, time;
        bool wake;
    };
    static int ticks(float time) {return int(std::floor(double(time)*120+1e-5+std::fabs(time)*.000015));}
    // An authored contact can fall between two ticks. Never round it down
    // onto an already displayed frame and inadvertently skip the impulse.
    static int sourceTick(float t) {
        return std::max(1,int(std::ceil(double(t)*120-1e-5-std::fabs(t)*.000015)));
    }
    void initialize(glm::vec2 lo,glm::vec2 hi,float level,glm::vec2 flow,
                    const std::vector<StaticCollider>& obstacles,int resolution,
                    const std::function<float(glm::vec2)>& depth={}) {
        lower=lo;upper=hi;
        const auto span=hi-lo;
        // Keep c*dt/dx below the 2D CFL limit even on very small patches.
        const float dx=std::max(.029f,std::max(span.x,span.y)/resolution);
        size=glm::max(glm::ivec2(1),glm::ivec2(span/dx));
        spacing=span/glm::vec2(size);
        drift=flow*dt/glm::max(spacing,glm::vec2(.029f));
        drift/=std::max(1.f,(std::fabs(drift.x)+std::fabs(drift.y))/.38f);
        open.clear();tick=0;sleeping=true;lastSource=0;
        cells.assign(size.x*size.y,{});next=cells;faces.assign(cells.size(),{});
        for(int y=0;y<size.y;++y)for(int x=0;x<size.x;++x) {
            const auto p=pointAt(x,y);
            const float d=depth?depth(p):2.f;
            auto& f=faces[index({x,y})];
            f.speed2=d>0 ? std::clamp(9.81f*d,.28f,3.24f) : 0;
        }
        // Rasterize the cross-section at water height. Conservative cell/shape
        // overlap keeps even a wall thinner than one cell closed.
        for(const auto& c:obstacles) {
            const float dy=std::fabs(c.center.y-level);
            if(dy>=(c.sphere?c.radius:c.halfExtents.y))continue;
            const glm::vec2 center(c.center.x,c.center.z);
            const float r2=c.radius*c.radius-dy*dy;
            const glm::vec2 extent=c.sphere?glm::vec2(std::sqrt(r2)):glm::vec2(c.halfExtents.x,c.halfExtents.z);
            const auto a=coord(center-extent), b=coord(center+extent);
            for(int y=a.y;y<=b.y;++y)for(int x=a.x;x<=b.x;++x) {
                const auto q=glm::max(glm::abs(pointAt(x,y)-center)-spacing*.5f,glm::vec2(0));
                if(c.sphere?glm::dot(q,q)<=r2:glm::all(glm::lessThanEqual(q,extent)))
                    faces[index({x,y})].speed2=0;
            }
        }
        for(int y=0;y<size.y;++y)for(int x=0;x<size.x;++x) {
            const int i=index({x,y});
            auto& f=faces[i];if(!f.speed2)continue;
            open.push_back(i);
            auto neighbor=[&](int j,bool inside) {return inside && faces[j].speed2>0?j:i;};
            f.left=neighbor(i-1,x>0);f.right=neighbor(i+1,x+1<size.x);
            f.down=neighbor(i-size.x,y>0);f.up=neighbor(i+size.x,y+1<size.y);
            // Absorb at the truncated outer domain. Interior banks reflect.
            const int edge=std::min({x,y,size.x-1-x,size.y-1-y});
            const float sponge=std::max(0.f,1-edge/6.f);
            f.loss=.996f-.22f*sponge*sponge;
        }
    }

    // Check every grid face crossed by a source footprint. No injection on the
    // far side of a thin wall, even when the impact has a large radius.
    bool connected(glm::ivec2 a,glm::ivec2 b) const {
        const auto d=glm::abs(b-a);
        const int sx=b.x>a.x?1:-1,sy=b.y>a.y?1:-1;
        int x=0,y=0;
        if(!faces[index(a)].speed2)return false;
        while(x<d.x || y<d.y) {
            const int u=(2*x+1)*d.y,v=(2*y+1)*d.x;
            if(u<=v){a.x+=sx;++x;if(!faces[index(a)].speed2)return false;}
            if(v<=u){a.y+=sy;++y;if(!faces[index(a)].speed2)return false;}
        }
        return true;
    }
    void inject(const Source& s) {
        if(glm::any(glm::lessThan(s.point,lower)) || glm::any(glm::greaterThan(s.point,upper)))return;
        const auto at=coord(s.point);
        if(!faces[index(at)].speed2)return;
        const float dx=std::max(spacing.x,spacing.y);
        const float width=std::clamp(s.radius*(s.wake?.90f:.80f),1.4f*dx,7.f*dx);
        const auto lo=coord(s.point-2.5f*width), hi=coord(s.point+2.5f*width);
        const float k=std::clamp(s.strength,0.f,1.f);
        const bool trail=s.wake && glm::length(s.direction)>.1f;
        // Subtract the weighted mean even for a footprint clipped at a bank.
        // A continuous wake must not pump extra water into a closed pool.
        footprint.clear();
        float sum=0, mass=0;
        for(int y=lo.y;y<=hi.y;++y)for(int x=lo.x;x<=hi.x;++x) {
            const auto q=(pointAt(x,y)-s.point)/width;
            const float r2=glm::dot(q,q);
            if(r2>6.25f || !connected(at,{x,y}))continue;
            float weight=std::exp(-r2),shape=1-r2,pulse=1;
            if(trail) {
                // Displace water on both flanks of the stern. Stagger eddies
                // using simulation time so replay stays independent of FPS.
                const float along=glm::dot(q,s.direction);
                const float side=q.y*s.direction.x-q.x*s.direction.y;
                const float offset=std::fabs(side)-.93f;
                weight=std::exp(-1.65f*(along*along+offset*offset));
                pulse=.74f+.20f*std::sin(8*s.time+side*2)+.06f*std::sin(19*s.time-side);
                shape=-along*pulse;
            }
            const int i=index({x,y});
            footprint.push_back({i,shape,weight});
            mass+=weight;sum+=weight*shape;
            cells[i].foam=std::max(cells[i].foam,(s.wake?.76f*k*pulse:.95f*k*k)*weight);
        }
        if(mass<=0)return;
        for(const auto& tap:footprint) {
            auto& c=cells[tap.i];
            const float delta=(s.wake?.021f:.15f)*k*(tap.shape-sum/mass)*tap.weight;
            c.h=std::clamp(c.h+delta,-.20f,.20f);
        }
    }
    // Sorted event history is replayed at the same simulation times for all
    // export rates. A duplicate preview sample never re-injects an impulse.
    bool advance(float seconds,const std::vector<Source>& sources) {
        const int target=ticks(seconds);
        if(target==tick)return false;
        const bool reset=target<tick || target-tick>336;
        if(reset) {
            std::fill(cells.begin(),cells.end(),Cell{});
            tick=std::max(0,target-336);sleeping=true;lastSource=tick;
        }
        auto it=sources.begin();
        while(it!=sources.end() && sourceTick(it->time)<=tick)++it;
        if(it==sources.end() && sleeping){tick=target;return reset;}
        while(tick<target) {
            ++tick;
            while(it!=sources.end() && sourceTick(it->time)<=tick) {
                inject(*it++);lastSource=tick;sleeping=false;
            }
            if(!sleeping)propagate();
            if(tick-lastSource>720 && tick%120==0 && !sleeping) {
                float energy=0;
                for(int i:open)energy=std::max(energy,std::fabs(cells[i].h)+std::fabs(cells[i].v)*120+cells[i].foam+std::fabs(cells[i].ux)+std::fabs(cells[i].uz));
                if(energy<.0001f) {
                    std::fill(cells.begin(),cells.end(),Cell{});sleeping=true;
                }
            }
        }
        return true;
    }
    glm::vec4 sample(int i) const {
        const auto& f=faces[i];
        if(f.speed2==0)return glm::vec4(0);
        const auto& a=cells[i];
        return {a.h,(cells[f.right].h-cells[f.left].h)/spacing.x*.5f,
                    (cells[f.up].h-cells[f.down].h)/spacing.y*.5f,a.foam};
    }
    bool contains(glm::vec2 p) const {
        return !cells.empty() && glm::all(glm::greaterThanEqual(p,lower)) &&
            glm::all(glm::lessThanEqual(p,upper)) && faces[index(coord(p))].speed2>0;
    }
    template<class Sample> auto interpolate(glm::vec2 p,Sample sample) const {
        const auto q=(p-lower)/spacing-.5f;
        const auto base=glm::ivec2(glm::floor(q));
        const auto w=glm::fract(q);
        auto at=[&](int x,int y) {return sample(index(glm::clamp(base+glm::ivec2(x,y),glm::ivec2(0),size-1)));};
        return glm::mix(glm::mix(at(0,0),at(1,0),w.x),glm::mix(at(0,1),at(1,1),w.x),w.y);
    }
    glm::vec4 sample(glm::vec2 p) const {
        if(!contains(p))return glm::vec4(0);
        return interpolate(p,[&](int i){return sample(i);});
    }
    glm::vec2 horizontalVelocity(glm::vec2 p) const {
        if(!contains(p))return glm::vec2(0);
        auto v=interpolate(p,[&](int i){return glm::vec2(cells[i].ux,cells[i].uz);});
        return v/std::max(1.f,glm::length(v)/1.5f);
    }
    float verticalVelocity(glm::vec2 p) const {
        if(!contains(p))return 0;
        // v is the material displacement increment before grid advection.
        return glm::clamp(interpolate(p,[&](int i){return cells[i].v/dt;}),-1.5f,1.5f);
    }
private:
    int lastSource=0;
    bool sleeping=true;
};
} // namespace scenephysics
