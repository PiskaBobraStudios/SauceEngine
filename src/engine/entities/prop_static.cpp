#include "prop_static.h"
#include "bsp_l.h"
#include "prop_transform_l.h"
#include "../core/visibility_l.h"
#include "../render/gl_ext_l.h"
#include "../render/shader_cache_l.h"
#include <iostream>
#include <cstring>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <GLFW/glfw3.h>

namespace {
struct PropInstanceGPU {
    float row0[4];
    float row1[4];
    float row2[4];
    float tint[4];
};

static void propBuildWorldRows(const Vec3& origin, const Vec3& angles, float scale,
                               float r0[4], float r1[4], float r2[4]) {
    const Vec3 ex = PropRotateEngine(PropModelToEngine({scale, 0.0f, 0.0f}), angles);
    const Vec3 ey = PropRotateEngine(PropModelToEngine({0.0f, scale, 0.0f}), angles);
    const Vec3 ez = PropRotateEngine(PropModelToEngine({0.0f, 0.0f, scale}), angles);
    r0[0] = ex.x; r0[1] = ey.x; r0[2] = ez.x; r0[3] = origin.x;
    r1[0] = ex.y; r1[1] = ey.y; r1[2] = ez.y; r1[3] = origin.y;
    r2[0] = ex.z; r2[1] = ey.z; r2[2] = ez.z; r2[3] = origin.z;
}

static void computePropWorldBounds(const MDL_L* m, const StaticPropInstance& inst,
                                   Vec3& outMin, Vec3& outMax, Vec3& outCenter, float& outRadius) {
    Vec3 lmin = m->renderBoundsMin;
    Vec3 lmax = m->renderBoundsMax;
    if (!m->hasRenderBounds || lmin.x > lmax.x) {
        lmin = m->hullMin;
        lmax = m->hullMax;
    }
    if (lmin.x > lmax.x) {
        lmin = {-16.0f, -16.0f, -16.0f};
        lmax = {16.0f, 16.0f, 16.0f};
    }

    outMin = {1e30f, 1e30f, 1e30f};
    outMax = {-1e30f, -1e30f, -1e30f};
    for (int i = 0; i < 8; ++i) {
        const Vec3 lp{
            (i & 1) ? lmax.x : lmin.x,
            (i & 2) ? lmax.y : lmin.y,
            (i & 4) ? lmax.z : lmin.z
        };
        const Vec3 wp = PropRotateEngine(PropModelToEngine(lp), inst.angles) * inst.scale + inst.origin;
        outMin.x = std::min(outMin.x, wp.x);
        outMin.y = std::min(outMin.y, wp.y);
        outMin.z = std::min(outMin.z, wp.z);
        outMax.x = std::max(outMax.x, wp.x);
        outMax.y = std::max(outMax.y, wp.y);
        outMax.z = std::max(outMax.z, wp.z);
    }
    outCenter = (outMin + outMax) * 0.5f;
    outRadius = std::max(8.0f, ((outMax - outMin) * 0.5f).length());
}

static void appendBoxTriangles(std::vector<BVHTriangle_L>& out,
                               const Vec3& lmin, const Vec3& lmax,
                               const StaticPropInstance& inst, int32_t tag) {
    Vec3 p[8];
    for (int i = 0; i < 8; ++i) {
        const Vec3 lp{
            (i & 1) ? lmax.x : lmin.x,
            (i & 2) ? lmax.y : lmin.y,
            (i & 4) ? lmax.z : lmin.z
        };
        p[i] = PropRotateEngine(PropModelToEngine(lp), inst.angles) * inst.scale + inst.origin;
    }
    static const int quads[6][4] = {
        {0, 2, 3, 1},
        {4, 5, 7, 6},
        {0, 1, 5, 4},
        {2, 6, 7, 3},
        {0, 4, 6, 2},
        {1, 3, 7, 5}
    };
    for (int q = 0; q < 6; ++q) {
        out.push_back({p[quads[q][0]], p[quads[q][1]], p[quads[q][2]], tag});
        out.push_back({p[quads[q][0]], p[quads[q][2]], p[quads[q][3]], tag});
    }
}
}

