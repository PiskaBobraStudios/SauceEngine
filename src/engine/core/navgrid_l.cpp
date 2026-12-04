#include "navgrid_l.h"
#include "../render/bsp_l.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <sstream>
#include <limits>

namespace {
static bool pointInExpandedAABB(const Vec3& p, const Vec3& mn, const Vec3& mx, float padXZ, float padY) {
    return p.x >= mn.x - padXZ && p.x <= mx.x + padXZ &&
           p.y >= mn.y - padY && p.y <= mx.y + padY &&
           p.z >= mn.z - padXZ && p.z <= mx.z + padXZ;
}

static bool segmentIntersectsExpandedAABB(const Vec3& a, const Vec3& b, const Vec3& mn, const Vec3& mx, float padXZ, float padY) {
    const Vec3 bmn{mn.x - padXZ, mn.y - padY, mn.z - padXZ};
    const Vec3 bmx{mx.x + padXZ, mx.y + padY, mx.z + padXZ};
    float tmin = 0.0f;
    float tmax = 1.0f;
    const float ds[3] = {b.x - a.x, b.y - a.y, b.z - a.z};
    const float as[3] = {a.x, a.y, a.z};
    const float mns[3] = {bmn.x, bmn.y, bmn.z};
    const float mxs[3] = {bmx.x, bmx.y, bmx.z};
    for (int i = 0; i < 3; ++i) {
        if (std::abs(ds[i]) < 1e-6f) {
            if (as[i] < mns[i] || as[i] > mxs[i]) return false;
        } else {
            float inv = 1.0f / ds[i];
            float t1 = (mns[i] - as[i]) * inv;
            float t2 = (mxs[i] - as[i]) * inv;
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    return true;
}

static void extractOriginList(const std::string& entityData, std::vector<Vec3>& outPoints) {
    size_t pos = 0;
    while ((pos = entityData.find('{', pos)) != std::string::npos) {
        size_t endPos = entityData.find('}', pos);
        if (endPos == std::string::npos) break;
        std::string block = entityData.substr(pos, endPos - pos);
        size_t op = block.find("\"origin\"");
        if (op != std::string::npos) {
            size_t qs = block.find('\"', op + 8);
            if (qs != std::string::npos) {
                ++qs;
                size_t qe = block.find('\"', qs);
                if (qe != std::string::npos) {
                    std::istringstream ss(block.substr(qs, qe - qs));
                    float x = 0.0f, y = 0.0f, z = 0.0f;
                    if (ss >> x >> y >> z) {
                        outPoints.push_back({x, z, -y});
                    }
                }
            }
        }
        pos = endPos + 1;
    }
}
}

void NavGrid_L::clear() {
    cellSize = 96.0f;
    minX = 0.0f;
    minZ = 0.0f;
    gridW = 1;
    gridH = 1;
    nodes.clear();
    cellNodes.clear();
    built = false;
    topologyDirty = false;
}

void NavGrid_L::buildFromMap(BSP_L& map, const std::string& entityData) {
    clear();

    Vec3 wMin{1e9f, 1e9f, 1e9f};
    Vec3 wMax{-1e9f, -1e9f, -1e9f};
    bool hasGeo = false;

    for (size_t i = 0; i < map.faceBounds.size(); ++i) {
        if (i < map.faceCollision.size() && !map.faceCollision[i] &&
            i < map.faceRenderable.size() && !map.faceRenderable[i]) continue;
        const auto& b = map.faceBounds[i];
        if (b.maxX < b.minX) continue;
        wMin.x = std::min(wMin.x, b.minX);
        wMin.y = std::min(wMin.y, b.minY);
        wMin.z = std::min(wMin.z, b.minZ);
        wMax.x = std::max(wMax.x, b.maxX);
        wMax.y = std::max(wMax.y, b.maxY);
        wMax.z = std::max(wMax.z, b.maxZ);
        hasGeo = true;
    }
    for (const auto& t : map.dispTriangles) {
        for (int k = 0; k < 3; ++k) {
            wMin.x = std::min(wMin.x, t.v[k].x);
            wMin.y = std::min(wMin.y, t.v[k].y);
            wMin.z = std::min(wMin.z, t.v[k].z);
            wMax.x = std::max(wMax.x, t.v[k].x);
            wMax.y = std::max(wMax.y, t.v[k].y);
            wMax.z = std::max(wMax.z, t.v[k].z);
            hasGeo = true;
        }
    }
    if (!hasGeo) return;

    const float spanX = std::max(96.0f, wMax.x - wMin.x);
    const float spanZ = std::max(96.0f, wMax.z - wMin.z);
    const float maxSpan = std::max(spanX, spanZ);
    cellSize = std::max(96.0f, maxSpan / 220.0f);
    minX = wMin.x;
    minZ = wMin.z;
    gridW = std::clamp(static_cast<int>(std::ceil(spanX / cellSize)), 1, 224);
    gridH = std::clamp(static_cast<int>(std::ceil(spanZ / cellSize)), 1, 224);
    cellNodes.resize(static_cast<size_t>(gridW) * static_cast<size_t>(gridH));

    std::vector<uint8_t> colOccupied(static_cast<size_t>(gridW) * static_cast<size_t>(gridH), 0);
    auto markRect = [&](float bx0, float bx1, float bz0, float bz1) {
        const int x0 = std::clamp(static_cast<int>(std::floor((bx0 - minX) / cellSize)), 0, gridW - 1);
        const int x1 = std::clamp(static_cast<int>(std::floor((bx1 - minX) / cellSize)), 0, gridW - 1);
        const int z0 = std::clamp(static_cast<int>(std::floor((bz0 - minZ) / cellSize)), 0, gridH - 1);
        const int z1 = std::clamp(static_cast<int>(std::floor((bz1 - minZ) / cellSize)), 0, gridH - 1);
        for (int gz = z0; gz <= z1; ++gz) {
            for (int gx = x0; gx <= x1; ++gx) {
                colOccupied[static_cast<size_t>(gz) * static_cast<size_t>(gridW) + static_cast<size_t>(gx)] = 1;
            }
        }
    };
    for (size_t i = 0; i < map.faceBounds.size(); ++i) {
        if (i < map.faceCollision.size() && !map.faceCollision[i]) continue;
        const auto& b = map.faceBounds[i];
        markRect(b.minX, b.maxX, b.minZ, b.maxZ);
    }
    for (const auto& t : map.dispTriangles) {
        const float bx0 = std::min({t.v[0].x, t.v[1].x, t.v[2].x});
        const float bx1 = std::max({t.v[0].x, t.v[1].x, t.v[2].x});
        const float bz0 = std::min({t.v[0].z, t.v[1].z, t.v[2].z});
        const float bz1 = std::max({t.v[0].z, t.v[1].z, t.v[2].z});
        markRect(bx0, bx1, bz0, bz1);
    }

    auto tryAddFloorAt = [&](int gx, int gz, float cx, float cz, float floorY, const Vec3& normal) {
        if (normal.y < 0.60f) return;
        float upDist = 0.0f;
        Vec3 upNormal{0, 0, 0};
        if (map.traceRay({cx, floorY + 8.0f, cz}, {0.0f, 1.0f, 0.0f}, upDist, upNormal)) {
            if (upDist < 52.0f) return;
        }
        auto& bucket = cellNodes[static_cast<size_t>(gz) * static_cast<size_t>(gridW) + static_cast<size_t>(gx)];
        for (int ni : bucket) {
            if (std::abs(nodes[static_cast<size_t>(ni)].pos.y - floorY) < 60.0f) return;
        }
        if (bucket.size() >= 6) return;
        NavNode node;
        node.pos = {cx, floorY, cz};
        node.gx = gx;
        node.gz = gz;
        node.islandId = 1;
        node.baseWalkable = true;
        node.blockedByObstacle = false;
        const int idx = static_cast<int>(nodes.size());
        nodes.push_back(node);
        bucket.push_back(idx);
    };

    for (int gz = 0; gz < gridH; ++gz) {
        const float cz = minZ + (static_cast<float>(gz) + 0.5f) * cellSize;
        for (int gx = 0; gx < gridW; ++gx) {
            if (!colOccupied[static_cast<size_t>(gz) * static_cast<size_t>(gridW) + static_cast<size_t>(gx)]) continue;
            const float cx = minX + (static_cast<float>(gx) + 0.5f) * cellSize;
            float probeY = wMax.y + 32.0f;
            for (int layer = 0; layer < 4 && probeY > wMin.y - 16.0f; ++layer) {
                float hitDist = 0.0f;
                Vec3 hitNormal{0, 0, 0};
                if (!map.traceRay({cx, probeY, cz}, {0.0f, -1.0f, 0.0f}, hitDist, hitNormal)) break;
                const float floorY = probeY - hitDist;
                if (floorY < wMin.y - 32.0f || floorY > wMax.y + 32.0f) break;
                tryAddFloorAt(gx, gz, cx, cz, floorY, hitNormal);
                probeY = floorY - 76.0f;
            }
        }
    }

    std::vector<Vec3> entityPoints;
    extractOriginList(entityData, entityPoints);
    for (const Vec3& ep : entityPoints) {
        const int gx = std::clamp(static_cast<int>(std::floor((ep.x - minX) / cellSize)), 0, gridW - 1);
        const float cx = minX + (static_cast<float>(gx) + 0.5f) * cellSize;
        const int gz = std::clamp(static_cast<int>(std::floor((ep.z - minZ) / cellSize)), 0, gridH - 1);
        const float cz = minZ + (static_cast<float>(gz) + 0.5f) * cellSize;
        float hitDist = 0.0f;
        Vec3 hitNormal{0, 0, 0};
        if (map.traceRay({cx, ep.y + 48.0f, cz}, {0.0f, -1.0f, 0.0f}, hitDist, hitNormal) && hitDist < 220.0f) {
            tryAddFloorAt(gx, gz, cx, cz, ep.y + 48.0f - hitDist, hitNormal);
        }
    }

    const int dirs[8][2] = {{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,-1},{-1,1},{1,1}};
    for (size_t i = 0; i < nodes.size(); ++i) {
        const NavNode& a = nodes[i];
        for (int d = 0; d < 8; ++d) {
            const int ngx = a.gx + dirs[d][0];
            const int ngz = a.gz + dirs[d][1];
            if (ngx < 0 || ngx >= gridW || ngz < 0 || ngz >= gridH) continue;
            const auto& bucket = cellNodes[static_cast<size_t>(ngz) * static_cast<size_t>(gridW) + static_cast<size_t>(ngx)];
            int bestJ = -1;
            float bestDy = 52.0f;
            for (int j : bucket) {
                const float dy = std::abs(nodes[static_cast<size_t>(j)].pos.y - a.pos.y);
                if (dy < bestDy) {
                    bestDy = dy;
                    bestJ = j;
                }
            }
            if (bestJ < 0) continue;
            const Vec3 fromPt{a.pos.x, a.pos.y + 38.0f, a.pos.z};
            const Vec3 toPt{nodes[static_cast<size_t>(bestJ)].pos.x, nodes[static_cast<size_t>(bestJ)].pos.y + 38.0f, nodes[static_cast<size_t>(bestJ)].pos.z};
            const Vec3 delta = toPt - fromPt;
            const float dist = delta.length();
            if (dist < 1e-3f) continue;
            float hitD = 0.0f;
            Vec3 hitN{0, 0, 0};
            if (!map.traceRay(fromPt, delta * (1.0f / dist), hitD, hitN) || hitD >= dist - 8.0f) {
                nodes[i].neighbors.push_back(bestJ);
            }
        }
    }

    built = !nodes.empty();
    recomputeIslands({});
}

void NavGrid_L::recomputeIslands(const std::vector<NavBlocker>& blockers) {
    topologyDirty = false;
    if (nodes.empty()) return;

    for (auto& n : nodes) {
        n.blockedByObstacle = false;
        n.islandId = 0;
        const Vec3 probe{n.pos.x, n.pos.y + 36.0f, n.pos.z};
        for (const auto& b : blockers) {
            if (!b.active) continue;
            if (pointInExpandedAABB(probe, b.mn, b.mx, 18.0f, 16.0f)) {
                n.blockedByObstacle = true;
                break;
            }
        }
    }

    int currentIsland = 0;
    std::queue<int> q;
    for (size_t start = 0; start < nodes.size(); ++start) {
        if (nodes[start].blockedByObstacle || nodes[start].islandId != 0) continue;
        ++currentIsland;
        nodes[start].islandId = currentIsland;
        q.push(static_cast<int>(start));

        while (!q.empty()) {
            const int uIdx = q.front();
            q.pop();
            const NavNode& u = nodes[static_cast<size_t>(uIdx)];
            const Vec3 pu{u.pos.x, u.pos.y + 36.0f, u.pos.z};

            for (int vIdx : u.neighbors) {
                NavNode& v = nodes[static_cast<size_t>(vIdx)];
                if (v.blockedByObstacle || v.islandId != 0) continue;

                bool edgeBlocked = false;
                if (!blockers.empty()) {
                    const Vec3 pv{v.pos.x, v.pos.y + 36.0f, v.pos.z};
                    for (const auto& b : blockers) {
                        if (!b.active) continue;
                        if (segmentIntersectsExpandedAABB(pu, pv, b.mn, b.mx, 14.0f, 12.0f)) {
                            edgeBlocked = true;
                            break;
                        }
                    }
                }
                if (edgeBlocked) continue;

                v.islandId = currentIsland;
                q.push(vIdx);
            }
        }
    }
}

int NavGrid_L::findNearestNode(const Vec3& pos, float maxVertDiff) const {
    if (!built || nodes.empty()) return -1;
    const int gx0 = std::clamp(static_cast<int>(std::floor((pos.x - minX) / cellSize)), 0, gridW - 1);
    const int gz0 = std::clamp(static_cast<int>(std::floor((pos.z - minZ) / cellSize)), 0, gridH - 1);

    int best = -1;
    float bestScore = 1e30f;

    for (int rad = 0; rad <= 3; ++rad) {
        for (int dz = -rad; dz <= rad; ++dz) {
            const int gz = gz0 + dz;
            if (gz < 0 || gz >= gridH) continue;
            for (int dx = -rad; dx <= rad; ++dx) {
                if (std::abs(dx) != rad && std::abs(dz) != rad) continue;
                const int gx = gx0 + dx;
                if (gx < 0 || gx >= gridW) continue;
                const auto& bucket = cellNodes[static_cast<size_t>(gz) * static_cast<size_t>(gridW) + static_cast<size_t>(gx)];
                for (int ni : bucket) {
                    const NavNode& n = nodes[static_cast<size_t>(ni)];
                    if (n.blockedByObstacle || n.islandId <= 0) continue;
                    const float dy = std::abs(n.pos.y - pos.y);
                    if (dy > maxVertDiff) continue;
                    const float d2 = (n.pos.x - pos.x) * (n.pos.x - pos.x) +
                                     dy * dy * 4.0f +
                                     (n.pos.z - pos.z) * (n.pos.z - pos.z);
                    if (d2 < bestScore) {
                        bestScore = d2;
                        best = ni;
                    }
                }
            }
        }
        if (best >= 0) return best;
    }
    return -1;
}

int NavGrid_L::getIslandId(const Vec3& pos) const {
    const int idx = findNearestNode(pos, 180.0f);
    if (idx < 0) return 0;
    return nodes[static_cast<size_t>(idx)].islandId;
}

bool NavGrid_L::isSameIsland(const Vec3& a, const Vec3& b) const {
    const int ia = getIslandId(a);
    const int ib = getIslandId(b);
    if (ia <= 0 || ib <= 0) return true;
    return ia == ib;
}

bool NavGrid_L::findNextWaypoint(const Vec3& from, const Vec3& to, Vec3& outNextPos) const {
    if (!built || nodes.empty()) return false;
    const int startIdx = findNearestNode(from, 160.0f);
    const int goalIdx = findNearestNode(to, 160.0f);
    if (startIdx < 0 || goalIdx < 0) return false;
    if (nodes[static_cast<size_t>(startIdx)].islandId != nodes[static_cast<size_t>(goalIdx)].islandId) return false;
    if (startIdx == goalIdx) {
        outNextPos = to;
        return true;
    }

    const size_t nCount = nodes.size();
    struct OpenItem {
        float f;
        int idx;
        bool operator>(const OpenItem& o) const { return f > o.f; }
    };

    std::vector<float> gScore(nCount, std::numeric_limits<float>::max());
    std::vector<int> parent(nCount, -1);
    std::vector<uint8_t> closed(nCount, 0);
    std::priority_queue<OpenItem, std::vector<OpenItem>, std::greater<OpenItem>> open;

    auto heuristic = [&](int idx) {
        return (nodes[static_cast<size_t>(idx)].pos - nodes[static_cast<size_t>(goalIdx)].pos).length();
    };

    gScore[static_cast<size_t>(startIdx)] = 0.0f;
    open.push({heuristic(startIdx), startIdx});

    int expanded = 0;
    bool found = false;
    int closestReached = startIdx;
    float closestDist = heuristic(startIdx);

    while (!open.empty() && expanded < 2048) {
        const int cur = open.top().idx;
        open.pop();
        if (closed[static_cast<size_t>(cur)]) continue;
        closed[static_cast<size_t>(cur)] = 1;
        ++expanded;

        if (cur == goalIdx) {
            found = true;
            break;
        }

        const float hCur = heuristic(cur);
        if (hCur < closestDist) {
            closestDist = hCur;
            closestReached = cur;
        }

        const NavNode& u = nodes[static_cast<size_t>(cur)];
        for (int nb : u.neighbors) {
            const NavNode& v = nodes[static_cast<size_t>(nb)];
            if (v.blockedByObstacle || v.islandId != u.islandId || closed[static_cast<size_t>(nb)]) continue;
            const float step = (v.pos - u.pos).length();
            const float ng = gScore[static_cast<size_t>(cur)] + step;
            if (ng < gScore[static_cast<size_t>(nb)]) {
                gScore[static_cast<size_t>(nb)] = ng;
                parent[static_cast<size_t>(nb)] = cur;
                open.push({ng + heuristic(nb), nb});
            }
        }
    }

    int target = found ? goalIdx : closestReached;
    if (target == startIdx) {
        outNextPos = nodes[static_cast<size_t>(target)].pos;
        return found;
    }

    int nextStep = target;
    while (parent[static_cast<size_t>(nextStep)] >= 0 && parent[static_cast<size_t>(nextStep)] != startIdx) {
        nextStep = parent[static_cast<size_t>(nextStep)];
    }

    outNextPos = nodes[static_cast<size_t>(nextStep)].pos;
    return true;
}

bool NavGrid_L::writeToStream(std::ostream& out) const {
    const uint32_t magic = 0x4E415631u;
    out.write(reinterpret_cast<const char*>(&magic), 4);
    out.write(reinterpret_cast<const char*>(&cellSize), sizeof(cellSize));
    out.write(reinterpret_cast<const char*>(&minX), sizeof(minX));
    out.write(reinterpret_cast<const char*>(&minZ), sizeof(minZ));
    out.write(reinterpret_cast<const char*>(&gridW), sizeof(gridW));
    out.write(reinterpret_cast<const char*>(&gridH), sizeof(gridH));
    const uint32_t nCount = static_cast<uint32_t>(nodes.size());
    out.write(reinterpret_cast<const char*>(&nCount), 4);
    for (const auto& n : nodes) {
        out.write(reinterpret_cast<const char*>(&n.pos), sizeof(Vec3));
        out.write(reinterpret_cast<const char*>(&n.gx), sizeof(int));
        out.write(reinterpret_cast<const char*>(&n.gz), sizeof(int));
        out.write(reinterpret_cast<const char*>(&n.islandId), sizeof(int));
        const uint8_t bw = n.baseWalkable ? 1 : 0;
        out.write(reinterpret_cast<const char*>(&bw), 1);
        const uint32_t deg = static_cast<uint32_t>(n.neighbors.size());
        out.write(reinterpret_cast<const char*>(&deg), 4);
        if (deg > 0) out.write(reinterpret_cast<const char*>(n.neighbors.data()), static_cast<std::streamsize>(deg) * 4);
    }
    return static_cast<bool>(out);
}

bool NavGrid_L::readFromStream(std::istream& in) {
    clear();
    uint32_t magic = 0;
    if (!in.read(reinterpret_cast<char*>(&magic), 4) || magic != 0x4E415631u) return false;
    if (!in.read(reinterpret_cast<char*>(&cellSize), sizeof(cellSize))) return false;
    if (!in.read(reinterpret_cast<char*>(&minX), sizeof(minX))) return false;
    if (!in.read(reinterpret_cast<char*>(&minZ), sizeof(minZ))) return false;
    if (!in.read(reinterpret_cast<char*>(&gridW), sizeof(gridW))) return false;
    if (!in.read(reinterpret_cast<char*>(&gridH), sizeof(gridH))) return false;
    if (gridW <= 0 || gridH <= 0 || gridW > 1024 || gridH > 1024) return false;
    uint32_t nCount = 0;
    if (!in.read(reinterpret_cast<char*>(&nCount), 4) || nCount > 2000000u) return false;

    cellNodes.resize(static_cast<size_t>(gridW) * static_cast<size_t>(gridH));
    nodes.resize(nCount);
    for (uint32_t i = 0; i < nCount; ++i) {
        NavNode& n = nodes[i];
        if (!in.read(reinterpret_cast<char*>(&n.pos), sizeof(Vec3))) return false;
        if (!in.read(reinterpret_cast<char*>(&n.gx), sizeof(int))) return false;
        if (!in.read(reinterpret_cast<char*>(&n.gz), sizeof(int))) return false;
        if (!in.read(reinterpret_cast<char*>(&n.islandId), sizeof(int))) return false;
        uint8_t bw = 1;
        if (!in.read(reinterpret_cast<char*>(&bw), 1)) return false;
        n.baseWalkable = bw != 0;
        n.blockedByObstacle = false;
        uint32_t deg = 0;
        if (!in.read(reinterpret_cast<char*>(&deg), 4) || deg > 64u) return false;
        n.neighbors.resize(deg);
        if (deg > 0 && !in.read(reinterpret_cast<char*>(n.neighbors.data()), static_cast<std::streamsize>(deg) * 4)) return false;
        if (n.gx >= 0 && n.gx < gridW && n.gz >= 0 && n.gz < gridH) {
            cellNodes[static_cast<size_t>(n.gz) * static_cast<size_t>(gridW) + static_cast<size_t>(n.gx)].push_back(static_cast<int>(i));
        }
    }
    built = !nodes.empty();
    return true;
}