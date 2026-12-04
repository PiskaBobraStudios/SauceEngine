#pragma once
#include "math.h"
#include <vector>
#include <cstdint>
#include <istream>
#include <ostream>

struct BVHTriangle_L {
    Vec3 v0{0, 0, 0};
    Vec3 v1{0, 0, 0};
    Vec3 v2{0, 0, 0};
    int32_t tag = -1;
};

struct BVHNode_L {
    Vec3 mn{0, 0, 0};
    Vec3 mx{0, 0, 0};
    int32_t left = -1;
    int32_t right = -1;
    uint32_t firstTri = 0;
    uint32_t triCount = 0;
};

class BVHTree_L {
public:
    void clear();
    void build(std::vector<BVHTriangle_L> triangles);
    bool empty() const { return nodes.empty() || tris.empty(); }

    bool traceRay(const Vec3& orig, const Vec3& dir, float maxDist,
                  float& outDist, Vec3& outNormal, int32_t* outTag = nullptr) const;

    bool writeToStream(std::ostream& out) const;
    bool readFromStream(std::istream& in);

    std::vector<BVHNode_L> nodes;
    std::vector<BVHTriangle_L> tris;

private:
    int32_t buildNode(uint32_t first, uint32_t count, int depth);
    static void computeTriBounds(const BVHTriangle_L& t, Vec3& mn, Vec3& mx);
};