void PropStatic_L::parseFromBSP(const std::vector<char>& data, int version) {
    modelNames.clear();
    instances.clear();
    collisionBVH.clear();
    largePropOcclusionCount = 0;
    spatialPrepared = false;
    if (data.size() < 12) return;
    const char* d = data.data();
    size_t sz = data.size();
    size_t offset = 0;

    int32_t dictCount = *reinterpret_cast<const int32_t*>(d + offset);
    offset += 4;
    if (dictCount < 0 || offset + static_cast<size_t>(dictCount) * 128 > sz) return;
    for (int i = 0; i < dictCount; ++i) {
        char name[128];
        memcpy(name, d + offset, 128);
        offset += 128;
        modelNames.push_back(std::string(name));
    }

    if (offset + 4 > sz) return;
    int32_t leafCount = *reinterpret_cast<const int32_t*>(d + offset);
    if (leafCount < 0 || offset + 4 + static_cast<size_t>(leafCount) * 2 > sz) return;
    offset += 4 + static_cast<size_t>(leafCount) * 2;

    if (offset + 4 > sz) return;
    int32_t propCount = *reinterpret_cast<const int32_t*>(d + offset);
    offset += 4;
    if (propCount <= 0) return;

    size_t propSize = (version < 4) ? 56 : (version == 5 ? 60 : (version == 6 ? 64 : (version >= 9 ? 72 : 60)));

    for (int i = 0; i < propCount; ++i) {
        size_t pOff = offset + static_cast<size_t>(i) * propSize;
        if (pOff + 36 > sz) break;

        StaticPropInstance inst;
        float px = *reinterpret_cast<const float*>(d + pOff);
        float py = *reinterpret_cast<const float*>(d + pOff + 4);
        float pz = *reinterpret_cast<const float*>(d + pOff + 8);
        inst.origin = { px, pz, -py };

        float ax = *reinterpret_cast<const float*>(d + pOff + 12);
        float ay = *reinterpret_cast<const float*>(d + pOff + 16);
        float az = *reinterpret_cast<const float*>(d + pOff + 20);
        inst.angles = { ax, ay, az };

        inst.modelIdx = *reinterpret_cast<const uint16_t*>(d + pOff + 24);
        inst.scale = 1.0f;
        inst.solid = (pOff + 31 <= sz) ? static_cast<uint8_t>(d[pOff + 30]) : 1;
        if (pOff + 44 <= sz) {
            inst.fadeMinDist = *reinterpret_cast<const float*>(d + pOff + 36);
            inst.fadeMaxDist = *reinterpret_cast<const float*>(d + pOff + 40);
        }
        instances.push_back(std::move(inst));
    }
}

void PropStatic_L::loadModels(Texture_L& texL) {
    for (auto* m : models) delete m;
    models.clear();
    spatialPrepared = false;
    for (const auto& name : modelNames) {
        MDL_L* m = new MDL_L();
        m->load(name, texL);
        models.push_back(m);
    }
    prepareSpatialData(nullptr);
}

void PropStatic_L::prepareSpatialData(const BSP_L* map) {
    largePropOcclusionCount = 0;
    std::vector<BVHTriangle_L> bvhTris;
    bvhTris.reserve(instances.size() * 12);

    for (size_t idx = 0; idx < instances.size(); ++idx) {
        StaticPropInstance& inst = instances[idx];
        if (inst.modelIdx >= models.size() || !models[inst.modelIdx] || !models[inst.modelIdx]->loaded) continue;
        MDL_L* m = models[inst.modelIdx];
        computePropWorldBounds(m, inst, inst.worldMin, inst.worldMax, inst.worldCenter, inst.worldRadius);

        if (inst.fadeMaxDist <= 10.0f || inst.fadeMaxDist > 60000.0f) {
            inst.fadeMaxDist = std::clamp(inst.worldRadius * 55.0f, 3500.0f, 14000.0f);
        }
        inst.sectorIdx = map ? map->findSectorAt(inst.worldCenter) : -1;
        if (inst.worldRadius >= 96.0f) {
            inst.occlusionSlot = largePropOcclusionCount++;
        } else {
            inst.occlusionSlot = -1;
        }

        if (inst.solid != 0) {
            Vec3 lmin = m->renderBoundsMin, lmax = m->renderBoundsMax;
            if (!m->hasRenderBounds || lmin.x > lmax.x) { lmin = m->hullMin; lmax = m->hullMax; }
            if (lmin.x <= lmax.x && lmin.y <= lmax.y && lmin.z <= lmax.z) {
                appendBoxTriangles(bvhTris, lmin, lmax, inst, static_cast<int32_t>(idx));
            }
        }
    }

    collisionBVH.build(std::move(bvhTris));
    spatialPrepared = (map != nullptr);
}

