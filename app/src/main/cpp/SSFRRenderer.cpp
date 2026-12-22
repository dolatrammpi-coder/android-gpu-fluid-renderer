#include "SSFRRenderer.h"
#include "json.hpp"
#include "ShaderUtils.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <fstream>

static bool shaderFileExists(const std::string& path) {
    return std::ifstream(path).good();
}

static std::string bundledPostPath(const ProjectConfig& cfg, const std::string& filename) {
    const std::string bundled = cfg.rootDir + "/shaders/_engine_" + filename;
    return shaderFileExists(bundled) ? bundled : cfg.shaderPath(filename);
}

static GLuint makeTex2D(int w, int h, GLenum internalFmt, GLenum fmt, GLenum type, GLenum filter = GL_LINEAR) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, w, h, 0, fmt, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

bool SSFRRenderer::init(const ProjectConfig& cfg, const GpuCapabilities& caps, int width, int height, float fluidScale) {
    release();
    lastError_.clear();
    if (width <= 0 || height <= 0 || width > caps.maxTextureSize || height > caps.maxTextureSize) {
        lastError_ = "Output size exceeds the GPU texture limit";
        return false;
    }
    fluidEnabled_ = cfg.fluidEnabled;
    sceneFormat_ = caps.sceneColorInternalFormat;
    twoSamples_ = cfg.look == 1 && cfg.offline;
    width_ = width;
    height_ = height;
    fluidW_ = std::max(64, int(width * fluidScale));
    fluidH_ = std::max(64, int(height * fluidScale));

    progSkybox_    = ShaderUtils::linkGraphicsProgram(cfg.shaderPath("skybox.vert"), cfg.shaderPath("skybox.frag"));
    if (fluidEnabled_) {
    progDepth_     = ShaderUtils::linkGraphicsProgram(cfg.shaderPath("fluid_depth.vert"), cfg.shaderPath("fluid_depth.frag"));
    progThickness_ = ShaderUtils::linkGraphicsProgram(cfg.shaderPath("fluid_depth.vert"), cfg.shaderPath("fluid_thickness.frag"));
    progSmooth_    = ShaderUtils::linkGraphicsProgram(cfg.shaderPath("quad.vert"), cfg.shaderPath("fluid_smoothing.frag"));
    progWater_     = ShaderUtils::linkGraphicsProgram(cfg.shaderPath("quad.vert"), cfg.shaderPath("water_surface.frag"));
    progSplash_    = ShaderUtils::linkGraphicsProgram(cfg.shaderPath("splash.vert"), cfg.shaderPath("splash.frag"));
    }
    progPostAA_    = ShaderUtils::linkGraphicsProgram(cfg.shaderPath("quad.vert"), bundledPostPath(cfg, "post_aa.frag"));

    if (!progSkybox_ || !progPostAA_ || (fluidEnabled_ &&
        (!progDepth_ || !progThickness_ || !progSmooth_ || !progWater_ || !progSplash_))) {
        lastError_ = "A scene/water shader could not compile or link; see FluidShader in logcat";
        release();
        return false;
    }

    glGenVertexArrays(1, &emptyVao_);
    if (!createTargets(caps)) { release(); return false; }
    return true;
}

