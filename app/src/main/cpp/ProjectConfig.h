#pragma once
#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

struct CameraKeyframe {
    glm::vec3 up{0,1,0};
    float nearClip=.05f, farClip=200, aspect=0;
    float time = 0.0f;
    glm::vec3 position{0.5f, 1.0f, 1.6f};
    glm::vec3 target{0.2f, 0.5f, 0.0f};
    float fovDeg = 42.0f;
    float orthoHeight = 0.0f;
    bool cut = false;
    bool linear = false;
    float focusDistance = 0.0f; // 0 = auto distance from camera to target
    float aperture = -1.0f;     // < 0 = inherit cinema.dof_aperture
};

struct CinemaKeyframe {
    float time = 0.0f;
    float focusDistance = -1.0f;   // < 0 = inherit
    float aperture = -1.0f;        // < 0 = inherit
    float bloomIntensity = -1.0f;  // < 0 = inherit
    float clayProgress = -1.0f;    // < 0 = inherit; 0 = clay, 1 = full PBR
    bool cut = false;
};

struct EmitterKeyframe {
    float time = 0.0f;
    bool active = true;
    float flowScale = 1.0f;
};

struct ModelClipSettings {
    bool overridden=false,loop=false,playing=true;
    int index=0;
    float speed=1,from=0,until=-1,start=0,offset=0;
};
struct ModelClipSegment {std::string id;ModelClipSettings clip;float end=0,fade=0;};
struct ModelEntry {
    bool sequenceEnabled=false;std::vector<ModelClipSegment> sequence;
    ModelClipSettings clip;
    std::string id;
    std::string path;
    bool isTerrain = false;
    bool shorelineTerrain = false;
    bool fitShoreline = false;
    std::string wetMudAlbedo;
    glm::mat4 modelTransform{1.0f};
    bool editorHidden=false;
    glm::mat4 editorBaseTransform{1},editorDelta{1};
    int editorSourceIndex=-1;std::string editorCopyId,editorSourceId;
    float visibleFrom = 0.0f, visibleUntil = 1e9f, animationStart = 0.0f;
    std::vector<std::string> disabledNodeNames;
    std::vector<std::string> wetTerrainNodeNames;
};

struct SpringBoneConfig {
    std::string nodeName;
    float stiffness = 18.0f;
    float damping = 4.5f;
    float gravity = 0.4f;
    float maxOffset = 0.25f;
};

struct RigidBodyConfig {
    std::string nodeName,modelId,editorModelKey;
    bool editorLinkEnvironment=false,editorLinkMotion=false;
    float detachAt = 0.0f;
    float gravity = -9.81f;
    float restitution = 0.38f;
    float friction = 0.78f;
    float floorY = 0.0f;
    float radius = 0.12f;
    glm::vec3 initialVelocity{0.0f};
    glm::vec3 angularVelocity{0.0f};
    bool hasContainer = false;
    glm::vec3 containerMin{0.0f};
    glm::vec3 containerMax{0.0f};
    // Opt in: the existing world-space radius defines a spherical displaced volume.
    bool buoyancyEnabled = false;
    float densityKgM3 = 650.0f;
    float waterDensityKgM3 = 1000.0f;
    float waterLinearDrag = 1.5f; // s^-1, weighted by submerged volume
    float waterDragCoefficient = 0.8f; // dimensionless quadratic drag
    float waterAngularDrag = 2.0f; // s^-1
    bool waveFollow = true;
    bool waterEffects = true; // motion-driven wake, surface entry and collision spray
    float waveTiltStrength = 1.0f;
    std::string collisionShape = "sphere";
    float collisionRadius = -1; // negative means use the existing buoyancy/floor radius
    float collisionHalfLength = 0;
    glm::vec3 collisionAxis{1, 0, 0}; // local capsule axis; lengths are world meters
};

struct StaticColliderConfig {
    std::string shape = "box", modelId, nodeName,editorModelKey;
    bool fromNodeBounds=false,editorGeneratedCopy=false;
    glm::vec3 center{0}, halfExtents{0.5f};
    float radius = 0.5f, padding = 0;
    float restitution = 0.15f, friction = 0.5f;
};

