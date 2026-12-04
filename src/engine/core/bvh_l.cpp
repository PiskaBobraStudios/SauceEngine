#include "bvh_l.h"
#include <algorithm>
#include <cmath>
#include <limits>

void BVHTree_L::clear() {
    nodes.clear();
    tris.clear();
}

void BVHTree_L::computeTriBounds(const BVHTriangle_L& t, Vec3& mn, Vec3& mx) {
    mn.x = std::min(t.v0.x, std::min(t.v1.x, t.v2.x));
    mn.y = std::min(t.v0.y, std::min(t.v1.y, t.v2.y));
    mn.z = std::min(t.v0.z, std::min(t.v1.z, t.v2.z));
    mx.x = std::max(t.v0.x, std::max(t.v1.x, t.v2.x));
    mx.y = std::max(t.v0.y, std::max(t.v1.y, t.v2.y));
    mx.z = std::max(t.v0.z, std::max(t.v1.z, t.v2.z));
}

void BVHTree_L::build(std::vector<BVHTriangle_L> triangles) {
    clear();
    if (triangles.empty()) return;
    tris = std::move(triangles);
    nodes.reserve(tris.size() * 2);
    buildNode(0, static_cast<uint32_t>(tris.size()), 0);
}

int32_t BVHTree_L::buildNode(uint32_t first, uint32_t count, int depth) {
    BVHNode_L node;
    Vec3 bMin{1e30f, 1e30f, 1e30f};
    Vec3 bMax{-1e30f, -1e30f, -1e30f};
    Vec3 cMin{1e30f, 1e30f, 1e30f};
    Vec3 cMax{-1e30f, -1e30f, -1e30f};

    for (uint32_t i = 0; i < count; ++i) {
        const BVHTriangle_L& t = tris[first + i];
        Vec3 tMin, tMax;
        computeTriBounds(t, tMin, tMax);
        bMin.x = std::min(bMin.x, tMin.x);
        bMin.y = std::min(bMin.y, tMin.y);
        bMin.z = std::min(bMin.z, tMin.z);
        bMax.x = std::max(bMax.x, tMax.x);
        bMax.y = std::max(bMax.y, tMax.y);
        bMax.z = std::max(bMax.z, tMax.z);

        const float cx = (t.v0.x + t.v1.x + t.v2.x) * (1.0f / 3.0f);
        const float cy = (t.v0.y + t.v1.y + t.v2.y) * (1.0f / 3.0f);
        const float cz = (t.v0.z + t.v1.z + t.v2.z) * (1.0f / 3.0f);
        cMin.x = std::min(cMin.x, cx);
        cMin.y = std::min(cMin.y, cy);
        cMin.z = std::min(cMin.z, cz);
        cMax.x = std::max(cMax.x, cx);
        cMax.y = std::max(cMax.y, cy);
        cMax.z = std::max(cMax.z, cz);
    }

    node.mn = bMin - Vec3{0.25f, 0.25f, 0.25f};
    node.mx = bMax + Vec3{0.25f, 0.25f, 0.25f};
    const int32_t nodeIdx = static_cast<int32_t>(nodes.size());
    nodes.push_back(node);

    if (count <= 6 || depth >= 28) {
        nodes[static_cast<size_t>(nodeIdx)].firstTri = first;
        nodes[static_cast<size_t>(nodeIdx)].triCount = count;
        return nodeIdx;
    }

    const Vec3 ext = cMax - cMin;
    int axis = 0;
    if (ext.y > ext.x && ext.y >= ext.z) axis = 1;
    else if (ext.z > ext.x && ext.z > ext.y) axis = 2;

    const float extentAxis = (axis == 0) ? ext.x : ((axis == 1) ? ext.y : ext.z);
    if (extentAxis < 1.0e-3f) {
        nodes[static_cast<size_t>(nodeIdx)].firstTri = first;
        nodes[static_cast<size_t>(nodeIdx)].triCount = count;
        return nodeIdx;
    }

    const float splitPos = (axis == 0) ? (cMin.x + cMax.x) * 0.5f :
                           (axis == 1) ? (cMin.y + cMax.y) * 0.5f :
                                         (cMin.z + cMax.z) * 0.5f;

    auto midIt = std::partition(
        tris.begin() + first,
        tris.begin() + first + count,
        [axis, splitPos](const BVHTriangle_L& t) {
            const float c = (axis == 0) ? (t.v0.x + t.v1.x + t.v2.x) * (1.0f / 3.0f) :
                            (axis == 1) ? (t.v0.y + t.v1.y + t.v2.y) * (1.0f / 3.0f) :
                                          (t.v0.z + t.v1.z + t.v2.z) * (1.0f / 3.0f);
            return c < splitPos;
        });

    uint32_t leftCount = static_cast<uint32_t>(midIt - (tris.begin() + first));
    if (leftCount == 0 || leftCount == count) {
        leftCount = count / 2;
        std::nth_element(
            tris.begin() + first,
            tris.begin() + first + leftCount,
            tris.begin() + first + count,
            [axis](const BVHTriangle_L& a, const BVHTriangle_L& b) {
                const float ca = (axis == 0) ? (a.v0.x + a.v1.x + a.v2.x) :
                                 (axis == 1) ? (a.v0.y + a.v1.y + a.v2.y) :
                                               (a.v0.z + a.v1.z + a.v2.z);
                const float cb = (axis == 0) ? (b.v0.x + b.v1.x + b.v2.x) :
                                 (axis == 1) ? (b.v0.y + b.v1.y + b.v2.y) :
                                               (b.v0.z + b.v1.z + b.v2.z);
                return ca < cb;
            });
    }

    const int32_t leftIdx = buildNode(first, leftCount, depth + 1);
    const int32_t rightIdx = buildNode(first + leftCount, count - leftCount, depth + 1);
    nodes[static_cast<size_t>(nodeIdx)].left = leftIdx;
    nodes[static_cast<size_t>(nodeIdx)].right = rightIdx;
    return nodeIdx;
}

