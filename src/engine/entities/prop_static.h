#pragma once

class BSP_L;
class FrustumCuller;
class OcclusionCuller_L;
#include <string>
#include <vector>
#include "math.h"
#include "mdl_l.h"
#include "texture_l.h"
#include "../core/bvh_l.h"

struct StaticPropInstance {
    Vec3 origin;
    Vec3 angles;
    uint16_t modelIdx;
    float scale;
    uint8_t solid;
    float fadeMinDist = 0.0f;
    float fadeMaxDist = 0.0f;
    Vec3 worldMin{0, 0, 0};
    Vec3 worldMax{0, 0, 0};
    Vec3 worldCenter{0, 0, 0};
    float worldRadius = 32.0f;
    int sectorIdx = -1;
    int occlusionSlot = -1;
    bool shadowCached = false;
    bool shadowValid = false;
    std::vector<Vec3> shadowVertices;
    float shadowOpacity = 0.0f;
};

class PropStatic_L {
public:
    std::vector<std::string> modelNames;
    std::vector<MDL_L*> models;
    std::vector<StaticPropInstance> instances;
    BVHTree_L collisionBVH;
    int largePropOcclusionCount = 0;

    void parseFromBSP(const std::vector<char>& staticPropData, int version);
    void loadModels(Texture_L& texL);
    void prepareSpatialData(const BSP_L* map);
    void issueOcclusionQueries(OcclusionCuller_L& occlusion, const FrustumCuller& frustum, int slotBase) const;
    void render(const BSP_L* map, const FrustumCuller* frustum = nullptr, const OcclusionCuller_L* occlusion = nullptr, int occlusionSlotBase = 0);
    bool traceRay(const Vec3& orig, const Vec3& dir, float& outDist, Vec3& outNormal);
    ~PropStatic_L();

private:
    unsigned int instanceVbo = 0;
    bool spatialPrepared = false;
};