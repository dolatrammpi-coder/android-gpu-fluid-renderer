#pragma once
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <vector>
#include <glm/glm.hpp>

// A local-space BVH only for a mesh explicitly selected as a VFX collider.
// Query segments in mesh space, then transform the normal by inverse transpose.
namespace studio {
class ParticleMesh {
    struct Triangle {glm::vec3 a,b,c;};
    struct Box {
        glm::vec3 lo{1e30f},hi{-1e30f};
        size_t begin=0,end=0,right=0;
    };
    std::vector<Triangle> triangles;
    std::vector<Box> boxes;
    size_t build(size_t begin,size_t end) {
        Box box;box.begin=begin;box.end=end;
        for(size_t i=begin;i<end;++i) {
            const auto& t=triangles[i];
            box.lo=glm::min(box.lo,glm::min(t.a,glm::min(t.b,t.c)));
            box.hi=glm::max(box.hi,glm::max(t.a,glm::max(t.b,t.c)));
        }
        const auto index=boxes.size();boxes.push_back(box);
        if(end-begin>8) {
            const auto d=box.hi-box.lo;int axis=d.x>d.y?0:1;if(d.z>d[axis])axis=2;
            const size_t mid=begin+(end-begin)/2;
            std::nth_element(triangles.begin()+begin,triangles.begin()+mid,triangles.begin()+end,
                [axis](const Triangle& a,const Triangle& b){return (a.a+a.b+a.c)[axis]<(b.a+b.b+b.c)[axis];});
            build(begin,mid);
            const size_t right=build(mid,end);boxes[index].right=right;
        }
        return index;
    }
    void intersect(size_t index,glm::vec3 from,glm::vec3 delta,float& best,glm::vec3& normal) const {
        const auto& box=boxes[index];float near=0,far=best;
        for(int a=0;a<3;++a) {
            if(std::abs(delta[a])<1e-12f) {
                if(from[a]<box.lo[a] || from[a]>box.hi[a])return;
            } else {
                float x=(box.lo[a]-from[a])/delta[a],y=(box.hi[a]-from[a])/delta[a];
                near=std::max(near,std::min(x,y));far=std::min(far,std::max(x,y));
                if(near>far)return;
            }
        }
        if(box.right) {
            intersect(index+1,from,delta,best,normal);intersect(box.right,from,delta,best,normal);return;
        }
        for(size_t i=box.begin;i<box.end;++i) {
            const auto& t=triangles[i];
            const auto u=t.b-t.a,v=t.c-t.a,h=glm::cross(delta,v),s=from-t.a;
            const float det=glm::dot(u,h);
            if(std::abs(det)<1e-12f)continue;
            const float x=glm::dot(s,h)/det;if(x<0 || x>1)continue;
            const auto q=glm::cross(s,u);const float y=glm::dot(delta,q)/det;
            if(y<0 || x+y>1)continue;
            const float k=glm::dot(v,q)/det;
            if(k>1e-6f && k<=best){best=k;normal=glm::cross(u,v);}
        }
    }
public:
    void add(const std::vector<float>& vertices,const std::vector<uint32_t>& indices) {
        auto point=[&](size_t i){return glm::vec3(vertices[3*i],vertices[3*i+1],vertices[3*i+2]);};
        for(size_t i=0;i+2<indices.size();i+=3)
            triangles.push_back({point(indices[i]),point(indices[i+1]),point(indices[i+2])});
    }
    void finish(){if(!triangles.empty())build(0,triangles.size());}
    bool hit(const glm::mat4& inverse,glm::vec3 from,glm::vec3 to,float& k,glm::vec3& n) const {
        if(boxes.empty())return false;
        glm::vec3 local(0);k=1;
        intersect(0,glm::vec3(inverse*glm::vec4(from,1)),glm::mat3(inverse)*(to-from),k,local);
        if(glm::dot(local,local)==0)return false;
        n=glm::normalize(glm::transpose(glm::mat3(inverse))*local);
        if(glm::dot(n,to-from)>0)n=-n;
        return true;
    }
};
}
