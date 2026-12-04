#pragma once
#include "entity_l.h"
#include "mdl_l.h"

class PropDynamic : public Entity {
public:
    MDL_L model;
    Vec3 angles;
    float scale = 1.0f;
    int solid = 0;
    Vec4 renderColor = { 1.0f, 1.0f, 1.0f, 1.0f };


    Vec3 localBoxMin;
    Vec3 localBoxMax;
    float fadeMinDist = 0.0f;
    float fadeMaxDist = 6000.0f;
    bool culledForRender = false;

    PropDynamic(const std::string& block, const Vec3& p, const std::string& gDir, Texture_L* texL);

    void update(float dt, Camera& player, BSP_L* map) override;
    void render() override;
    void renderWithLOD(int lod);
    bool getWorldBounds(Vec3& outMin, Vec3& outMax) const;
    bool traceRay(const Vec3& orig, const Vec3& dir, float& outDist, Vec3& outNormal) override;
    void setNetworkTransform(const Vec3& p, const Vec3& a);

    static Entity* Create(const std::string& block, const Vec3& pos, const std::string& gameDir, Texture_L* texL) {
        return new PropDynamic(block, pos, gameDir, texL);
    }
};