static inline bool bvhIntersectAABB(const Vec3& orig, const Vec3& invDir, const bool dirZero[3],
                                    const Vec3& mn, const Vec3& mx, float maxT, float& outNear) {
    float tMin = 0.0f;
    float tMax = maxT;
    const float o[3] = { orig.x, orig.y, orig.z };
    const float iv[3] = { invDir.x, invDir.y, invDir.z };
    const float lo[3] = { mn.x, mn.y, mn.z };
    const float hi[3] = { mx.x, mx.y, mx.z };
    for (int i = 0; i < 3; ++i) {
        if (dirZero[i]) {
            if (o[i] < lo[i] || o[i] > hi[i]) return false;
        } else {
            float t1 = (lo[i] - o[i]) * iv[i];
            float t2 = (hi[i] - o[i]) * iv[i];
            if (t1 > t2) std::swap(t1, t2);
            if (t1 > tMin) tMin = t1;
            if (t2 < tMax) tMax = t2;
            if (tMin > tMax) return false;
        }
    }
    outNear = tMin;
    return tMax >= 0.0f;
}

bool BVHTree_L::traceRay(const Vec3& orig, const Vec3& dir, float maxDist,
                         float& outDist, Vec3& outNormal, int32_t* outTag) const {
    if (nodes.empty() || tris.empty()) return false;

    const bool dirZero[3] = {
        std::abs(dir.x) <= 1.0e-8f,
        std::abs(dir.y) <= 1.0e-8f,
        std::abs(dir.z) <= 1.0e-8f
    };
    const Vec3 invDir{
        dirZero[0] ? 0.0f : (1.0f / dir.x),
        dirZero[1] ? 0.0f : (1.0f / dir.y),
        dirZero[2] ? 0.0f : (1.0f / dir.z)
    };

    float bestDist = maxDist;
    bool hit = false;

    int32_t stack[96];
    int sp = 0;
    float rootNear = 0.0f;
    if (!bvhIntersectAABB(orig, invDir, dirZero, nodes[0].mn, nodes[0].mx, bestDist, rootNear)) {
        return false;
    }
    stack[sp++] = 0;

    while (sp > 0) {
        const BVHNode_L& node = nodes[static_cast<size_t>(stack[--sp])];
        if (node.triCount > 0) {
            for (uint32_t i = 0; i < node.triCount; ++i) {
                const BVHTriangle_L& tri = tris[node.firstTri + i];
                float t = 0.0f;
                Vec3 n;
                if (rayTriangleIntersect(orig, dir, tri.v0, tri.v1, tri.v2, t, n)) {
                    if (t < bestDist) {
                        bestDist = t;
                        outNormal = n;
                        if (outTag) *outTag = tri.tag;
                        hit = true;
                    }
                }
            }
        } else {
            float nearL = 1e30f;
            float nearR = 1e30f;
            const bool hitL = (node.left >= 0) && bvhIntersectAABB(orig, invDir, dirZero,
                nodes[static_cast<size_t>(node.left)].mn, nodes[static_cast<size_t>(node.left)].mx, bestDist, nearL);
            const bool hitR = (node.right >= 0) && bvhIntersectAABB(orig, invDir, dirZero,
                nodes[static_cast<size_t>(node.right)].mn, nodes[static_cast<size_t>(node.right)].mx, bestDist, nearR);
            if (hitL && hitR) {
                if (nearL < nearR) {
                    if (sp < 95) stack[sp++] = node.right;
                    if (sp < 95) stack[sp++] = node.left;
                } else {
                    if (sp < 95) stack[sp++] = node.left;
                    if (sp < 95) stack[sp++] = node.right;
                }
            } else if (hitL) {
                if (sp < 95) stack[sp++] = node.left;
            } else if (hitR) {
                if (sp < 95) stack[sp++] = node.right;
            }
        }
    }

    if (hit) outDist = bestDist;
    return hit;
}

bool BVHTree_L::writeToStream(std::ostream& out) const {
    const uint32_t nodeCount = static_cast<uint32_t>(nodes.size());
    const uint32_t triCount = static_cast<uint32_t>(tris.size());
    out.write(reinterpret_cast<const char*>(&nodeCount), sizeof(nodeCount));
    out.write(reinterpret_cast<const char*>(&triCount), sizeof(triCount));
    if (nodeCount > 0) out.write(reinterpret_cast<const char*>(nodes.data()), nodeCount * sizeof(BVHNode_L));
    if (triCount > 0) out.write(reinterpret_cast<const char*>(tris.data()), triCount * sizeof(BVHTriangle_L));
    return static_cast<bool>(out);
}

bool BVHTree_L::readFromStream(std::istream& in) {
    clear();
    uint32_t nodeCount = 0;
    uint32_t triCount = 0;
    if (!in.read(reinterpret_cast<char*>(&nodeCount), sizeof(nodeCount))) return false;
    if (!in.read(reinterpret_cast<char*>(&triCount), sizeof(triCount))) return false;
    if (nodeCount > 20000000u || triCount > 20000000u) return false;
    if (nodeCount > 0) {
        nodes.resize(nodeCount);
        if (!in.read(reinterpret_cast<char*>(nodes.data()), nodeCount * sizeof(BVHNode_L))) return false;
    }
    if (triCount > 0) {
        tris.resize(triCount);
        if (!in.read(reinterpret_cast<char*>(tris.data()), triCount * sizeof(BVHTriangle_L))) return false;
    }
    return true;
}