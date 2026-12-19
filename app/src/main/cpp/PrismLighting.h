#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include "GltfEnvironment.h"

namespace prism {
// Lat-long radiance projected onto 3 bands of real spherical harmonics.
// Apply the cosine kernel divided by pi here, once per environment.
inline std::array<glm::vec3,9> diffuse(const gltfenvironment::Level& image) {
    constexpr float pi = 3.14159265f;
    std::array<glm::vec3,9> sh;
    sh.fill(glm::vec3(0));
    constexpr int w = 160, h = 80;
    for (int j=0; j<h; ++j) {
        float theta = (j+0.5f)*pi/h;
        int row = int((j+0.5f)*image.height/h);
        float y = std::cos(theta), r = std::sin(theta);
        for (int i=0; i<w; ++i) {
            float phi = ((i+0.5f)/w-0.5f)*2*pi;
            float x = r*std::cos(phi), z = r*std::sin(phi);
            size_t offset = (size_t(row)*image.width + int((i+0.5f)*image.width/w))*3;
            glm::vec3 c(image.rgb[offset],image.rgb[offset+1],image.rgb[offset+2]);
            c *= (2*pi*pi/(w*h))*r;
            const float b[] = {0.282095f,0.488603f*x,0.488603f*y,0.488603f*z,
                1.092548f*x*y,1.092548f*y*z,1.092548f*z*x,0.315392f*(3*y*y-1),0.546274f*(x*x-z*z)};
            for (int k=0;k<9;++k) sh[k] += c * (b[k]*(k==0 ? 1.f : k<4 ? 2.f/3.f : 0.25f));
        }
    }
    return sh;
}

// Split-sum specular BRDF. Shared read-only table across preview and export.
inline const std::array<float,64*64*2>& brdfLut() {
    static const auto table = [] {
        std::array<float,64*64*2> lut{};
        for(int y=0;y<64;++y) {
            const float rough = (y+0.5f)/64, a = rough*rough, k = a*0.5f;
            for(int s=0;s<128;++s) {
                float u = (s+0.5f)/128;
                float nh = std::sqrt((1-u)/(1+(a*a-1)*u));
                float hx = std::sqrt(std::max(0.f,1-nh*nh))*std::cos(s*2.39996323f);
                for(int x=0;x<64;++x) {
                    float nv = (x+0.5f)/64;
                    float vh = std::max(0.f,std::sqrt(1-nv*nv)*hx+nv*nh);
                    float nl = 2*vh*nh-nv;
                    if(nl<=0) continue;
                    float g = nl/((1-k)*nl+k)/((1-k)*nv+k)*vh/nh;
                    float f = std::pow(std::max(0.f,1-vh),5.f);
                    lut[(y*64+x)*2] += (1-f)*g/128;
                    lut[(y*64+x)*2+1] += f*g/128;
                }
            }
        }
        return lut;
    }();
    return table;
}
}