bool SSFRRenderer::createTargets(const GpuCapabilities& caps) {
    auto complete = [this](const char* label) {
        GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status == GL_FRAMEBUFFER_COMPLETE) return true;
        lastError_ = std::string(label) + " framebuffer is unsupported (status " + std::to_string(status) + ")";
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return false;
    };
    const GLenum sceneType = caps.sceneColorInternalFormat == GL_RGBA8 ? GL_UNSIGNED_BYTE : GL_HALF_FLOAT;
    // Pass 1: Opaque scene color + 24-bit depth texture
    glGenFramebuffers(1, &fboScene_);
    glBindFramebuffer(GL_FRAMEBUFFER, fboScene_);
    texSceneColor_ = makeTex2D(width_, height_, caps.sceneColorInternalFormat, GL_RGBA, sceneType);
    texSceneDepth_ = makeTex2D(width_, height_, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texSceneColor_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, texSceneDepth_, 0);

    if (!complete("Scene")) return false;
    if (twoSamples_) {
        glGenFramebuffers(1, &fboSample_);
        glBindFramebuffer(GL_FRAMEBUFFER, fboSample_);
        texPrevFrame_ = makeTex2D(width_, height_, sceneFormat_, GL_RGBA, sceneType);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texPrevFrame_, 0);
        if (!complete("Subpixel sample")) return false;
    }
    if (!fluidEnabled_) { glBindFramebuffer(GL_FRAMEBUFFER, 0); return true; }

    // Pass 2 & 4: Fluid linear depth ping-pong FBOs
    glGenRenderbuffers(1, &rboFluidDepth_);
    glBindRenderbuffer(GL_RENDERBUFFER, rboFluidDepth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, fluidW_, fluidH_);
    glGenFramebuffers(2, fboFluidDepth_);
    for (int i = 0; i < 2; ++i) {
        glBindFramebuffer(GL_FRAMEBUFFER, fboFluidDepth_[i]);
        texFluidDepth_[i] = makeTex2D(fluidW_, fluidH_, caps.fluidDepthInternalFormat, GL_RG, caps.fluidDepthInternalFormat == GL_RG32F ? GL_FLOAT : GL_HALF_FLOAT, GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texFluidDepth_[i], 0);
        if (i == 0) {
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rboFluidDepth_);
        }
        if (!complete("Fluid depth")) return false;
    }

    // Pass 3: Additive thickness FBO
    glGenFramebuffers(1, &fboThickness_);
    glBindFramebuffer(GL_FRAMEBUFFER, fboThickness_);
    texThickness_ = makeTex2D(fluidW_, fluidH_, caps.fluidThicknessInternalFormat, GL_RG, GL_HALF_FLOAT);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texThickness_, 0);

    if (!complete("Fluid thickness")) return false;

    // Pass 7 & 8: Composite HDR target
    glGenFramebuffers(1, &fboComposite_);
    glBindFramebuffer(GL_FRAMEBUFFER, fboComposite_);
    texComposite_ = makeTex2D(width_, height_, caps.sceneColorInternalFormat, GL_RGBA, sceneType);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texComposite_, 0);

    if (!complete("Water composite")) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

