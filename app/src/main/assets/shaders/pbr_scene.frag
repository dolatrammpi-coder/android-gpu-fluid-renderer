#version 310 es
precision highp float;
precision highp int;

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
in vec2 vUV1;
in vec4 vTangent;
in vec4 vColor;
in vec4 vLightSpacePos;
in float vLocalY;

uniform int uEditorSelected;
uniform int uDisplaceWater;
uniform int uNatural, uPro, uFiltered, uDecoded, uSurface, uLightCount;
uniform vec4 uLamp[4], uPower[4], uCone[4];
uniform vec3 uSH[9];
uniform highp sampler2D uBrdf, uBankColor, uBankDepth;
uniform mat4 uProjection, uView, uInvProj;
uniform sampler2D uAlbedoTex;
uniform sampler2D uMap0, uMap1, uMap2, uMap3;
uniform mat3 uMapUV[6];
uniform int uMapSet[6];
uniform vec4 uLayer, uSheen;
uniform sampler2D uNormalTex;
uniform sampler2D uMetallicRoughnessTex;
uniform sampler2D uAoTex;
uniform sampler2D uEmissiveTex;
uniform highp sampler2D uHdriTex;
uniform highp sampler2D uWetnessTex;
uniform highp sampler2D uWetMudAlbedoTex; // wave texture on dynamic water draws
uniform vec4 uWaveBounds;
uniform vec2 uObjectWetLine; // height in world Y, retained wetness
uniform highp sampler2D uShadowMap;
uniform int uShadowsEnabled;
uniform float uShadowSoftness;
uniform float uShadowBias;
uniform float uShadowSlopeBias;
uniform vec4 uFogParams; // rgb = fog color, a = density
uniform float uFogStart;
uniform float uFogHeightFalloff;
uniform float uFoliageSss;
uniform int uIsFoliage;
uniform int uIsWater;
uniform int uFitShoreline;
uniform vec4 uShorelineBounds; // world min x,z and size x,z
uniform int uWaterImpactCount;
uniform vec4 uWaterContacts[4]; // world XZ origin, collision radius, impact strength
uniform float uWaterContactAges[4];
uniform int uBodyWaterCount;
uniform vec4 uBodyWaterPackets[16]; // origin XZ, radius, strength
uniform vec4 uBodyWaterMotion[16]; // relative motion direction XZ, age, collision/entry flag
uniform vec4 uWaterWaveParams; // amplitude, wavelength, speed scale, unused
uniform vec2 uWaterWaveDirection;
uniform vec2 uWaterCurrentVelocity; // world XZ m/s, shared with buoyancy drag
uniform float uCanopyDapple;
uniform float uSceneTime;
uniform mat3 uBaseUvTransform;
uniform mat3 uNormalUvTransform;
uniform mat3 uMrUvTransform;
uniform mat3 uAoUvTransform;
uniform mat3 uEmissiveUvTransform;
uniform int uBaseUvSet;
uniform int uNormalUvSet;
uniform int uMrUvSet;
uniform int uAoUvSet;
uniform int uEmissiveUvSet;
uniform int uAlphaMode;
uniform int uUnlit;
uniform int uHasNormals;
uniform int uHasWetMudTexture;
uniform float uAlphaCutoff;
uniform float uOcclusionStrength;
uniform float uEnvironmentMaxLod;
uniform vec4 uBaseColorFactor;
uniform vec3 uEmissiveFactor;
uniform vec4 uMaterialFactors; // metallic, roughness, normal scale, terrain
uniform vec4 uTerrainBounds;  // minX, minZ, sizeX, sizeZ
uniform vec3 uCameraPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
// Cinema Clay-to-Code Reveal uniforms (v1.3.0)
uniform float uClayRevealEnabled;
uniform float uClayProgress;
uniform vec3 uClayColor;
uniform float uClayRoughness;
uniform vec3 uRevealAxis;
uniform vec2 uRevealRange;
uniform vec3 uRevealEdgeColor;
uniform float uRevealEdgeWidth;

layout(location = 0) out vec4 outColor;
const float PI = 3.14159265359;

vec3 srgbToLinear(vec3 color) {
    return mix(color / 12.92, pow((color + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), color));
}
vec2 textureUV(mat3 transform, int set) { return (transform * vec3(set == 1 ? vUV1 : vUV, 1.0)).xy; }
vec2 layerUV(int i) { return textureUV(uMapUV[i],uMapSet[i]); }
vec3 safeNormalize(vec3 value, vec3 fallback) {
    float lengthSquared = dot(value, value);
    return lengthSquared > 1e-16 ? value * inversesqrt(lengthSquared) : fallback;
}
vec2 dirToEquirectUV(vec3 d) {
    vec3 n = normalize(d);
    return vec2(atan(n.z, n.x) / (2.0 * PI) + 0.5, 0.5 - asin(clamp(n.y, -1.0, 1.0)) / PI);
}
float D_GGX(float nh, float roughness) {
    float a = roughness * roughness, a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-7);
}
float G_SchlickGGX(float nv, float roughness) {
    float r = roughness + 1.0, k = r * r / 8.0;
    return nv / max(nv * (1.0 - k) + k, 1e-6);
}
vec3 fresnel(float cosine, vec3 f0) { return f0 + (1.0 - f0) * pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0); }

float computeCanopyDapple(vec3 worldPos, vec3 sunDir, float timeSec) {
    // Project world position onto a plane perpendicular to sun rays for swaying leaf-dapple light
    vec3 upVec = abs(sunDir.y) > 0.95 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
    vec3 rightVec = normalize(cross(upVec, sunDir));
    vec3 fwdVec = cross(sunDir, rightVec);
    vec2 p = vec2(dot(worldPos, rightVec), dot(worldPos, fwdVec));
    vec2 sway = vec2(sin(timeSec * 0.85 + p.y * 0.4), cos(timeSec * 0.70 + p.x * 0.4)) * 0.14;
    vec2 q = p * 1.15 + sway;
    float w1 = sin(q.x * 1.7 + sin(q.y * 1.3)) * cos(q.y * 1.5 - cos(q.x * 1.1));
    float w2 = sin((q.x + q.y) * 2.9 + timeSec * 0.35) * 0.5;
    float pattern = clamp(0.62 + 0.32 * w1 + 0.18 * w2, 0.25, 1.15);
    return pattern;
}

