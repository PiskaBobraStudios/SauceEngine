#include "prop_dynamic.h"
#include "bsp_l.h"
#include "prop_transform_l.h"
#include <iostream>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <GLFW/glfw3.h>

PropDynamic::PropDynamic(const std::string& block, const Vec3& p, const std::string& gDir, Texture_L* texL) {
    pos = p;
    angles = { 0.0f, 0.0f, 0.0f };

    std::string modelPath = EntityManager::extractEntityValue(block, "model");
    if (!modelPath.empty()) {
        std::replace(modelPath.begin(), modelPath.end(), '\\', '/');
        int bodyValue = 0, skinValue = 0;
        try { bodyValue = std::max(0, std::stoi(EntityManager::extractEntityValue(block, "body"))); } catch (...) {}
        try { skinValue = std::max(0, std::stoi(EntityManager::extractEntityValue(block, "skin"))); } catch (...) {}
        if (texL) model.load(modelPath, *texL, false, bodyValue, skinValue);
        if (model.loaded && model.animated) model.playAnimationHint("idle");
    }

    std::string anglesStr = EntityManager::extractEntityValue(block, "angles");
    if (!anglesStr.empty()) {
        std::istringstream oss(anglesStr);
        oss >> angles.x >> angles.y >> angles.z;
    }

    std::string scaleStr = EntityManager::extractEntityValue(block, "modelscale");
    if (scaleStr.empty()) scaleStr = EntityManager::extractEntityValue(block, "uniformscale");
    if (!scaleStr.empty()) {
        std::istringstream ss(scaleStr);
        if (!(ss >> scale)) scale = 1.0f;
    }

    std::string colorStr = EntityManager::extractEntityValue(block, "rendercolor");
    if (!colorStr.empty()) {
        std::istringstream css(colorStr);
        float r = 255.0f, g = 255.0f, b = 255.0f;
        if (css >> r >> g >> b) {
            renderColor.x = r / 255.0f;
            renderColor.y = g / 255.0f;
            renderColor.z = b / 255.0f;
        }
    }

    std::string solidStr = EntityManager::extractEntityValue(block, "solid");
    if (!solidStr.empty()) {
        std::istringstream sss(solidStr);
        if (!(sss >> solid)) solid = 0;
    }

    std::string fminStr = EntityManager::extractEntityValue(block, "fademindist");
    if (!fminStr.empty()) {
        std::istringstream fms(fminStr);
        if (!(fms >> fadeMinDist)) fadeMinDist = 0.0f;
    }
    std::string fmaxStr = EntityManager::extractEntityValue(block, "fademaxdist");
    if (!fmaxStr.empty()) {
        float fm = 0.0f;
        std::istringstream fxs(fmaxStr);
        if ((fxs >> fm) && fm > 0.0f) fadeMaxDist = fm;
    }
}

void PropDynamic::update(float dt, Camera& player, BSP_L* map) {
    (void)player;
    (void)map;
    if (model.loaded && model.animated && !culledForRender) {
        model.setAnimationEventContext(pos, true);
        model.updateAnimation(dt);
    }
}

bool PropDynamic::getWorldBounds(Vec3& outMin, Vec3& outMax) const {
    if (!model.loaded) {
        outMin = pos - Vec3{16.0f, 16.0f, 16.0f};
        outMax = pos + Vec3{16.0f, 16.0f, 16.0f};
        return true;
    }
    const Vec3 localMin = model.hasRenderBounds ? model.renderBoundsMin : model.hullMin;
    const Vec3 localMax = model.hasRenderBounds ? model.renderBoundsMax : model.hullMax;
    outMin = {1e30f, 1e30f, 1e30f};
    outMax = {-1e30f, -1e30f, -1e30f};
    for (int ix = 0; ix < 2; ++ix) {
        for (int iy = 0; iy < 2; ++iy) {
            for (int iz = 0; iz < 2; ++iz) {
                const Vec3 src{ix ? localMax.x : localMin.x, iy ? localMax.y : localMin.y, iz ? localMax.z : localMin.z};
                const Vec3 p = pos + PropRotateEngine(PropModelToEngine(src) * scale, angles);
                outMin.x = std::min(outMin.x, p.x); outMin.y = std::min(outMin.y, p.y); outMin.z = std::min(outMin.z, p.z);
                outMax.x = std::max(outMax.x, p.x); outMax.y = std::max(outMax.y, p.y); outMax.z = std::max(outMax.z, p.z);
            }
        }
    }
    return outMin.x <= outMax.x;
}

void PropDynamic::renderWithLOD(int lod) {
    if (!model.loaded) return;
    glPushMatrix();

    glTranslatef(pos.x, pos.y, pos.z);
    if (std::abs(scale - 1.0f) > 0.001f) glScalef(scale, scale, scale);

    glRotatef(angles.y, 0.0f, 1.0f, 0.0f);
    glRotatef(-angles.x, 1.0f, 0.0f, 0.0f);
    glRotatef(angles.z, 0.0f, 0.0f, 1.0f);
    glRotatef(-90.0f, 1.0f, 0.0f, 0.0f);

    glColor4f(renderColor.x,renderColor.y,renderColor.z,renderColor.w);
    if (model.animated || lod <= 0) model.render();
    else model.renderLOD(lod);

    glPopMatrix();
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
}

void PropDynamic::render() {
    renderWithLOD(0);
}

void PropDynamic::setNetworkTransform(const Vec3& p, const Vec3& a) {
    pos = p;
    angles = a;
}

bool PropDynamic::traceRay(const Vec3& orig, const Vec3& dir, float& outDist, Vec3& outNormal) {
    if (!model.loaded || solid == 0) return false;
    const Vec3 localOrig=PropWorldToModelPoint(orig,pos,angles,scale);
    const Vec3 localDir=PropWorldToModelDirection(dir,angles);
    float t=0.0f; Vec3 n;
    if(!model.traceRayLocal(localOrig,localDir,t,n)) return false;
    outDist=t*std::max(0.0001f,std::abs(scale));
    outNormal=PropModelNormalToWorld(n,angles);
    return outDist>=0.0f;
}