bool SSFRRenderer::renderFrame(const ProjectConfig& sourceCfg, FluidEngine& fluid, GltfSceneRenderer& scene,
                               int frameIdx, float timeSec, GLuint targetFbo) {
    pickReady_=false;
    auto t0 = std::chrono::steady_clock::now();

    if(!scene.updateAnimation(sourceCfg,timeSec)) {lastError_=scene.getLastError();return false;}
    std::unique_ptr<ProjectConfig> evaluated;
    if(!sourceCfg.sunKeys.empty() || std::any_of(sourceCfg.lightTracks.begin(),sourceCfg.lightTracks.end(),
            [](const auto& track){return track.model>=0 || !track.keys.empty();})) {
        evaluated=std::make_unique<ProjectConfig>(sourceCfg);
        scene.evaluateLights(*evaluated,timeSec);
    }
    const auto& cfg=evaluated?*evaluated:sourceCfg;
    glm::vec3 camPos, camTarget;
    float fovDeg=42.0f,ortho=0.0f;
    cfg.evaluateCamera(timeSec,camPos,camTarget,fovDeg,&ortho);
    const float autoFocusDist = std::max(0.1f, glm::length(camTarget - camPos));

    const auto shot=cfg.editorShot(timeSec);
    if(cfg.editorCameraEnabled && cfg.editorFollowModel>=0) {
        glm::vec3 follow;
        if(scene.editorTarget(cfg.editorFollowModel,cfg.editorFollowNode,follow)) {
            const auto delta=follow-camTarget;camPos+=delta;camTarget=follow;
        }
    }
    auto up=cfg.editorCameraEnabled?shot.up:glm::vec3(0,1,0);
    auto direction=camTarget-camPos;
    if(glm::length(direction)<.001f)direction={0,0,-1};
    if(glm::length(glm::cross(direction,up))<.0001f)up=std::fabs(direction.z)<.5f?glm::vec3(0,0,1):glm::vec3(1,0,0);
    glm::mat4 view = glm::lookAt(camPos,camPos+direction,up);
    const float aspect=cfg.editorCameraEnabled && shot.aspect>0?shot.aspect:float(width_)/float(height_);
    const float nearClip=cfg.editorCameraEnabled?shot.nearClip:(ortho>0?.0005f:.05f);
    const float farClip=cfg.editorCameraEnabled?shot.farClip:200.f;
    glm::mat4 proj=ortho>0
        ?glm::ortho(-ortho*aspect*.5f,ortho*aspect*.5f,-ortho*.5f,ortho*.5f,nearClip,farClip)
        :glm::perspective(glm::radians(fovDeg),aspect,nearClip,farClip);
    if(cfg.useEmbeddedCamera)scene.getCamera(float(width_)/float(height_),view,proj,camPos);
    if(!cfg.offline && cfg.editorInspect) {
        using json=nlohmann::json;
        const auto inverse=glm::inverse(view);const auto forward=-glm::normalize(glm::vec3(inverse[2]));
        const auto origin=glm::vec3(inverse[3]);const auto target=origin+forward*std::max(1.f,glm::length(camTarget-camPos));
        const bool orthographic=std::fabs(proj[3][3]-1)<1e-5f;
        float near=orthographic?(proj[3][2]+1)/proj[2][2]:proj[3][2]/(proj[2][2]-1);
        float far=orthographic?(proj[3][2]-1)/proj[2][2]:proj[3][2]/(proj[2][2]+1);
        if(!std::isfinite(far))far=10000;
        auto v=[](glm::vec3 p){return json::array({p.x,p.y,p.z});};
        json models=json::array(),effects=json::array();
        for(size_t i=0;i<cfg.models.size();++i){const auto& m=cfg.models[i];models.push_back({{"index",i},{"from",m.visibleFrom},{"until",m.visibleUntil},{"animation_start",m.animationStart}});}
        const auto emitterJson=[](const ParticleEmitterConfig& e) {
            auto v=[](glm::vec3 value){return json::array({value.x,value.y,value.z});};
            json value=json({{"key",e.editorKey},{"name",e.editorName},{"type",e.type},{"enabled",e.editorEnabled},{"position",v(e.position)},
                {"emitter_velocity",v(e.emitterVelocity)},{"velocity",v(e.velocity)},{"start_time",e.startTime},{"end_time",e.endTime},
                {"count",std::clamp(e.editorConfiguredCount>=0?e.editorConfiguredCount:e.count,0,640)},{"spread",e.spread},{"gravity",e.gravity},{"drag",e.drag},{"floor_y",e.floorY},
                {"color",json::array({e.color.r,e.color.g,e.color.b,e.color.a})},{"size",e.size},{"lifetime",e.lifetime}});
            if(!e.modelKey.empty())value["attachment"]={{"model_key",e.modelKey},{"node",e.node},{"name",e.nodeName},{"offset",v(e.localOffset)},{"rotation_deg",v(e.localRotation)}};
            if(e.worldTrail)value["world_trail"]=true;
            if(e.collisionModel>=0)value["collision"]={{"model_key",e.collisionKey},{"node",e.collisionNode},{"name",e.collisionName},{"bounce",e.bounce}};
            for(const auto& k:e.lifeCurve)value["life_curve"].push_back({{"age",k.age},{"opacity",k.opacity},{"size",k.size},{"tint",v(k.tint)}});
            if(!e.keys.empty()){value["keys"]=json::array();for(const auto& k:e.keys)value["keys"].push_back({{"time",k.time},{"size",k.size},{"intensity",k.intensity},{"color",json::array({k.color.r,k.color.g,k.color.b,k.color.a})},{"velocity",v(k.velocity)}});}
            return value;
        };
        json vfxEmitters=json::array();size_t sourceBudget=768;
        for(size_t i=0;i<cfg.particleEmitters.size();++i) {
            const auto& e=cfg.particleEmitters[i];const bool source=i<cfg.authoredParticleEmitters.size();
            if(source && !sourceBudget)continue;if(source)--sourceBudget;
            auto effective=emitterJson(e);json authored=source?emitterJson(cfg.authoredParticleEmitters[i]):json(nullptr);
            vfxEmitters.push_back({{"key",e.editorKey},{"removed",e.editorRemoved},{"source",source},{"settings",effective},{"authored",authored}});
            if(!e.editorRemoved)effects.push_back({{"index",i},{"key",e.editorKey},{"name",e.editorName},{"type",e.type},{"from",e.startTime},
                {"until",e.endTime},{"enabled",e.editorEnabled}});
        }
        json vfxState={{"emitters",vfxEmitters},{"ambient_pollen",std::clamp(cfg.ambientPollenCount,0,256)},
            {"authored_ambient_pollen",std::clamp(cfg.authoredAmbientPollenCount,0,256)},{"source_count",cfg.authoredParticleEmitters.size()},
            {"catalog_truncated",cfg.authoredParticleEmitters.size()>768}};
        auto matrix=[](const glm::mat4& m){json values=json::array();for(int c=0;c<4;++c)for(int r=0;r<4;++r)values.push_back(m[c][r]);return values;};
        auto lighting=[&](const SceneLighting& l) {
            json lamps=json::array();for(const auto& lamp:l.lights)lamps.push_back({{"type",lamp.outerCos>-1?"spot":"point"},{"position",v(lamp.position)},
                {"direction",v(lamp.direction)},{"color",v(lamp.color)},{"intensity",lamp.intensity},{"range",lamp.range},
                {"cone_degrees",lamp.outerCos>-1?glm::clamp(glm::degrees(std::acos(glm::clamp(lamp.outerCos,-1.f,1.f))),1.f,89.f):35.f}});
            return json({{"sun_direction",v(l.direction)},{"sun_color",v(l.color)},{"sun_intensity",l.intensity},{"exposure",l.exposure},
                {"shadows_enabled",l.shadows},{"shadow_softness",l.softness},{"shadow_bias",std::min(double(l.bias),.05)},{"shadow_slope_bias",std::min(double(l.slopeBias),.05)},{"local_lights",lamps}});
        };
        json lightState={{"current",lighting(cfg.currentLighting())},{"authored",lighting(cfg.authoredLighting)},
            {"override",cfg.editorLightingEnabled},{"gpu",json::parse(scene.editorLightingStatus())},{"exposure_supported",glGetUniformLocation(progPostAA_,"uExposure")>=0}};
        lightState["current"]["shadow_extent"]=cfg.shadowExtent;
        const auto env=cfg.iblPath.empty()?cfg.hdriPath:cfg.iblPath;
        if(!env.empty() && env.find(cfg.rootDir+"/")==0)lightState["environment"]=env.substr(cfg.rootDir.size()+1);
        editorSnapshot_=json({{"studio",json::parse(scene.studioCatalog(cfg))},{"frame",frameIdx},{"time",timeSec},{"view_projection",matrix(proj*view)},{"inverse_view_projection",matrix(glm::inverse(proj*view))},{"models",models},{"effects",effects},{"vfx",vfxState},{"lighting",lightState},{"animation_clips",json::parse(scene.editorClipCatalog(cfg,timeSec))},{"physics",json::parse(scene.editorPhysicsCatalog(cfg))},{"camera",{{"position",v(origin)},{"target",v(target)},
            {"up",v(glm::normalize(glm::vec3(inverse[1])))},{"fov_deg",orthographic?42.f:glm::degrees(2*std::atan(1/proj[1][1]))},
            {"ortho_height",orthographic?2/proj[1][1]:0},{"near",std::max(.00001f,near)},{"far",far},
            {"aspect",proj[1][1]/proj[0][0]}}}, {"nodes",json::parse(scene.editorCatalog(view,proj))}}).dump();
    }
    const glm::mat4 originalProj = proj;
    // Allocate refraction targets only for loaded river meshes.
    const bool river = scene.hasRiver();
    if (river && !fboBank_) {
        glGenFramebuffers(1, &fboBank_);
        glBindFramebuffer(GL_FRAMEBUFFER, fboBank_);
        texBank_ = makeTex2D(width_,height_,sceneFormat_,GL_RGBA,sceneFormat_ == GL_RGBA8 ? GL_UNSIGNED_BYTE : GL_HALF_FLOAT);
        texBankDepth_ = makeTex2D(width_,height_,GL_DEPTH_COMPONENT24,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texBank_,0);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,texBankDepth_,0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            lastError_ = "River color/depth framebuffer unavailable";
            return false;
        }
    }
    // Sample the same simulation time twice. Never reuse a previous video frame.
    for (int pass=0; pass<(twoSamples_ ? 2 : 1); ++pass) {
    if (twoSamples_) {
        const float offset = pass == 0 ? -0.5f : 0.5f;
        glm::mat4 shift(1.f);
        shift[3][0]=offset/width_;
        shift[3][1]=offset/height_;
        proj=shift*originalProj;
    }
    glm::mat4 invProj = glm::inverse(proj);
    glm::mat4 invView = glm::inverse(view);

    float focusDist = autoFocusDist, dofAperture = 0.0f, bloomIntensity = 0.0f, clayProgress = 1.0f;
    cfg.evaluateCinema(timeSec, autoFocusDist, focusDist, dofAperture, bloomIntensity, clayProgress);

    // PASS 1: HDRI Skybox + Opaque PBR environment (pump, pipe, terrain with dynamic wetness, stones, crops)
    glBindFramebuffer(GL_FRAMEBUFFER, fboScene_);
    glViewport(0, 0, width_, height_);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glClearDepthf(1.0f);
    glDepthFunc(GL_LESS);
    glClearColor(0.54f, 0.72f, 0.90f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glUseProgram(progSkybox_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene.getHdriTexture());
    glUniform1i(glGetUniformLocation(progSkybox_, "uHdriTex"), 0);
    glUniformMatrix4fv(glGetUniformLocation(progSkybox_, "uInvProjection"), 1, GL_FALSE, glm::value_ptr(invProj));
    glUniformMatrix4fv(glGetUniformLocation(progSkybox_, "uInvView"), 1, GL_FALSE, glm::value_ptr(invView));
    glBindVertexArray(emptyVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    const GLuint wetness = fluidEnabled_ ? fluid.getWetnessTexture() : 0;
    scene.renderOpaque(cfg, view, proj, camPos, wetness, clayProgress);
    if (river) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER,fboScene_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fboBank_);
        glBlitFramebuffer(0,0,width_,height_,0,0,width_,height_,GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT,GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER,fboScene_);
        scene.renderRiver(cfg,view,proj,camPos,wetness,clayProgress,texBank_,texBankDepth_);
    }
    // Sorted glTF alpha materials are retained in the background image used for refraction.
    // Intersecting transparent meshes still require authoring their draw order or avoiding overlap.
    scene.renderTransparent(cfg, view, proj, camPos, wetness, clayProgress);
    if(!cfg.offline && cfg.editorInspect) {
        pickView_=view;pickProjection_=proj;pickCamera_=camPos;pickWetness_=wetness;pickClay_=clayProgress;pickReady_=true;
    }
    glBindVertexArray(emptyVao_);
    glDisable(GL_CULL_FACE);
    GLuint outputColor = texSceneColor_;

    if (fluidEnabled_ && timeSec >= cfg.fluidStartSec) {

    // PASS 2: Render fluid particle impostors into linear fluid depth buffer
    glBindFramebuffer(GL_FRAMEBUFFER, fboFluidDepth_[0]);
    glViewport(0, 0, fluidW_, fluidH_);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    const float clearFar[4] = {1.0e4f, 0.0f, 0.0f, 1.0f};
    glClearBufferfv(GL_COLOR, 0, clearFar);
    glClear(GL_DEPTH_BUFFER_BIT);

    glUseProgram(progDepth_);
    glUniformMatrix4fv(glGetUniformLocation(progDepth_, "uView"), 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(glGetUniformLocation(progDepth_, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
    glUniform2f(glGetUniformLocation(progDepth_, "uScreenSize"), float(fluidW_), float(fluidH_));
    glUniform1f(glGetUniformLocation(progDepth_, "uParticleRadius"), cfg.particleRadius);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texSceneDepth_);
    glUniform1i(glGetUniformLocation(progDepth_, "uSceneDepthTex"), 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, fluid.getParticleSSBO());
    glBindVertexArray(emptyVao_);
    glDrawArrays(GL_POINTS, 0, (GLsizei)fluid.getNumParticles());

    // PASS 3: Additive fluid thickness accumulation
    glBindFramebuffer(GL_FRAMEBUFFER, fboThickness_);
    glViewport(0, 0, fluidW_, fluidH_);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(progThickness_);
    glUniformMatrix4fv(glGetUniformLocation(progThickness_, "uView"), 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(glGetUniformLocation(progThickness_, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
    glUniform2f(glGetUniformLocation(progThickness_, "uScreenSize"), float(fluidW_), float(fluidH_));
    glUniform1f(glGetUniformLocation(progThickness_, "uParticleRadius"), cfg.particleRadius);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texSceneDepth_);
    glUniform1i(glGetUniformLocation(progThickness_, "uSceneDepthTex"), 0);
    glDrawArrays(GL_POINTS, 0, (GLsizei)fluid.getNumParticles());
    glDisable(GL_BLEND);

    // PASS 4: Edge-preserving Narrow-Range Depth Filter (separable horizontal + vertical passes)
    glUseProgram(progSmooth_);
    float projScale = proj[1][1] * float(fluidH_) * 0.5f;
    glUniform1f(glGetUniformLocation(progSmooth_, "uParticleRadius"), cfg.particleRadius);
    glUniform1f(glGetUniformLocation(progSmooth_, "uProjScale"), projScale);
    glUniform1i(glGetUniformLocation(progSmooth_, "uMaxFilterSize"), cfg.filterMaxPx);
    glUniform1f(glGetUniformLocation(progSmooth_, "uFilterScale"), cfg.filterScale);
    glUniform1f(glGetUniformLocation(progSmooth_, "uThresholdRatio"), cfg.filterThresholdRatio);
    glUniform1i(glGetUniformLocation(progSmooth_, "uDepthTex"), 0);

    int depthIdx = 0;
    for (int p = 0; p < cfg.filterPasses; ++p) {
        // Horizontal
        glBindFramebuffer(GL_FRAMEBUFFER, fboFluidDepth_[1 - depthIdx]);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texFluidDepth_[depthIdx]);
        glUniform2f(glGetUniformLocation(progSmooth_, "uBlurDir"), 1.0f / float(fluidW_), 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        depthIdx = 1 - depthIdx;

        // Vertical
        glBindFramebuffer(GL_FRAMEBUFFER, fboFluidDepth_[1 - depthIdx]);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texFluidDepth_[depthIdx]);
        glUniform2f(glGetUniformLocation(progSmooth_, "uBlurDir"), 0.0f, 1.0f / float(fluidH_));
        glDrawArrays(GL_TRIANGLES, 0, 3);
        depthIdx = 1 - depthIdx;
    }

    // PASSES 5, 6 & 7: Reconstruct surface normals, shade physically based transparent water, composite with Pass 1
    glBindFramebuffer(GL_FRAMEBUFFER, fboComposite_);
    glViewport(0, 0, width_, height_);
    glUseProgram(progWater_);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texFluidDepth_[depthIdx]);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, texThickness_);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, texSceneColor_);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, texSceneDepth_);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, scene.getHdriTexture());
    glUniform1i(glGetUniformLocation(progWater_, "uFluidDepthTex"), 0);
    glUniform1i(glGetUniformLocation(progWater_, "uThicknessTex"), 1);
    glUniform1i(glGetUniformLocation(progWater_, "uSceneColorTex"), 2);
    glUniform1i(glGetUniformLocation(progWater_, "uSceneDepthTex"), 3);
    glUniform1i(glGetUniformLocation(progWater_, "uHdriTex"), 4);

    glUniformMatrix4fv(glGetUniformLocation(progWater_, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
    glUniformMatrix4fv(glGetUniformLocation(progWater_, "uInvProjection"), 1, GL_FALSE, glm::value_ptr(invProj));
    glUniformMatrix4fv(glGetUniformLocation(progWater_, "uInvView"), 1, GL_FALSE, glm::value_ptr(invView));
    glUniform2f(glGetUniformLocation(progWater_, "uScreenSize"), float(width_), float(height_));
    glm::vec3 sunDirView = glm::normalize(glm::mat3(view) * cfg.sunDir);
    glUniform3fv(glGetUniformLocation(progWater_, "uSunDirView"), 1, glm::value_ptr(sunDirView));
    glm::vec3 sunCol = cfg.sunColor * cfg.sunIntensity;
    glUniform3fv(glGetUniformLocation(progWater_, "uSunColor"), 1, glm::value_ptr(sunCol));
    glUniform1f(glGetUniformLocation(progWater_, "uTime"), std::max(0.0f, timeSec - cfg.fluidTimeOffsetSec));
    glUniform3fv(glGetUniformLocation(progWater_, "uAbsorptionCoeff"), 1, glm::value_ptr(cfg.absorptionRgb));
    glUniform1f(glGetUniformLocation(progWater_, "uIOR"), cfg.ior);
    glUniform1f(glGetUniformLocation(progWater_, "uRefractionScale"), cfg.refractionScale);
    glUniform1f(glGetUniformLocation(progWater_, "uSpecularStrength"), cfg.specularStrength);
    glUniform1f(glGetUniformLocation(progWater_, "uFoamThreshold"), cfg.foamThreshold);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // PASS 8: Render secondary spray, splashes & detached droplets
    if (fluid.getMaxSplashParticles() > 0) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(progSplash_);
        glUniformMatrix4fv(glGetUniformLocation(progSplash_, "uView"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(progSplash_, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
        glUniformMatrix4fv(glGetUniformLocation(progSplash_, "uInvProjection"), 1, GL_FALSE, glm::value_ptr(invProj));
        glUniform2f(glGetUniformLocation(progSplash_, "uScreenSize"), float(width_), float(height_));
        glUniform3fv(glGetUniformLocation(progSplash_, "uSunColor"), 1, glm::value_ptr(sunCol));
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texSceneDepth_);
        glUniform1i(glGetUniformLocation(progSplash_, "uSceneDepthTex"), 0);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, fluid.getSplashSSBO());
        glDrawArrays(GL_POINTS, 0, (GLsizei)fluid.getMaxSplashParticles());
        glDisable(GL_BLEND);
    }

    outputColor = texComposite_;
    }

    if (twoSamples_ && pass == 0) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER,outputColor==texSceneColor_ ? fboScene_ : fboComposite_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fboSample_);
        glBlitFramebuffer(0,0,width_,height_,0,0,width_,height_,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        continue;
    }
    // PASS 9: FXAA + Bokeh DoF + Selective Bloom + Vignette + ACES Filmic Tone Mapping
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    glViewport(0, 0, width_, height_);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(emptyVao_);
    glUseProgram(progPostAA_);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, outputColor);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, twoSamples_ ? texPrevFrame_ : outputColor);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, texSceneDepth_);
    glUniform1i(glGetUniformLocation(progPostAA_, "uCurrentFrameTex"), 0);
    glUniform1i(glGetUniformLocation(progPostAA_, "uPrevFrameTex"), 1);
    glUniform1i(glGetUniformLocation(progPostAA_, "uSceneDepthTex"), 2);
    glUniform2f(glGetUniformLocation(progPostAA_, "uInvScreenSize"), 1.0f / float(width_), 1.0f / float(height_));
    glUniform1f(glGetUniformLocation(progPostAA_, "uTemporalWeight"), twoSamples_ ? 0.5f : 0.f);
    glUniform1i(glGetUniformLocation(progPostAA_, "uLook"), cfg.look);
    glUniform1f(glGetUniformLocation(progPostAA_, "uExposure"), cfg.exposure);
    glUniformMatrix4fv(glGetUniformLocation(progPostAA_, "uInvProjection"), 1, GL_FALSE, glm::value_ptr(invProj));
    glUniform1f(glGetUniformLocation(progPostAA_, "uDofFocusDistance"), focusDist);
    glUniform1f(glGetUniformLocation(progPostAA_, "uDofAperture"), dofAperture);
    glUniform1f(glGetUniformLocation(progPostAA_, "uDofMaxBlurPx"), cfg.dofMaxBlurPx);
    glUniform1f(glGetUniformLocation(progPostAA_, "uBloomThreshold"), cfg.bloomThreshold);
    glUniform1f(glGetUniformLocation(progPostAA_, "uBloomIntensity"), bloomIntensity);
    glUniform1f(glGetUniformLocation(progPostAA_, "uBloomRadius"), cfg.bloomRadius);
    glUniform1f(glGetUniformLocation(progPostAA_, "uVignetteStrength"), cfg.vignetteStrength);
    {
        glm::vec3 sunDirN = glm::dot(cfg.sunDir, cfg.sunDir) > 1e-6f
            ? glm::normalize(cfg.sunDir) : glm::vec3(0.52f, 0.74f, 0.42f);
        glm::vec4 sunClip = proj * view * glm::vec4(camPos + sunDirN * 100.0f, 1.0f);
        glm::vec2 sunUv(0.22f, 0.88f);
        float sunWeight = 0.0f;
        if (sunClip.w > 0.001f) {
            sunUv = (glm::vec2(sunClip.x, sunClip.y) / sunClip.w) * 0.5f + 0.5f;
            float offscreen = glm::length(glm::clamp(sunUv, glm::vec2(0.0f), glm::vec2(1.0f)) - sunUv);
            sunWeight = glm::clamp(1.0f - offscreen * 0.9f, 0.0f, 1.0f);
            sunUv = glm::clamp(sunUv, glm::vec2(-0.35f), glm::vec2(1.35f));
        }
        glUniform3f(glGetUniformLocation(progPostAA_, "uSunScreenPos"), sunUv.x, sunUv.y, sunWeight);
        glUniform3fv(glGetUniformLocation(progPostAA_, "uSunTint"), 1, glm::value_ptr(cfg.sunColor));
        glUniform1f(glGetUniformLocation(progPostAA_, "uGodRaysIntensity"), cfg.godRaysIntensity);
        glUniform1f(glGetUniformLocation(progPostAA_, "uColorGradeWarmth"), cfg.colorGradeWarmth);
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glDepthMask(GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    } // subpixel samples
    glFlush();

    auto t1 = std::chrono::steady_clock::now();
    lastGpuMs_ = std::chrono::duration<float, std::milli>(t1 - t0).count();
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        pickReady_=false;
        lastError_ = "OpenGL scene/water rendering error " + std::to_string(error);
        return false;
    }
    return true;
}

