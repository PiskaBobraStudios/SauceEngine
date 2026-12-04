#pragma once
#include "math.h"
#include <vector>
#include <cstdint>

class FrustumCuller {
public:
    struct Plane {
        float a = 0.0f;
        float b = 0.0f;
        float c = 0.0f;
        float d = 0.0f;
    };

    Plane planes[6]{};
    Vec3 cameraPos{0, 0, 0};
    float backBufferRadius = 118.0f;
    bool valid = false;

    void extractFromCurrentGL(const Vec3& camPos, float backRadius = 118.0f);
    bool isInBackBuffer(const Vec3& mn, const Vec3& mx) const;
    bool isAABBInFrustum(const Vec3& mn, const Vec3& mx) const;
    bool isAABBVisible(const Vec3& mn, const Vec3& mx) const;
    bool isSphereVisible(const Vec3& center, float radius) const;
};

class OcclusionCuller_L {
public:
    ~OcclusionCuller_L();

    void reset(int slotCount);
    void shutdown();

    void collectResults();
    void beginQueryPass();
    void issueAABBQuery(int slot, const Vec3& mn, const Vec3& mx, const Vec3& cameraPos, float margin = 24.0f);
    void endQueryPass();

    bool isOccluded(int slot) const;
    int slotCount() const { return static_cast<int>(m_slots.size()); }

private:
    struct QuerySlot {
        unsigned int queryId = 0;
        bool pending = false;
        bool hasResult = false;
        bool occluded = false;
        int occludedStreak = 0;
    };

    std::vector<QuerySlot> m_slots;
    unsigned int m_boxVbo = 0;
    unsigned int m_boxIbo = 0;
    bool m_inPass = false;
};