struct WaterWaveConfig {
    bool geometryEnabled = true;
    float amplitude = 0.06f; // meters; 0 disables the ambient swell
    float wavelength = 4.0f;
    float speed = 1.0f;
    glm::vec3 direction{0.8f, 0, 0.6f};
};

struct WaterCurrentConfig {
    glm::vec3 direction{0, 0, 1};
    float speed = 0; // m/s. Opt in; existing buoyancy projects remain in still water.
    glm::vec3 velocity() const { return direction * speed; }
};

struct VfxKey { float time=0,size=.1f,intensity=1; glm::vec4 color{1};glm::vec3 velocity{0}; };
struct ParticleLifeKey {
    float age=0, size=1, opacity=1;
    glm::vec3 tint{1};
};
struct ParticleEmitterConfig {
    bool worldTrail=false;
    std::vector<ParticleLifeKey> lifeCurve;
    int collisionModel=-1,collisionNode=-1;
    std::string collisionName,collisionKey;
    float bounce=0;
    std::string modelKey,nodeName;int node=-1;glm::vec3 localOffset{0},localRotation{0};
    std::vector<VfxKey> keys;
    std::string editorKey,editorName;
    bool editorEnabled=true,editorRemoved=false,editorStableSeed=false;
    uint32_t editorSeed=0;
    int editorConfiguredCount=-1;
    std::string type = "dust";
    glm::vec3 position{0.0f};
    glm::vec3 emitterVelocity{0.0f};
    float startTime = 0.0f;
    float endTime = 1.0f;
    int count = 32;
    glm::vec3 velocity{0.0f, 1.0f, 0.0f};
    float spread = 0.6f;
    float gravity = -2.0f;
    float drag = 1.2f;
    float floorY = 0.0f;
    glm::vec4 color{0.82f, 0.76f, 0.62f, 0.75f};
    float size = 0.12f;
    float lifetime = 1.2f;
};

struct StoneCollider {
    glm::vec3 center{0.0f};
    float radius = 0.05f;
};

struct QualityPreset {
    uint32_t primaryParticles = 12000;
    uint32_t splashParticles = 3000;
    float fluidBufferScale = 0.5f;
    int solverIterations = 4;
    int substepsPerFrame = 4;
};

struct PrismLight {
    glm::vec3 position{0}, color{1}, direction{0,-1,0};
    float intensity = 1, range = 10, outerCos = -2, innerCos = -2;
};

