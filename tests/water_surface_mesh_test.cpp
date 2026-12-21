#include "WaterSurfaceMesh.h"
#include <cassert>
#include <iostream>
struct V {glm::vec3 position{0},normal{0,1,0};glm::vec4 tangent{1,0,0,1},color{1};glm::vec2 uv0{0},uv1{0};};
int main() {
    std::vector<V> v(3);
    v[0].position={-1,0,0};v[1].position={1,0,0};v[2].position={0,0,1};
    v[0].uv0={0,0};v[1].uv0={1,0};v[2].uv0={.5f,1};
    std::vector<uint32_t> idx={0,1,2};
    assert(prism::subdivideWater(v,idx,8192));
    assert(v.size()<=8192 && idx.size()>300);
    double area=0;
    for(size_t i=0;i<idx.size();i+=3) {
        assert(idx[i]<v.size() && idx[i+1]<v.size() && idx[i+2]<v.size());
        auto a=v[idx[i]].position,b=v[idx[i+1]].position,c=v[idx[i+2]].position;
        const auto cross=glm::cross(b-a,c-a);
        assert(cross.y<0);area+=glm::length(cross)*.5f;
    }
    assert(std::fabs(area-1)<.0001f);
    for(const auto& x:v) {
        assert(x.position.y==0 && x.position.z>=0 && x.position.z<=1);
        assert(std::fabs(x.uv0.x-(x.position.x+1)*.5f)<1e-5f);
        assert(std::fabs(x.uv0.y-x.position.z)<1e-5f);
    }
    v[0].position.y=.1f;
    const auto before=idx.size();
    assert(!prism::subdivideWater(v,idx,32768) && idx.size()==before);
    std::cout<<"PASS: bounded water mesh refinement, footprint, winding, UVs and sculpted-water fallback"<<std::endl;
}
