#pragma once
#include "math.h"
#include <vector>
#include <cstdint>
#include <istream>
#include <ostream>
#include <unordered_map>

class BSP_L;

struct NavNode {
    Vec3 pos{0, 0, 0};
    int gx = 0;
    int gz = 0;
    int islandId = 0;
    bool baseWalkable = true;
    bool blockedByObstacle = false;
    std::vector<int> neighbors;
};

struct NavBlocker {
    Vec3 mn{0, 0, 0};
    Vec3 mx{0, 0, 0};
    bool active = true;
};

class NavGrid_L {
public:
    float cellSize = 96.0f;
    float minX = 0.0f;
    float minZ = 0.0f;
    int gridW = 1;
    int gridH = 1;
    std::vector<NavNode> nodes;
    std::vector<std::vector<int>> cellNodes;
    bool built = false;
    bool topologyDirty = false;

    void clear();
    void buildFromMap(BSP_L& map, const std::string& entityData);
    void markTopologyDirty() { topologyDirty = true; }
    void recomputeIslands(const std::vector<NavBlocker>& blockers);

    int findNearestNode(const Vec3& pos, float maxVertDiff = 160.0f) const;
    int getIslandId(const Vec3& pos) const;
    bool isSameIsland(const Vec3& a, const Vec3& b) const;
    bool findNextWaypoint(const Vec3& from, const Vec3& to, Vec3& outNextPos) const;

    bool writeToStream(std::ostream& out) const;
    bool readFromStream(std::istream& in);
};