struct SurfaceEdit {
    int model=-1, slot=-1;
    std::string name;
    glm::vec3 color{1},emissive{0};
    float roughness=1,metallic=1,opacity=1;
};
struct PoseKey {
    float time=0;
    glm::vec3 degrees{0},target{0};
};
struct JointEdit : PoseKey {
    glm::vec3 minimum{-180},maximum{180},pole{0};
    bool limits=false,usePole=false,smooth=false;
    float weight=1,lockFrom=0,lockUntil=0,fade=.1f,lag=0,lagStrength=0;
    int model=-1,node=-1,chain=0;
    std::string name;
    std::vector<PoseKey> keys;
};
struct LightKey {
    float time=0,intensity=1,range=10,cone=35,exposure=1;
    glm::vec3 color{1},direction{0,-1,0},position{0};
};
struct LightTrack {
    int model=-1,node=-1;
    std::string name;
    std::vector<LightKey> keys;
};
struct SceneLighting {
    glm::vec3 direction{0,1,0},color{1};
    float intensity=1,exposure=1;
    bool shadows=true;
    float softness=1,bias=.0008f,slopeBias=.0028f;
    std::vector<PrismLight> lights;
};
struct EditorNodeEdit {
    int model=-1,node=-1;
    std::string name;
    glm::mat4 transform{1};
    bool visible=true;
};
struct EditorTransformKey {
    float time=0;
    glm::vec3 translation{0},rotationDegrees{0},scale{1};
    std::string easing="smooth";
    glm::vec4 bezier{.25f,.1f,.25f,1.f};
};
struct EditorModelTrack {int model=-1;bool enabled=true;std::vector<EditorTransformKey> keys;};
struct ProjectConfig {
    // 0 Natural, 1 Natural Pro, 2 Stylized
    int look = 2;
    bool offline = false;
    std::vector<PrismLight> lights;
    std::string rootDir;
    std::string projectName;
    int defaultWidth = 720;
    int defaultHeight = 1280;
    int defaultFps = 30;
    float durationSec = 5.0f;
    int totalFrames = 150;
    bool fluidEnabled = true;
    bool useEmbeddedCamera = false;
    bool editorLive=false, editorInspect=false,editorPhysicsLinked=false;
    std::vector<EditorNodeEdit> editorNodes;
    std::vector<EditorModelTrack> editorModelTracks;
    glm::mat4 editorModelTransform(size_t model,float seconds) const;
    float modelClipTime(size_t model,float seconds,float clipDuration) const;
    glm::mat4 editorModelDelta(size_t model,float seconds) const;
    std::vector<CameraKeyframe> editorCameraKeys;
    int editorFollowModel=-1,editorFollowNode=-1;
    CameraKeyframe editorShot(float time) const;
    bool editorCameraEnabled = false;
    CameraKeyframe editorCamera; // Fixed shot override, authored camera/DoF keys remain intact.
    int animationIndex = 0;
    bool loopAnimation = false;
    // Scene animation uses absolute seconds. Fluid timeline keys/shader time use
    // seconds relative to fluidTimeOffsetSec, so existing outlet projects retain
    // their timing when embedded in a longer animated GLB project.
    float fluidStartSec = 0.0f;
    float fluidEndSec = 5.0f;
    float fluidTimeOffsetSec = 0.0f;

    // Environment
    std::string hdriPath;
    std::string iblPath;
    std::string skyPath;
    glm::vec3 sunDir{0.52f, 0.74f, 0.42f};
    glm::vec3 sunColor{1.0f, 0.96f, 0.89f};
    float sunIntensity = 3.4f;
    float exposure = 1.05f;
    bool shadowsEnabled=true,editorLightingEnabled=false;
    float shadowSoftness=1,shadowBias=.0008f,shadowSlopeBias=.0028f;
    SceneLighting authoredLighting;
    std::vector<SurfaceEdit> surfaces;
    std::vector<JointEdit> jointEdits;
    std::vector<LightKey> sunKeys;
    std::vector<LightTrack> lightTracks;
    float shadowExtent=18;
    bool hasTrail=false;
    SceneLighting currentLighting() const;
    // Atmospheric forest/cinema lighting (v1.4.0)
    float fogDensity = 0.018f;
    glm::vec3 fogColor{0.62f, 0.72f, 0.58f};
    float fogStart = 7.5f;
    float fogHeightFalloff = 0.22f;
    float foliageSssStrength = 0.55f;
    float canopyDappleStrength = 0.22f;
    float godRaysIntensity = 0.22f;
    float colorGradeWarmth = 0.14f;
    // Unified Scene Physics (Wind, Spring Bones, Rigid Bodies, VFX Particles)
    float windStrength = 0.045f;
    float windSpeed = 1.6f;
    glm::vec3 windDirection{0.85f, 0.0f, 0.52f};
    std::vector<std::string> windNodeNames;
    int ambientPollenCount = 42;
    std::vector<SpringBoneConfig> springBones;
    std::vector<RigidBodyConfig> rigidBodies;
    std::vector<StaticColliderConfig> staticColliders;
    WaterWaveConfig waterWaves;
    WaterCurrentConfig waterCurrent;
    std::vector<ParticleEmitterConfig> particleEmitters,authoredParticleEmitters;
    int authoredAmbientPollenCount=0;
    std::vector<ModelEntry> models;