void PropStatic_L::issueOcclusionQueries(OcclusionCuller_L& occlusion, const FrustumCuller& frustum, int slotBase) const {
    for (const auto& inst : instances) {
        if (inst.occlusionSlot < 0) continue;
        if (inst.modelIdx >= models.size() || !models[inst.modelIdx] || !models[inst.modelIdx]->loaded) continue;
        if ((inst.worldCenter - frustum.cameraPos).length() > inst.fadeMaxDist) continue;
        if (!frustum.isAABBVisible(inst.worldMin, inst.worldMax)) continue;
        if (frustum.isInBackBuffer(inst.worldMin, inst.worldMax)) continue;
        occlusion.issueAABBQuery(slotBase + inst.occlusionSlot, inst.worldMin, inst.worldMax, frustum.cameraPos, 12.0f);
    }
}

void PropStatic_L::render(const BSP_L* map, const FrustumCuller* frustum, const OcclusionCuller_L* occlusion, int occlusionSlotBase) {
    if (!spatialPrepared && map) {
        prepareSpatialData(map);
    }

    InitGLExt();
    GLExtFunctions& ext = GetGLExt();
    const unsigned int instShader = (ext.hasInstancing && ext.hasShaders)
        ? ShaderCache_L::Get().getOrCreateProgram("instanced_prop", nullptr, nullptr)
        : 0u;
    const bool useInstancing = (instShader != 0 && ext.hasInstancing && ext.hasVBO &&
                                ext.VertexAttribDivisor && ext.DrawElementsInstanced);

    if (useInstancing && !instanceVbo) {
        ext.GenBuffers(1, &instanceVbo);
    }

    struct BatchKey {
        uint16_t modelIdx;
        int lod;
        uint16_t meshIdx;
        bool operator==(const BatchKey& o) const {
            return modelIdx == o.modelIdx && lod == o.lod && meshIdx == o.meshIdx;
        }
    };
    struct BatchKeyHash {
        size_t operator()(const BatchKey& k) const {
            return (static_cast<size_t>(k.modelIdx) << 16) ^ (static_cast<size_t>(k.lod) << 8) ^ static_cast<size_t>(k.meshIdx);
        }
    };

    std::unordered_map<BatchKey, std::vector<PropInstanceGPU>, BatchKeyHash> opaqueInstBatches;
    std::vector<std::pair<const StaticPropInstance*, int>> fallbackDraws;
    std::vector<std::tuple<const StaticPropInstance*, int, const MDLRenderMesh*>> transparentDraws;

    const Vec3 camPos = frustum ? frustum->cameraPos : Vec3{0, 0, 0};

    for (const auto& inst : instances) {
        if (inst.modelIdx >= models.size() || !models[inst.modelIdx] || !models[inst.modelIdx]->loaded) continue;
        MDL_L* m = models[inst.modelIdx];

        if (frustum) {
            if (!frustum->isAABBVisible(inst.worldMin, inst.worldMax)) continue;
            if (map && inst.sectorIdx >= 0 && !map->isSectorVisible(inst.sectorIdx)) continue;
            if (occlusion && inst.occlusionSlot >= 0 && !frustum->isInBackBuffer(inst.worldMin, inst.worldMax)) {
                if (occlusion->isOccluded(occlusionSlotBase + inst.occlusionSlot)) continue;
            }
        }

        const float dist = frustum ? (inst.worldCenter - camPos).length() : 0.0f;
        if (frustum && dist > inst.fadeMaxDist) continue;

        int desiredLod = 0;
        if (frustum) {
            if (dist >= 3000.0f) desiredLod = 3;
            else if (dist >= 1600.0f) desiredLod = 2;
            else if (dist >= 750.0f) desiredLod = 1;
        }
        const int lod = m->getAvailableLOD(desiredLod);
        const auto& lodMeshes = m->getLODMeshes(lod);

        if (!useInstancing) {
            fallbackDraws.emplace_back(&inst, lod);
            continue;
        }

        PropInstanceGPU gpu{};
        propBuildWorldRows(inst.origin, inst.angles, inst.scale, gpu.row0, gpu.row1, gpu.row2);
        gpu.tint[0] = 1.0f;
        gpu.tint[1] = 1.0f;
        gpu.tint[2] = 1.0f;
        gpu.tint[3] = 1.0f;

        for (size_t mi = 0; mi < lodMeshes.size(); ++mi) {
            const auto& mesh = lodMeshes[mi];
            if (!mesh.vbo || !mesh.ibo || mesh.gpuIndexCount == 0) {
                fallbackDraws.emplace_back(&inst, lod);
                continue;
            }
            if (mesh.alphaMesh) {
                transparentDraws.emplace_back(&inst, lod, &mesh);
                continue;
            }
            opaqueInstBatches[{inst.modelIdx, lod, static_cast<uint16_t>(mi)}].push_back(gpu);
        }
    }

    if (useInstancing && !opaqueInstBatches.empty()) {
        GLint prevProgram = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);

        const bool hasMapLightVol = (map && map->modelLightmapVolumeTexture != 0);
        ext.UseProgram(instShader);

        const GLint uBaseTex = ext.GetUniformLocation(instShader, "uBaseTex");
        const GLint uLightVol = ext.GetUniformLocation(instShader, "uLightVolume");
        const GLint uVolMin = ext.GetUniformLocation(instShader, "uVolumeMin");
        const GLint uVolExt = ext.GetUniformLocation(instShader, "uVolumeExtent");
        const GLint uUseLM = ext.GetUniformLocation(instShader, "uUseLightmap");
        const GLint uAlphaCut = ext.GetUniformLocation(instShader, "uAlphaCutoff");

        if (uBaseTex >= 0) ext.Uniform1i(uBaseTex, 0);
        if (uLightVol >= 0) ext.Uniform1i(uLightVol, 1);
        if (hasMapLightVol) {
            const Vec3 vExt{
                std::max(0.001f, map->modelLightmapVolumeMax.x - map->modelLightmapVolumeMin.x),
                std::max(0.001f, map->modelLightmapVolumeMax.y - map->modelLightmapVolumeMin.y),
                std::max(0.001f, map->modelLightmapVolumeMax.z - map->modelLightmapVolumeMin.z)
            };
            if (uVolMin >= 0) ext.Uniform3f(uVolMin, map->modelLightmapVolumeMin.x, map->modelLightmapVolumeMin.y, map->modelLightmapVolumeMin.z);
            if (uVolExt >= 0) ext.Uniform3f(uVolExt, vExt.x, vExt.y, vExt.z);
            if (uUseLM >= 0) ext.Uniform1f(uUseLM, 1.0f);
            if (ext.ActiveTexture) {
                ext.ActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_3D, map->modelLightmapVolumeTexture);
                ext.ActiveTexture(GL_TEXTURE0);
            }
        } else {
            if (uUseLM >= 0) ext.Uniform1f(uUseLM, 0.0f);
        }

        for (int a = 0; a <= 6; ++a) ext.EnableVertexAttribArray(static_cast<GLuint>(a));
        ext.VertexAttribDivisor(3, 1);
        ext.VertexAttribDivisor(4, 1);
        ext.VertexAttribDivisor(5, 1);
        ext.VertexAttribDivisor(6, 1);

        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glDisable(GL_BLEND);

        for (const auto& kv : opaqueInstBatches) {
            const BatchKey& key = kv.first;
            const auto& instVec = kv.second;
            if (instVec.empty()) continue;
            const auto& lodMeshes = models[key.modelIdx]->getLODMeshes(key.lod);
            if (key.meshIdx >= lodMeshes.size()) continue;
            const MDLRenderMesh& mesh = lodMeshes[key.meshIdx];

            if (mesh.nocull) glDisable(GL_CULL_FACE);
            else glEnable(GL_CULL_FACE);

            if (uAlphaCut >= 0) ext.Uniform1f(uAlphaCut, mesh.alphaTest ? 0.01f : 0.0f);
            glBindTexture(GL_TEXTURE_2D, mesh.glTexture);

            ext.BindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
            ext.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MDLVertexGPU), reinterpret_cast<const void*>(offsetof(MDLVertexGPU, px)));
            ext.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MDLVertexGPU), reinterpret_cast<const void*>(offsetof(MDLVertexGPU, nx)));
            ext.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(MDLVertexGPU), reinterpret_cast<const void*>(offsetof(MDLVertexGPU, u)));

            ext.BindBuffer(GL_ARRAY_BUFFER, instanceVbo);
            ext.BufferData(GL_ARRAY_BUFFER,
                           static_cast<GLsizeiptr_EXT>(instVec.size() * sizeof(PropInstanceGPU)),
                           instVec.data(), GL_STREAM_DRAW);
            ext.VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(PropInstanceGPU), reinterpret_cast<const void*>(offsetof(PropInstanceGPU, row0)));
            ext.VertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(PropInstanceGPU), reinterpret_cast<const void*>(offsetof(PropInstanceGPU, row1)));
            ext.VertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(PropInstanceGPU), reinterpret_cast<const void*>(offsetof(PropInstanceGPU, row2)));
            ext.VertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, sizeof(PropInstanceGPU), reinterpret_cast<const void*>(offsetof(PropInstanceGPU, tint)));

            ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ibo);
            ext.DrawElementsInstanced(GL_TRIANGLES, static_cast<GLsizei>(mesh.gpuIndexCount),
                                      GL_UNSIGNED_INT, nullptr, static_cast<GLsizei>(instVec.size()));
        }

        ext.VertexAttribDivisor(3, 0);
        ext.VertexAttribDivisor(4, 0);
        ext.VertexAttribDivisor(5, 0);
        ext.VertexAttribDivisor(6, 0);
        for (int a = 0; a <= 6; ++a) ext.DisableVertexAttribArray(static_cast<GLuint>(a));
        ext.BindBuffer(GL_ARRAY_BUFFER, 0);
        ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        if (ext.ActiveTexture) {
            ext.ActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_3D, 0);
            ext.ActiveTexture(GL_TEXTURE0);
        }
        ext.UseProgram(static_cast<GLuint>(std::max(0, prevProgram)));
        glEnable(GL_CULL_FACE);
    }

    for (const auto& item : fallbackDraws) {
        const StaticPropInstance& inst = *item.first;
        glPushMatrix();
        glTranslatef(inst.origin.x, inst.origin.y, inst.origin.z);
        glRotatef(inst.angles.y, 0.0f, 1.0f, 0.0f);
        glRotatef(-inst.angles.x, 1.0f, 0.0f, 0.0f);
        glRotatef(inst.angles.z, 0.0f, 0.0f, 1.0f);
        glRotatef(-90.0f, 1.0f, 0.0f, 0.0f);
        glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
        models[inst.modelIdx]->renderLOD(item.second, nullptr);
        glPopMatrix();
    }

    for (const auto& tItem : transparentDraws) {
        const StaticPropInstance& inst = *std::get<0>(tItem);
        const int lod = std::get<1>(tItem);
        glPushMatrix();
        glTranslatef(inst.origin.x, inst.origin.y, inst.origin.z);
        glRotatef(inst.angles.y, 0.0f, 1.0f, 0.0f);
        glRotatef(-inst.angles.x, 1.0f, 0.0f, 0.0f);
        glRotatef(inst.angles.z, 0.0f, 0.0f, 1.0f);
        glRotatef(-90.0f, 1.0f, 0.0f, 0.0f);
        glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
        models[inst.modelIdx]->renderLOD(lod, nullptr);
        glPopMatrix();
    }

    glColor4f(1, 1, 1, 1);
}