float computeShadow(vec4 lightSpacePos, float nl) {
    vec3 projCoords = lightSpacePos.xyz / max(lightSpacePos.w, 1e-6);
    projCoords = projCoords * 0.5 + 0.5;
    if (projCoords.z > 1.0 || projCoords.z < 0.0 ||
        projCoords.x < 0.0 || projCoords.x > 1.0 ||
        projCoords.y < 0.0 || projCoords.y > 1.0) {
        return 0.0;
    }
    float bias = max(uShadowSlopeBias * (1.0 - nl), uShadowBias);
    if (uShadowSoftness <= 0.0) return projCoords.z - bias > texture(uShadowMap, projCoords.xy).r ? 1.0 : 0.0;
    vec2 texelSize = 1.0 / vec2(textureSize(uShadowMap, 0));
    float shadow = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float pcfDepth = texture(uShadowMap, projCoords.xy + vec2(x, y) * texelSize * uShadowSoftness).r;
            shadow += (projCoords.z - bias > pcfDepth) ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

vec3 diffuseLight(vec3 n) {
    vec3 c = 0.282095*uSH[0]+0.488603*(n.x*uSH[1]+n.y*uSH[2]+n.z*uSH[3])
           + 1.092548*(n.x*n.y*uSH[4]+n.y*n.z*uSH[5]+n.z*n.x*uSH[6])
           + 0.315392*(3.0*n.y*n.y-1.0)*uSH[7]+0.546274*(n.x*n.x-n.z*n.z)*uSH[8];
    return max(c,vec3(0));
}
vec3 specLight(vec3 r, float rough) {
    if (uFiltered!=0 || uPro==0 || uEnvironmentMaxLod<2.0 || rough<0.1)
        return textureLod(uHdriTex,dirToEquirectUV(r),rough*uEnvironmentMaxLod).rgb;
    // Approximate GGX convolution for HDR files without a prefiltered mip chain.
    vec3 t = normalize(cross(abs(r.y)<0.95 ? vec3(0,1,0) : vec3(1,0,0),r)), b = cross(r,t);
    vec3 sum = vec3(0);
    float weight=0.0, a=rough*rough;
    float lod = max(0.0,uEnvironmentMaxLod+log2(a)-3.5);
    for(int i=0;i<12;++i) {
        float u=(float(i)+0.5)/12.0, phi=float(i)*2.39996323;
        float z=sqrt((1.0-u)/(1.0+(a*a-1.0)*u));
        vec3 h=r*z + (t*cos(phi)+b*sin(phi))*sqrt(max(0.0,1.0-z*z));
        vec3 l=reflect(-r,h);
        float w=max(dot(r,l),0.0);
        sum+=textureLod(uHdriTex,dirToEquirectUV(l),lod).rgb*w;
        weight+=w;
    }
    return sum/max(weight,1e-4);
}
// Smooth non-periodic variation for foam density. Advection uses the same
// world-space current coordinates as the water simulation.
float foamHash(vec2 p) {
    vec3 q=fract(vec3(p.xyx)*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
float foamNoise(vec2 p) {
    vec2 i=floor(p), f=fract(p);
    f=f*f*(3.0-2.0*f);
    return mix(mix(foamHash(i),foamHash(i+vec2(1,0)),f.x),
               mix(foamHash(i+vec2(0,1)),foamHash(i+vec2(1,1)),f.x),f.y);
}
// PRISM_WATER_OPTICS_BEGIN
float bankDepth(vec2 uv) {
    float z=textureLod(uBankDepth,uv,0.0).r;
    vec4 p=uInvProj*vec4(uv*2.0-1.0,z*2.0-1.0,1);
    return -p.z/max(p.w,1e-6);
}
bool waterProject(vec3 p,out vec2 uv) {
    vec4 clip=uProjection*vec4(p,1);
    uv=clip.xy/max(clip.w,1e-6)*.5+.5;
    vec2 border=1.5/vec2(textureSize(uBankDepth,0));
    return clip.w>0.0 && abs(clip.z)<clip.w &&
        all(greaterThan(uv,border)) && all(lessThan(uv,1.0-border));
}
// A hit needs a front-to-back depth crossing, then a refined location.
// Reject rays that start inside opaque geometry instead of reflecting self hits.
vec3 waterTrace(vec3 origin,vec3 ray) {
    float previous=0.025,stepSize=.035;
    vec2 uv;
    vec3 start=origin+ray*previous;
    if(!waterProject(start,uv))return vec3(0);
    float before=-start.z-bankDepth(uv);
    if(before>-.002)return vec3(0);
    for(int i=0;i<40;++i) {
        float distance=previous+stepSize;
        vec3 point=origin+ray*distance;
        if(!waterProject(point,uv))break;
        float after=-point.z-bankDepth(uv);
        if(after>=0.0 && before<0.0) {
            float lo=previous,hi=distance;
            for(int j=0;j<6;++j) {
                float mid=(lo+hi)*.5;
                vec3 q=origin+ray*mid;
                vec2 at;
                if(!waterProject(q,at))return vec3(0);
                if(-q.z-bankDepth(at)>=0.0)hi=mid;else lo=mid;
            }
            vec3 q=origin+ray*hi;
            waterProject(q,uv);
            float gap=-q.z-bankDepth(uv);
            float tolerance=.025+.003*hi;
            float valid=1.0-smoothstep(tolerance,tolerance*2.0,abs(gap));
            valid*=1.0-smoothstep(.995,1.0,textureLod(uBankDepth,uv,0.0).r);
            float edge=min(min(uv.x,1.0-uv.x),min(uv.y,1.0-uv.y));
            return vec3(uv,valid*smoothstep(.015,.08,edge));
        }
        before=after;previous=distance;
        stepSize=min(.35,stepSize*1.12);
    }
    return vec3(0);
}
vec3 riverReflection(vec3 origin,vec3 ray,vec3 sky) {
    if(uPro==0)return sky;
    vec3 hit=waterTrace(origin,normalize(ray));
    return mix(sky,textureLod(uBankColor,hit.xy,0.0).rgb,hit.z);
}
// Compare scene depth with the water plane at the CANDIDATE pixel. Using the
// original pixel depth makes above-water walls leak into refracted pixels.
float waterGap(vec2 uv,vec3 eye,vec3 planeNormal) {
    vec4 a=uInvProj*vec4(uv*2.0-1.0,-1,1);
    vec4 b=uInvProj*vec4(uv*2.0-1.0,1,1);
    vec3 nearPoint=a.xyz/a.w,dir=b.xyz/b.w-nearPoint;
    float denom=dot(planeNormal,dir);
    if(abs(denom)<1e-6)return 0.0;
    vec3 water=nearPoint+dir*(dot(planeNormal,eye-nearPoint)/denom);
    return bankDepth(uv)+water.z;
}
vec2 waterRefractUV(vec2 uv,vec2 offset,vec3 eye,vec3 planeNormal) {
    vec2 pixel=1.0/vec2(textureSize(uBankDepth,0));
    vec2 target=clamp(uv+offset,pixel,1.0-pixel);
    // Smoothly shorten offsets before they sample a foreground silhouette.
    float lo=0.0,hi=1.0;
    if(waterGap(target,eye,planeNormal)<.02) {
        for(int i=0;i<5;++i) {
            float mid=(lo+hi)*.5;
            if(waterGap(mix(uv,target,mid),eye,planeNormal)>.02)lo=mid;else hi=mid;
        }
        target=mix(uv,target,lo);
    }
    float confidence=smoothstep(.005,.06,max(0.0,waterGap(target,eye,planeNormal)));
    return mix(uv,target,confidence);
}
// PRISM_WATER_OPTICS_END
// PRISM_WAVE_KERNELS_BEGIN
vec2 prismCurrentCoordinates(vec2 point, float seconds) {
    float speed = length(uWaterCurrentVelocity);
    vec2 along = speed > 0.000001 ? uWaterCurrentVelocity / speed : vec2(0.0, 1.0);
    vec2 across = vec2(along.y, -along.x);
    vec2 advected = point - uWaterCurrentVelocity * seconds;
    return vec2(dot(advected, across), dot(advected, along));
}
vec4 prismAmbientWave(vec2 point, float seconds) {
    point -= uWaterCurrentVelocity * seconds;
    vec2 d = normalize(uWaterWaveDirection);
    vec2 e = vec2(0.6 * d.x - 0.8 * d.y, 0.8 * d.x + 0.6 * d.y);
    float k = 6.2831853 / uWaterWaveParams.y;
    float a = sqrt(9.81 * k) * uWaterWaveParams.z;
    float b = sqrt(9.81 * k * 1.7) * uWaterWaveParams.z;
    float p = dot(point, d) * k - a * seconds;
    float q = dot(point, e) * (k * 1.7) - b * seconds + 0.7;
    return uWaterWaveParams.x * vec4(sin(p) + 0.35 * sin(q),
        k * (d * cos(p) + 0.595 * e * cos(q)), -a * cos(p) - 0.35 * b * cos(q));
}
vec3 prismImpactWave(vec4 hit, float age, vec2 point) {
    if (age < 0.0 || age >= 2.8) return vec3(0.0);
    vec2 offset = point - hit.xy - uWaterCurrentVelocity * age;
    float r = length(offset);
    float front = hit.z * 0.55 + age * 1.90;
    float width = 0.48 + 0.45 * hit.z + 0.20 * age;
    float band = r - front;
    if (abs(band) >= 3.0 * width) return vec3(0.0);
    float k = 6.28 / clamp(0.34 + hit.z * 1.05, 0.35, 1.6);
    float phase = band * k;
    float life = 1.0 - smoothstep(2.15, 2.8, age);
    float amp = hit.w * clamp(0.055 + 0.085 * hit.z, 0.055, 0.14);
    amp *= exp(-age * 0.72 - (band / width) * (band / width)) * life;
    amp *= smoothstep(0.03, 0.16, r);
    float gradient = amp * (-k * sin(phase) - 2.0 * band / (width * width) * cos(phase));
    return vec3(amp * cos(phase), offset / max(r, 0.03) * gradient);
}
// PRISM_WAVE_KERNELS_END

void main() {
    vec4 base = texture(uAlbedoTex, textureUV(uBaseUvTransform, uBaseUvSet));
    float alpha = base.a * uBaseColorFactor.a * vColor.a;
    if (uAlphaMode == 1 && alpha < uAlphaCutoff) discard;
    if (uAlphaMode == 2 && alpha <= 0.001) discard;
    if (uAlphaMode != 2) alpha = 1.0;
    vec3 albedo = ((uDecoded & 1)!=0 ? base.rgb : srgbToLinear(base.rgb)) * uBaseColorFactor.rgb * vColor.rgb;
    if (uUnlit != 0) { outColor = vec4(uEditorSelected!=0 ? mix(albedo,vec3(1,.6,.02),.4) : albedo, alpha); return; }
    vec4 mr = texture(uMetallicRoughnessTex, textureUV(uMrUvTransform, uMrUvSet));
    float roughness = clamp(mr.g * uMaterialFactors.y, 0.045, 1.0);
    float metallic = clamp(mr.b * uMaterialFactors.x, 0.0, 1.0);
    float ao = mix(1.0, texture(uAoTex, textureUV(uAoUvTransform, uAoUvSet)).r, uOcclusionStrength);
    vec3 em = texture(uEmissiveTex, textureUV(uEmissiveUvTransform, uEmissiveUvSet)).rgb;
    vec3 emissive = ((uDecoded & 2)!=0 ? em : srgbToLinear(em)) * uEmissiveFactor;

    vec3 geometric = safeNormalize(cross(dFdx(vWorldPos), dFdy(vWorldPos)), vec3(0.0, 1.0, 0.0));
    vec3 N = uHasNormals != 0 ? safeNormalize(vNormal, geometric) : (gl_FrontFacing ? geometric : -geometric);
    if (!gl_FrontFacing) N = -N;
    // Derivatives use the normal texture's own UV set and transform. This also
    // handles KHR_texture_transform rotations, missing tangents and skinning.
    vec2 normalUV = textureUV(uNormalUvTransform, uNormalUvSet);
    vec2 uvDx = dFdx(normalUV), uvDy = dFdy(normalUV);
    float uvDet = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
    vec3 T, B;
    if (abs(uvDet) > 1e-10) {
        vec3 dpDx = dFdx(vWorldPos), dpDy = dFdy(vWorldPos);
        T = (dpDx * uvDy.y - dpDy * uvDx.y) / uvDet;
        B = (dpDy * uvDx.x - dpDx * uvDy.x) / uvDet;
        T = safeNormalize(T - N * dot(T, N), vec3(1.0, 0.0, 0.0));
        B = safeNormalize(cross(N, T), vec3(0.0, 0.0, 1.0)) * (dot(cross(N, T), B) < 0.0 ? -1.0 : 1.0);
    } else {
        vec3 fallbackT = abs(N.y) < 0.95 ? cross(vec3(0.0, 1.0, 0.0), N) : cross(vec3(1.0, 0.0, 0.0), N);
        T = safeNormalize(vTangent.xyz - N * dot(vTangent.xyz, N), normalize(fallbackT));
        B = cross(N, T) * vTangent.w;
    }
    vec3 coatNormal=N;
    vec2 coatUV=layerUV(4);
    vec2 cx=dFdx(coatUV), cy=dFdy(coatUV);
    float det=cx.x*cy.y-cx.y*cy.x;
    if(uIsWater==0 && uLayer.x>0.0 && (uDecoded & 8)!=0 && uMaterialFactors.w<0.5) {
        vec3 tangent=T, bitangent=B;
        if(abs(det)>1e-9) {
            tangent=(dFdx(vWorldPos)*cy.y-dFdy(vWorldPos)*cx.y)/det;
            tangent=safeNormalize(tangent-N*dot(N,tangent),T);
            bitangent=cross(N,tangent)*sign(det)*(gl_FrontFacing?1.0:-1.0);
        }
        vec3 mapped=texture(uWetnessTex,coatUV).xyz*2.0-1.0;
        mapped.xy*=uLayer.w;
        coatNormal=safeNormalize(mat3(tangent,bitangent,N)*mapped,N);
    }
    vec3 mappedNormal = texture(uNormalTex, normalUV).xyz * 2.0 - 1.0;
    mappedNormal.xy *= uMaterialFactors.z;
    N = safeNormalize(mat3(T, B, N) * mappedNormal, N);

    // Native Clay-to-Code Reveal: smooth global blend or world-space scanline sweep
    float revealMask = 1.0;
    vec3 revealGlow = vec3(0.0);
    if (uClayRevealEnabled > 0.5) {
        float progress = clamp(uClayProgress, 0.0, 1.0);
        if (uRevealRange.y > uRevealRange.x) {
            float axisPos = dot(vWorldPos, safeNormalize(uRevealAxis, vec3(1.0, 0.0, 0.0)));
            float edgeW = max(uRevealEdgeWidth, 0.005);
            float front = mix(uRevealRange.x - edgeW, uRevealRange.y + edgeW, progress);
            revealMask = 1.0 - smoothstep(front - edgeW, front + edgeW, axisPos);
            float sweepActive = step(0.001, progress) * step(progress, 0.999);
            float glowBand = exp(-pow((axisPos - front) / max(edgeW * 0.42, 0.002), 2.0)) * sweepActive;
            revealGlow = uRevealEdgeColor * glowBand * 2.4;
        } else {
            revealMask = progress;
        }
        vec3 clayLinear = srgbToLinear(uClayColor);
        albedo = mix(clayLinear, albedo, revealMask);
        roughness = mix(clamp(uClayRoughness, 0.045, 1.0), roughness, revealMask);
        metallic = mix(0.0, metallic, revealMask);
        emissive = emissive * revealMask + revealGlow;
    }

    if (uObjectWetLine.y > 0.0 && uIsWater==0 && uNatural!=0) {
        float band = vWorldPos.y-uObjectWetLine.x;
        float wet = (1.0-smoothstep(-0.015,0.085,band))*uObjectWetLine.y;
        albedo *= 1.0 - 0.30*wet*(1.0-metallic);
        roughness = mix(roughness,min(roughness,0.22),0.82*wet);
    }

    float waterFilm = 0.0, filmDepth = 0.0;
    vec3 filmNormal = vec3(0.0, 1.0, 0.0);
    if (uMaterialFactors.w > 0.5) {
        vec2 wetUV = (vWorldPos.xz - uTerrainBounds.xy) / max(uTerrainBounds.zw, vec2(1e-4));
        if (all(greaterThanEqual(wetUV, vec2(0.0))) && all(lessThanEqual(wetUV, vec2(1.0)))) {
            vec4 wet = texture(uWetnessTex, wetUV);
            float wetness = clamp(wet.r, 0.0, 1.0), mud = clamp(wet.a, 0.0, 1.0);
            // V7's green channel is film depth in metres, not an opacity mask.
            filmDepth = max(wet.g, 0.0);
            waterFilm = smoothstep(0.0007, 0.012, filmDepth);
            vec3 mudAlbedo = uHasWetMudTexture != 0 ? srgbToLinear(texture(uWetMudAlbedoTex, vUV * 1.15).rgb) : albedo;
            albedo = mix(albedo, mudAlbedo * 0.62, clamp(wetness * 0.62 + mud * 0.19, 0.0, 0.82));
            albedo *= mix(1.0, 0.58, wetness);
            roughness = mix(roughness, 0.14, wetness * 0.85);
            roughness = mix(roughness, 0.24, waterFilm);
            vec2 d = 1.0 / vec2(textureSize(uWetnessTex, 0));
            float bx = texture(uWetnessTex, wetUV + vec2(d.x, 0.0)).b - texture(uWetnessTex, wetUV - vec2(d.x, 0.0)).b;
            float bz = texture(uWetnessTex, wetUV + vec2(0.0, d.y)).b - texture(uWetnessTex, wetUV - vec2(0.0, d.y)).b;
            filmNormal = normalize(vec3(-0.085 * bx, 1.0, -0.085 * bz));
            N = normalize(mix(N, filmNormal, waterFilm * 0.65));
        }
    }
    // Stylized diorama foliage shading: warm sunlit crown tops + rich cool-purple shadow undersides
    float crownTopMask = 0.5;
    if (uNatural == 0 && uIsFoliage != 0) {
        float v1 = sin(vWorldPos.x * 0.45 + vWorldPos.z * 0.38) * cos(vWorldPos.z * 0.52 - vWorldPos.x * 0.31);
        float v2 = sin((vWorldPos.x - vWorldPos.z) * 2.1 + vWorldPos.y * 1.8);
        float patchVar = clamp(0.5 + 0.30 * v1 + 0.20 * v2, 0.0, 1.0);
        // Crown height + upward normal mask creates sculpted 3D volume instead of flat leaf cards
        float hGrad = smoothstep(0.15, 2.2, max(vLocalY, 0.0));
        float nUp = clamp(N.y * 0.5 + 0.5, 0.0, 1.0);
        crownTopMask = clamp(hGrad * 0.55 + nUp * 0.45, 0.0, 1.0);
        vec3 coolShade = vec3(0.84, 0.85, 0.96);
        vec3 warmCrown = vec3(1.22, 1.12, 0.92);
        albedo *= mix(coolShade, warmCrown, clamp(crownTopMask * 0.72 + patchVar * 0.28, 0.0, 1.0));
        float heightAo = mix(0.72, 1.08, hGrad);
        float crownAo = mix(0.80, 1.08, nUp);
        ao *= clamp(heightAo * crownAo, 0.64, 1.0);
        roughness = clamp(max(roughness, 0.72), 0.045, 1.0);
    } else if (uNatural == 0 && uMaterialFactors.w > 0.5) {
        // Subtle organic moss/soil micro-variation on terrain ground
        float g1 = sin(vWorldPos.x * 1.3 + cos(vWorldPos.z * 1.1)) * cos(vWorldPos.z * 1.5);
        float g2 = sin((vWorldPos.x + vWorldPos.z) * 3.7);
        albedo *= mix(vec3(0.88, 0.90, 0.84), vec3(1.08, 1.04, 0.92), clamp(0.5 + 0.35 * g1 + 0.15 * g2, 0.0, 1.0));
    }

    vec3 V = abs(uProjection[3][3]-1.0)<0.01
        ? safeNormalize(vec3(uView[0][2],uView[1][2],uView[2][2]),N)
        : safeNormalize(uCameraPos - vWorldPos, N);
    vec3 L = safeNormalize(uSunDir, vec3(0.0, 1.0, 0.0));
    vec3 H = safeNormalize(V + L, N);
    float nv = max(dot(N, V), 1e-4), nl = max(dot(N, L), 0.0);
    float nh = max(dot(N, H), 0.0), hv = max(dot(H, V), 0.0);
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 F = fresnel(hv, f0);
    float D = D_GGX(nh, roughness);
    if (uSurface==4) {
        float ax=max(0.025,roughness*roughness*1.65), ay=max(0.025,roughness*roughness*0.61);
        vec3 axis=safeNormalize(T-N*dot(T,N),T);
        vec3 q=vec3(dot(H,axis)/ax,dot(H,cross(N,axis))/ay,nh);
        float d=dot(q,q);
        D=1.0/max(PI*ax*ay*d*d,1e-6);
    }
    float G = G_SchlickGGX(nv, roughness) * G_SchlickGGX(nl, roughness);
    vec3 specular = D * G * F / max(4.0 * nv * nl, 1e-4);
    float shadow = uShadowsEnabled != 0 ? computeShadow(vLightSpacePos, nl) : 0.0;
    float dapple = uCanopyDapple > 0.001 ? mix(1.0, computeCanopyDapple(vWorldPos, L, uSceneTime), clamp(uCanopyDapple, 0.0, 1.0)) : 1.0;
    // Stylized wrap lighting for foliage so canopies read as soft 3D puffs instead of harsh flat planes
    float foliageWrapNl = (uIsFoliage != 0) ? clamp((dot(N, L) + 0.42) / 1.42, 0.0, 1.0) : nl;
    float shadowStrength = (uIsFoliage != 0) ? 0.46 : 0.70;
    vec3 direct = ((1.0 - F) * (1.0 - metallic) * albedo / PI * foliageWrapNl + specular * nl) * uSunColor * (1.0 - shadow * shadowStrength) * dapple;
    if (uNatural!=0) {
        float wrap = uSurface==1 ? 0.22 : 0.0;
        vec3 diffuse = (1.0-F)*(1.0-metallic)*albedo/PI*max(0.0,(dot(N,L)+wrap)/(1.0+wrap));
        if (uSurface==2) diffuse+=albedo*pow(1.0-clamp(hv,0.0,1.0),5.0)*nl*0.55;
        if (uSurface==3) {
            vec3 coatF=fresnel(hv,vec3(0.04));
            specular=specular*(1.0-coatF)+coatF*D_GGX(nh,0.22)*G/max(4.0*nv*nl,1e-4);
            diffuse*=1.0-coatF;
        }
        direct=(diffuse+specular*nl)*uSunColor*(1.0-shadow)*dapple;
    }
    for(int i=0;i<uLightCount;++i) {
        vec3 delta=uLamp[i].xyz-vWorldPos;
        float dist=length(delta);
        if(dist>=uLamp[i].w) continue;
        vec3 l=delta/max(dist,1e-5), h=safeNormalize(l+V,N);
        float falloff=1.0-pow(dist/uLamp[i].w,4.0);
        falloff=falloff*falloff/max(0.01,dist*dist);
        if(uPower[i].w>=0.0) falloff*=smoothstep(uPower[i].w,uCone[i].w,dot(-l,uCone[i].xyz));
        float ndl=max(0.0,dot(N,l));
        vec3 f=fresnel(max(dot(h,V),0.0),f0);
        vec3 spec=f*D_GGX(max(dot(h,N),0.0),roughness)*G_SchlickGGX(nv,roughness)*G_SchlickGGX(ndl,roughness)/max(4.0*nv*ndl,1e-4);
        direct+=((1.0-f)*(1.0-metallic)*albedo/PI+spec)*uPower[i].rgb*ndl*falloff;
    }
    vec3 envDiffuse = textureLod(uHdriTex, dirToEquirectUV(N), uEnvironmentMaxLod).rgb;
    vec3 envSpecular = textureLod(uHdriTex, dirToEquirectUV(reflect(-V, N)), roughness * uEnvironmentMaxLod).rgb;
    vec3 envF = fresnel(nv, f0);
    // Stylized hemisphere bounce: cool violet-blue shadow underside + warm sunlit sky fill
    float hemi = clamp(N.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 hemiLight = (uIsFoliage != 0)
        ? mix(vec3(0.28, 0.30, 0.56), vec3(0.56, 0.62, 0.80), hemi)
        : mix(vec3(0.30, 0.28, 0.32), vec3(0.42, 0.56, 0.82), hemi);
    float ambScale = (uIsFoliage != 0) ? 0.56 : 0.46;
    vec3 ambient = ((1.0 - envF) * (1.0 - metallic) * albedo * (envDiffuse * ambScale + hemiLight * ((uIsFoliage != 0) ? 0.46 : 0.22)) +
                    envF * envSpecular * mix(0.85, 0.2, roughness)) * ao;
    if(uNatural!=0) {
        vec2 brdf=texture(uBrdf,vec2(nv,roughness)).rg;
        ambient=((1.0-envF)*(1.0-metallic)*albedo*diffuseLight(N)
                 +specLight(reflect(-V,N),roughness)*(f0*brdf.x+brdf.y))*ao;
    }
    vec3 foliageSss = vec3(0.0);
    if (uIsFoliage != 0 && uFoliageSss > 0.001) {
        float backLight = pow(clamp(dot(V, -L), 0.0, 1.0), 2.4);
        float wrapLight = clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0);
        float rimGlow = pow(clamp(1.0 - nv, 0.0, 1.0), 2.6) * crownTopMask;
        // Preserve vibrant autumn orange/gold/red hues while adding warm golden sunlit rim
        vec3 sssTint = uNatural!=0 ? albedo : albedo * vec3(1.26, 1.10, 0.76);
        foliageSss = sssTint * uSunColor * (backLight * 0.55 + wrapLight * 0.26 + rimGlow * 0.28) * (0.35 + 0.65 * crownTopMask) * uFoliageSss * (1.0 - shadow * 0.35);
    }
    vec3 result = direct + ambient + foliageSss + emissive;
    if(uNatural!=0 && uIsWater==0) {
        // Thin glass transmits the opaque scene. Keep the surface reflection.
        if(uLayer.z>0.0) {
            float amount=clamp(uLayer.z*texture(uMap3,layerUV(3)).r,0.0,1.0)*(1.0-metallic)*revealMask;
            vec2 pixel=1.0/vec2(textureSize(uBankColor,0));
            vec2 uv=gl_FragCoord.xy*pixel;
            vec2 radius=pixel*(roughness*roughness*10.0);
            vec3 behind=texture(uBankColor,uv).rgb*0.4;
            behind+=0.15*(texture(uBankColor,uv+radius).rgb+texture(uBankColor,uv-radius).rgb+
                         texture(uBankColor,uv+vec2(radius.x,-radius.y)).rgb+texture(uBankColor,uv+vec2(-radius.x,radius.y)).rgb);
            vec3 reflection=specLight(reflect(-V,N),roughness)*envF+specular*nl*uSunColor*(1.0-shadow);
            result=mix(result,behind*albedo*(1.0-envF)+reflection+emissive,amount);
        }
        if(any(greaterThan(uSheen.rgb,vec3(0.0)))) {
            vec3 tint=texture(uMap2,layerUV(2)).rgb;
            tint=uSheen.rgb*((uDecoded & 4)!=0 ? tint : srgbToLinear(tint))*revealMask;
            float sr=clamp(uSheen.a*(uMaterialFactors.w<0.5 ? texture(uWetMudAlbedoTex,layerUV(5)).a : 1.0),0.07,1.0);
            float inv=1.0/(sr*sr);
            float charlie=(2.0+inv)*pow(max(1.0-nh*nh,0.0),0.5*inv)/(2.0*PI);
            float visibility=0.25/max(nl+nv-nl*nv,0.001);
            float grazing=pow(clamp(1.0-nv,0.0,1.0),3.0);
            result*=1.0-0.25*max(tint.r,max(tint.g,tint.b))*grazing;
            result+=tint*(charlie*visibility*nl*uSunColor*(1.0-shadow)+diffuseLight(N)*ao*(0.08+0.55*grazing));
        }
        if(uLayer.x>0.0) {
            float coat=clamp(uLayer.x*texture(uMap0,layerUV(0)).r,0.0,1.0)*revealMask;
            float cr=clamp(uLayer.y*texture(uMap1,layerUV(1)).g,0.06,1.0);
            float cv=clamp(dot(coatNormal,V),0.001,1.0), cl=max(dot(coatNormal,L),0.0);
            float ch=max(dot(coatNormal,H),0.0);
            float cf=fresnel(cv,vec3(0.04)).r;
            float lobe=D_GGX(ch,cr)*G_SchlickGGX(cv,cr)*G_SchlickGGX(cl,cr)/(4.0*cv);
            vec2 lut=texture(uBrdf,vec2(cv,cr)).rg;
            vec3 glossy=specLight(reflect(-V,coatNormal),cr)*(0.04*lut.x+lut.y);
            glossy+=uSunColor*(1.0-shadow)*lobe*fresnel(hv,vec3(0.04));
            result=result*(1.0-coat*cf)+glossy*coat;
        }
    }
    // Realistic flowing turquoise-cobalt river shader (downstream current streaks, fine ripples, glittering sun facets, wake foam)
    if (uIsWater != 0) {
        float t = uSceneTime;
        vec2 wp = vWorldPos.xz;
        float shoreDepth = 24.0;
        vec2 shoreUV = vec2(0.0);
        if (uFitShoreline != 0) {
            shoreUV = (wp - uShorelineBounds.xy) / uShorelineBounds.zw;
            shoreDepth = texture(uWetnessTex, shoreUV).r;
            if (shoreDepth <= 0.0) discard;
        }
        // World current direction/speed drives both visual advection and body drag.
        vec2 flowUV = prismCurrentCoordinates(wp, t);
        float warp1 = sin(flowUV.x * 0.28 + flowUV.y * 0.14) * 1.45 + cos(flowUV.x * 0.19 - flowUV.y * 0.22 + t * 0.35) * 1.15;
        float warp2 = sin(flowUV.x * 0.62 - flowUV.y * 0.34 + warp1 * 0.5) * 0.65;
        vec2 p = flowUV + vec2(warp1 * 0.55, warp2 * 0.45);

        // 6 non-orthogonal multi-scale moving water wave octaves (stronger downstream ripple detail)
        vec2 d1 = vec2( 0.94,  0.34);
        vec2 d2 = vec2(-0.35,  0.94);
        vec2 d3 = vec2( 0.80, -0.60);
        vec2 d4 = vec2(-0.85, -0.52);
        vec2 d5 = vec2( 0.22,  0.97);
        vec2 d6 = vec2(-0.58,  0.81);

        float w1 = dot(p, d1) * 0.82 - t * 1.15;
        float w2 = dot(p, d2) * 1.55 - t * 1.75;
        float w3 = dot(p, d3) * 2.85 + t * 2.25;
        float w4 = dot(p, d4) * 4.90 - t * 2.95;
        float w5 = dot(p, d5) * 8.40 - t * 3.85;
        float w6 = dot(p, d6) * 13.5 + t * 4.60;

        // Crisp multi-frequency analytical ripple normal
        vec2 slope = d1 * cos(w1) * 0.055
                   + d2 * cos(w2) * 0.048
                   + d3 * cos(w3) * 0.040
                   + d4 * cos(w4) * 0.032
                   + d5 * cos(w5) * 0.024
                   + d6 * cos(w6) * 0.016;
        if (uFitShoreline != 0 && shoreDepth < 0.9) {
            vec2 texel = 1.0 / vec2(textureSize(uWetnessTex, 0));
            vec2 gradient = vec2(
                texture(uWetnessTex, shoreUV + vec2(texel.x, 0.0)).r
                    - texture(uWetnessTex, shoreUV - vec2(texel.x, 0.0)).r,
                texture(uWetnessTex, shoreUV + vec2(0.0, texel.y)).r
                    - texture(uWetnessTex, shoreUV - vec2(0.0, texel.y)).r
            ) / (texel * uShorelineBounds.zw);
            vec2 acrossBank = gradient / max(length(gradient), 0.01);
            vec2 alongBank = vec2(-acrossBank.y, acrossBank.x);
            alongBank *= alongBank.y < 0.0 ? -1.0 : 1.0;
            float band = smoothstep(0.015, 0.12, shoreDepth) * (1.0 - smoothstep(0.28, 0.9, shoreDepth));
            float drift = sin(dot(wp, alongBank) * 2.7 - t * 2.1);
            slope = mix(slope, slope * 0.42 + acrossBank * (0.026 * drift), band);
        }
        if(uNatural!=0)slope*=.08;
        // Sum signed wave heights and their radial derivatives before shading.
        // Crests reinforce crests and cancel troughs in the overlap region.
        float impactHeight = 0.0;
        float contactFoam = 0.0;
        vec2 impactSlope = vec2(0.0);
        for (int i = 0; i < uWaterImpactCount; ++i) {
            vec4 hit = uWaterContacts[i];
            float age = uWaterContactAges[i];
            float r = length(wp - hit.xy - uWaterCurrentVelocity * age);
            vec3 wave = prismImpactWave(hit, age, wp);
            impactHeight += wave.x;
            impactSlope += wave.yz;
            float foam = smoothstep(0.28, 0.84, hit.w) * exp(-age * 6.0);
            foam *= exp(-r * r / max(hit.z * hit.z * 0.6, 0.04));
            contactFoam = max(contactFoam, foam * 0.16);
        }
        // Fixed-tick rigid-body disturbances. Trailing wavelets follow actual
        // water-relative motion; wet collisions add a short foam crown and rings.
        for (int i = 0; i < uBodyWaterCount; ++i) {
            vec4 hit = uBodyWaterPackets[i];
            vec4 motion = uBodyWaterMotion[i];
            vec2 offset = wp - hit.xy - uWaterCurrentVelocity * motion.z;
            float r = length(offset);
            float reach = motion.w > 0.5 ? 3.0 : 1.6;
            if (r > reach + hit.z * 2.0) continue;
            vec3 wave = prismImpactWave(hit,motion.z,wp);
            float fade = motion.w > 0.5 ? 1.0 : 1.0-smoothstep(0.4,0.8,motion.z);
            float behind = dot(offset,-motion.xy) / max(r,0.03);
            float trail = length(motion.xy) < 0.1 ? 1.0 : smoothstep(-0.35,0.30,behind);
            float gain = fade * (motion.w > 0.5 ? 1.0 : 0.70 * trail);
            impactHeight += wave.x * gain;
            impactSlope += wave.yz * gain;
            float front = hit.z * 0.55 + motion.z * 1.90;
            float band = (r-front)/max(0.06,hit.z*0.28);
            float crest = exp(-band*band);
            float foam = hit.w * fade * exp(-motion.z * (motion.w > 0.5 ? 2.5 : 1.2));
            contactFoam = max(contactFoam,foam * crest * (motion.w > 0.5 ? 0.50 : 0.22 * trail));
        }
        if (uWaveBounds.z>0.0) {
            vec2 uv = (wp-uWaveBounds.xy)/uWaveBounds.zw;
            vec4 field = texture(uWetMudAlbedoTex,uv);
            impactHeight += field.x;
            impactSlope += field.yz;
            // Break up fast whitewater into advected patches, keeping calm
            // swells and the signed interference pattern free of white bands.
            vec2 drift=flowUV*vec2(3.8,2.4);
            vec2 warp=vec2(foamNoise(drift*.7),foamNoise(drift*.7+vec2(12.8,5.3)));
            float lace=foamNoise(drift+warp*1.7);
            float fine=foamNoise(drift*2.31+warp);
            float broken=smoothstep(.22,.72,lace*.72+fine*.28);
            float steep = smoothstep(0.27,0.8,length(field.yz));
            contactFoam = clamp(pow(max(field.w,0.0),0.85)*(0.18+0.65*broken)+steep*0.055*broken,0.0,0.68);
        }
        float waveCoverage = uFitShoreline != 0 ? smoothstep(0.015, 0.20, shoreDepth) : 1.0;
        vec4 swell = prismAmbientWave(wp, t);
        slope += swell.yz * waveCoverage;
        slope += impactSlope * (waveCoverage / max(1.0, length(impactSlope) * 1.5));
        vec3 waterN = normalize(vec3(-slope.x, 1.0, -slope.y));
        float wNv = max(dot(waterN, V), 0.02);
        float wNl = max(dot(waterN, L), 0.0);
        vec3 wH = safeNormalize(V + L, waterN);
        float wNh = max(dot(waterN, wH), 0.0);

        // Downstream current ribbons + natural shallow turquoise / deep cobalt depth variation
        float currentStreak = 0.5 + 0.30 * sin(p.x * 0.55 + sin(p.y * 0.22) * 1.4) + 0.20 * cos(p.x * 1.15 - p.y * 0.18);
        float waveHeight = clamp(0.5 + 0.24 * sin(w1) + 0.20 * sin(w2) + 0.16 * sin(w3) + 0.10 * sin(w4), 0.0, 1.0);
        vec3 deepCobalt  = srgbToLinear(vec3(0.02, 0.20, 0.48));
        vec3 midTeal     = srgbToLinear(vec3(0.04, 0.46, 0.64));
        vec3 shallowAqua = srgbToLinear(vec3(0.10, 0.66, 0.72));
        vec3 waterBase   = mix(deepCobalt, midTeal, smoothstep(0.12, 0.82, currentStreak));
        waterBase        = mix(waterBase, shallowAqua, waveHeight * 0.48);

        // Realistic Fresnel reflection of sky/valley HDRI
        vec3 skyRefl = textureLod(uHdriTex, dirToEquirectUV(reflect(-V, waterN)), min(1.0, uEnvironmentMaxLod)).rgb;
        float wFresnel = 0.04 + 0.62 * pow(1.0 - wNv, 4.0);

        // Deep royal-blue cast shadows from viaduct arches (never flat grey)
        vec3 shadowTint = mix(vec3(0.14, 0.34, 0.72), vec3(1.0), 1.0 - shadow * 0.78);

        // Fine sparkling water glints across wave facets (hundreds of tiny crisp highlights, no big blobs)
        float fA = sin(wp.x * 5.2 + (wp.y - t * 2.4) * 3.8 + sin(wp.y * 2.3 + wp.x * 1.7));
        float fB = sin(wp.x * 8.7 - (wp.y - t * 3.1) * 6.4 + cos(wp.x * 3.1 - wp.y * 2.9));
        float fC = sin(wp.x * 13.4 + (wp.y - t * 1.8) * 11.2);
        float microGlint = smoothstep(0.74, 0.96, (fA * 0.5 + 0.5) * (fB * 0.5 + 0.5) * (0.55 + 0.45 * fC));
        vec3 sunSpec = uSunColor * (pow(wNh, 260.0) * 2.8 + pow(wNh, 64.0) * 0.28) * (1.0 - shadow * 0.85)
                     + vec3(0.92, 0.98, 1.0) * microGlint * 0.78 * smoothstep(0.42, 0.88, waveHeight) * (1.0 - shadow * 0.72);

        // Subtle flowing white current foam streaks & ripple lace downstream
        float foamStreak = smoothstep(0.76, 0.95, sin(p.x * 1.4 + sin(p.y * 0.45) * 1.2) * 0.5 + 0.5)
                         * smoothstep(0.58, 0.92, sin(w3) * 0.5 + sin(w5) * 0.5);
        vec3 foamCol = vec3(0.84, 0.95, 0.99) * foamStreak * 0.36 * (1.0 - shadow * 0.55);

        result = mix(waterBase * (0.42 + 0.82 * wNl) * shadowTint, skyRefl * 0.82, clamp(wFresnel, 0.0, 0.52))
               + sunSpec + foamCol;
        if (uNatural!=0) {
            vec2 uv=gl_FragCoord.xy/vec2(textureSize(uBankDepth,0));
            vec3 eye=(uView*vec4(vWorldPos,1)).xyz;
            float thickness=clamp(bankDepth(uv)+eye.z,0.0,12.0);
            thickness = max(0.0, thickness + (uDisplaceWater!=0 ? 0.0 : (impactHeight + swell.x)*waveCoverage) / max(V.y, 0.25));
            if (uFitShoreline != 0) thickness = min(thickness, shoreDepth / max(V.y, 0.25));
            vec2 offset=(mat3(uView)*vec3(waterN.x,0,waterN.z)).xy*min(thickness,1.0)*0.055;
            vec3 eyePlane=mat3(uView)*vec3(0,1,0);
            vec2 refractedUV=waterRefractUV(uv,offset,eye,eyePlane);
            vec3 transmitted=textureLod(uBankColor,refractedUV,0.0).rgb;
            vec3 attenuation=exp(-vec3(0.82,0.32,0.23)*thickness);
            vec3 scatter=vec3(0.012,0.12,0.14)*(0.4+0.6*wNl)*(1.0-0.65*shadow);
            vec3 reflected=riverReflection(eye,mat3(uView)*reflect(-V,waterN),skyRefl);
            float fres=0.0204+0.9796*pow(clamp(1.0-wNv,0.0,1.0),5.0);
            result=mix(mix(scatter,transmitted,attenuation),reflected,fres)
                  +uSunColor*pow(clamp(wNh,0.0,1.0),320.0)*(1.0-shadow)*0.48;
            if (uFitShoreline != 0) {
                float edge = smoothstep(0.0, 0.075, shoreDepth);
                result = mix(textureLod(uBankColor, uv, 0.0).rgb, result, edge);
            }
            alpha=1.0;
        }
        // Approximate crest/trough light focusing. A uniformly lit sky and bed
        // can hide normal-only waves, especially after phone video compression.
        // Use the signed SUM so cancellation also removes this contrast.
        // Keep millimetre-scale returning waves legible while rolling off
        // strong impacts smoothly, without a clipped white rim.
        float signal = impactHeight * waveCoverage;
        float surfaceContrast = exp(uWaveBounds.z>0.0 ? 0.38*tanh(signal*210.0)
                                                       : clamp(signal*8.0,-0.38,0.38));
        result *= surfaceContrast;
        // Contact foam is local to an impact. Wave crests and troughs share
        // the surface normal above, before lighting and refraction.
        result = mix(result, vec3(0.80, 0.90, 0.94), contactFoam * waveCoverage);
    }
    if (uFogParams.a > 0.0001) {
        vec3 toFrag = vWorldPos - uCameraPos;
        float dist = length(toFrag);
        vec3 viewDir = toFrag / max(dist, 1e-4);
        float heightAtten = exp(-max(vWorldPos.y, 0.0) * max(uFogHeightFalloff, 0.0));
        float fogDist = max(dist - max(uFogStart, 0.0), 0.0);
        float fogAmount = clamp((1.0 - exp(-fogDist * uFogParams.a)) * mix(0.45, 1.0, heightAtten), 0.0, 0.82);
        float sunScatter = pow(max(dot(viewDir, L), 0.0), 6.0);
        vec3 sunTint = clamp(uSunColor * 0.35, vec3(0.0), vec3(1.2));
        vec3 fogCol = mix(srgbToLinear(uFogParams.rgb), sunTint, clamp(sunScatter * 0.55, 0.0, 0.65));
        result = mix(result, fogCol, fogAmount);
    }
    if(uEditorSelected!=0) {
        float rim=pow(1.0-max(dot(N,V),0.0),2.0);
        result=mix(result,vec3(1,.62,.02),.22)+vec3(.35,.18,.01)*rim;
    }
    outColor = vec4(result, alpha);
}