    // Cinema post-processing & Clay-to-Code reveal (v1.3.0)
    bool dofEnabled = false;
    float dofFocusDistance = 0.0f; // 0 = auto focus on camera target
    float dofAperture = 0.0f;
    float dofMaxBlurPx = 14.0f;
    bool bloomEnabled = false;
    float bloomThreshold = 1.15f;
    float bloomIntensity = 0.0f;
    float bloomRadius = 2.5f;
    float vignetteStrength = 0.0f;
    bool clayRevealEnabled = false;
    float clayProgress = 1.0f; // 0 = studio clay, 1 = full PBR
    glm::vec3 clayColor{0.84f, 0.82f, 0.79f};
    float clayRoughness = 0.82f;
    glm::vec3 revealAxis{1.0f, 0.0f, 0.0f};
    glm::vec2 revealRange{0.0f, 0.0f}; // max > min enables spatial wipe; else global blend
    glm::vec3 revealEdgeColor{0.25f, 0.78f, 1.0f};
    float revealEdgeWidth = 0.18f;

    // Emitter
    glm::vec3 emitterPos{0.0f, 0.85f, 0.0f};
    glm::vec3 emitterDir{0.94f, -0.34f, 0.0f};
    glm::vec3 emitterRight{0.0f, 0.0f, 1.0f};
    float pipeInnerRadius = 0.05f;
    float dischargeVelocity = 2.35f;
    float emitRate = 7200.0f;
    float turbulence = 0.22f;
    float particleLifetime = 3.4f;

    // Simulation
    glm::vec3 gravity{0.0f, -9.81f, 0.0f};
    glm::vec3 domainMin{-1.2f, -0.6f, -1.6f};
    glm::vec3 domainMax{2.8f, 1.6f, 1.6f};
    float particleRadius = 0.016f;
    float smoothingH = 0.044f;
    float cellSize = 0.044f;
    int maxParticlesPerCell = 48;
    float restDensity = 1000.0f;
    float vorticityEps = 0.025f;
    float xsphViscosity = 0.018f;
    float scorrK = 0.001f;
    float scorrDqRatio = 0.2f;
    float scorrN = 4.0f;
    float cfmEpsilon = 600.0f;

    QualityPreset presetLow{4000, 1000, 0.5f, 2, 2};
    QualityPreset presetMedium{12000, 3000, 0.5f, 4, 4};
    QualityPreset presetHigh{20000, 5000, 0.75f, 5, 4};

    // Collisions
    glm::vec3 pipeStart{-0.73f, 1.11f, 0.0f};
    glm::vec3 pipeEnd{0.0f, 0.85f, 0.0f};
    float pipeOuterRadius = 0.057f;
    float pipeWallThickness = 0.007f;
    std::string terrainHeightfieldPath;
    glm::vec4 terrainBounds{-3.0f, -3.0f, 6.0f, 6.0f};
    glm::vec2 terrainHeightRange{-0.3f, 0.3f};
    float splashThresholdSpeed = 1.65f;
    std::vector<StoneCollider> stones;

    // Optical water material
    float ior = 1.333f;
    glm::vec3 absorptionRgb{0.42f, 0.16f, 0.11f};
    float refractionScale = 0.14f;
    float specularStrength = 1.85f;
    float foamThreshold = 0.42f;
    int filterMaxPx = 18;
    float filterScale = 2.4f;
    float filterThresholdRatio = 1.25f;
    int filterPasses = 2;

    // Wetness
    int wetnessRes = 256;
    float wetnessRate = 0.95f;

    // Timeline
    std::vector<CameraKeyframe> cameraKeys;
    std::vector<EmitterKeyframe> emitterKeys;
    std::vector<CinemaKeyframe> cinemaKeys;

    bool loadFromDirectory(const std::string& projectDir, int style = 2, const std::string& editorLayer = "");
    void evaluateCamera(float timeSec, glm::vec3& outPos, glm::vec3& outTarget, float& outFov, float* orthoHeight = nullptr) const;
    void evaluateCinema(float timeSec, float autoFocusDistance, float& outFocusDistance, float& outAperture, float& outBloomIntensity, float& outClayProgress) const;
    void evaluateEmitter(float timeSec, bool& outActive, float& outFlowScale) const;
    std::string shaderPath(const std::string& filename) const;
    const std::string& getLastError() const { return lastError_; }

private:
    std::string lastError_;
};