bool PropStatic_L::traceRay(const Vec3& orig, const Vec3& dir, float& outDist, Vec3& outNormal) {
    if (!collisionBVH.empty()) {
        int32_t hitPropIdx = -1;
        if (!collisionBVH.traceRay(orig, dir, 999999.0f, outDist, outNormal, &hitPropIdx)) {
            return false;
        }
        if (hitPropIdx >= 0 && hitPropIdx < static_cast<int32_t>(instances.size())) {
            const auto& inst = instances[static_cast<size_t>(hitPropIdx)];
            if (inst.modelIdx < models.size() && models[inst.modelIdx] && models[inst.modelIdx]->loaded) {
                const Vec3 localOrig = PropWorldToModelPoint(orig, inst.origin, inst.angles, inst.scale);
                const Vec3 localDir = PropWorldToModelDirection(dir, inst.angles);
                float t = 0.0f;
                Vec3 n;
                if (models[inst.modelIdx]->traceRayLocal(localOrig, localDir, t, n)) {
                    outDist = t * std::max(0.0001f, std::abs(inst.scale));
                    outNormal = PropModelNormalToWorld(n, inst.angles);
                }
            }
        }
        return true;
    }

    bool hit = false;
    outDist = 999999.0f;
    for (const auto& inst : instances) {
        if (inst.solid == 0) continue;
        if (inst.modelIdx >= models.size() || !models[inst.modelIdx]->loaded) continue;

        MDL_L* m = models[inst.modelIdx];
        const Vec3 localOrig = PropWorldToModelPoint(orig, inst.origin, inst.angles, inst.scale);
        const Vec3 localDir = PropWorldToModelDirection(dir, inst.angles);
        float t = 0.0f; Vec3 n;
        if (m->traceRayLocal(localOrig, localDir, t, n)) {
            const float worldT = t * std::max(0.0001f, std::abs(inst.scale));
            if (worldT < outDist) { outDist = worldT; outNormal = PropModelNormalToWorld(n, inst.angles); hit = true; }
        }
    }
    return hit;
}

PropStatic_L::~PropStatic_L() {
    GLExtFunctions& ext = GetGLExt();
    if (instanceVbo && ext.hasVBO && ext.DeleteBuffers) {
        ext.DeleteBuffers(1, &instanceVbo);
        instanceVbo = 0;
    }
    for (auto m : models) delete m;
}