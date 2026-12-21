#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <cstdint>
#include <cmath>
#include <algorithm>

namespace prism {
// Subdivide existing triangles without filling holes or changing the footprint.
// All faces use the same edge subdivision count, preventing cracks at shared edges.
template<class Vertex>
bool subdivideWater(std::vector<Vertex>& vertices,std::vector<uint32_t>& indices,size_t budget) {
    if(indices.empty() || indices.size()%3 || vertices.empty())return false;
    const size_t triangles=indices.size()/3;
    float low=vertices[0].position.y,high=low;
    for(const auto& v:vertices){low=std::min(low,v.position.y);high=std::max(high,v.position.y);}
    if(high-low>.002f || triangles>=budget/3 || vertices.size()>budget)return false;
    int n=std::min(128,int(std::sqrt(2.f*budget/triangles))-2);
    while(n>1 && triangles*size_t(n+1)*size_t(n+2)/2>budget)--n;
    if(n<2)return false;
    std::vector<Vertex> out;std::vector<uint32_t> elements;
    out.reserve(triangles*(n+1)*(n+2)/2);elements.reserve(triangles*n*n*3);
    for(size_t t=0;t<indices.size();t+=3) {
        const auto a=vertices[indices[t]],b=vertices[indices[t+1]],c=vertices[indices[t+2]];
        const auto start=uint32_t(out.size());
        auto id=[&](int i,int j){return start+uint32_t(i*(n+1)-i*(i-1)/2+j);};
        for(int i=0;i<=n;++i)for(int j=0;j<=n-i;++j) {
            const float y=float(i)/n,z=float(j)/n,x=1-y-z;
            Vertex v=a;
            v.position=a.position*x+b.position*y+c.position*z;
            v.normal=a.normal*x+b.normal*y+c.normal*z;
            v.tangent=a.tangent*x+b.tangent*y+c.tangent*z;
            v.color=a.color*x+b.color*y+c.color*z;
            v.uv0=a.uv0*x+b.uv0*y+c.uv0*z;
            v.uv1=a.uv1*x+b.uv1*y+c.uv1*z;
            out.push_back(v);
            if(i<n && j<n-i) {
                elements.insert(elements.end(),{id(i,j),id(i+1,j),id(i,j+1)});
                if(j<n-i-1)elements.insert(elements.end(),{id(i+1,j),id(i+1,j+1),id(i,j+1)});
            }
        }
    }
    vertices.swap(out);indices.swap(elements);return true;
}
} // namespace prism