void SSFRRenderer::destroyTargets() {
    auto delFbo = [](GLuint& f) { if (f) { glDeleteFramebuffers(1, &f); f = 0; } };
    auto delTex = [](GLuint& t) { if (t) { glDeleteTextures(1, &t); t = 0; } };
    delFbo(fboBank_); delFbo(fboSample_); delTex(texBank_); delTex(texBankDepth_);
    delFbo(fboScene_); delFbo(fboFluidDepth_[0]); delFbo(fboFluidDepth_[1]); delFbo(fboThickness_); delFbo(fboComposite_);
    delTex(texSceneColor_); delTex(texSceneDepth_); delTex(texFluidDepth_[0]); delTex(texFluidDepth_[1]);
    delTex(texThickness_); delTex(texComposite_); delTex(texPrevFrame_);
    if (rboFluidDepth_) { glDeleteRenderbuffers(1, &rboFluidDepth_); rboFluidDepth_ = 0; }
}

std::string SSFRRenderer::pickSurface(const ProjectConfig& cfg,GltfSceneRenderer& scene,float x,float y,const std::string& excluded,float alpha,bool opaqueOnly) {
    if(!pickReady_ || cfg.offline || !cfg.editorInspect)return "{\"error\":\"Wait for the editor preview frame\"}";
    return scene.pickSurface(cfg,pickView_,pickProjection_,pickCamera_,pickWetness_,pickClay_,texBank_,texBankDepth_,width_,height_,x,y,excluded,alpha,opaqueOnly);
}

void SSFRRenderer::release() {
    pickReady_=false;
    destroyTargets();
    auto delProg = [](GLuint& p) { if (p) { glDeleteProgram(p); p = 0; } };
    delProg(progSkybox_); delProg(progDepth_); delProg(progThickness_); delProg(progSmooth_);
    delProg(progWater_); delProg(progSplash_); delProg(progPostAA_);
    if (emptyVao_) { glDeleteVertexArrays(1, &emptyVao_); emptyVao_ = 0; }
}
