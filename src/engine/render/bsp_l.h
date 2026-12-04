#pragma once
#include <vector>
#include <string>
#include <map>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "types.h"
#include "texture_l.h"
#include "../core/bvh_l.h"
#include "../core/visibility_l.h"

class Cubemap_L;
class NavGrid_L;

struct BSPFaceBounds {
    float minX, minY, minZ;
    float maxX, maxY, maxZ;
};

struct TriggerResult {
    std::string targetMap;
    std::string landmark;
};

struct MapTrigger {
    BSPFaceBounds bounds;
    std::string targetMap;
    std::string landmark;
};

struct BSPVertexGPU {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    float lu, lv;
};

struct BSPSectorBatch {
    unsigned int texture = 0;
    unsigned int lightmap = 0;
    int texDataIndex = -1;
    int faceIndex = -1;
    bool alphaTest = false;
    bool transparent = false;
    bool nocull = false;
    bool isDisp = false;
    uint32_t indexOffset = 0;
    uint32_t indexCount = 0;
};

struct BSPSector {
    Vec3 minBounds{0, 0, 0};
    Vec3 maxBounds{0, 0, 0};
    int chunkX = 0;
    int chunkZ = 0;
    bool visible = true;
    bool resident = true;
    unsigned int vbo = 0;
    unsigned int ibo = 0;
    std::vector<BSPVertexGPU> cpuVertices;
    std::vector<uint32_t> cpuIndices;
    std::vector<BSPSectorBatch> opaqueBatches;
    std::vector<BSPSectorBatch> lightmapBatches;
    std::vector<BSPSectorBatch> transparentBatches;
    std::vector<int> faceIndices;
    std::vector<int> dispIndices;
};

class BSP_L {
public:
    std::vector<BSPPlane>    planes;
    std::vector<BSPVertex>   vertices;
    std::vector<BSPEdge>     edges;
    std::vector<int>         surfedges;
    std::vector<BSPFace>     faces;
    std::vector<BSPTexInfo>  texinfos;
    std::vector<BSPTexData>  texdatas;
    std::vector<BSPDispInfo> dispinfos;
    std::vector<BSPDispVert> dispverts;
    std::vector<ColorRGBExp32> lightingData;
    std::vector<unsigned int> faceLightmapTextures;
    unsigned int modelLightmapVolumeTexture = 0;
    Vec3 modelLightmapVolumeMin{0,0,0};
    Vec3 modelLightmapVolumeMax{1,1,1};
    int modelLightmapVolW = 0;
    int modelLightmapVolH = 0;
    int modelLightmapVolD = 0;
    std::vector<unsigned char> modelLightmapVolPixels;

    std::vector<unsigned char> faceBloomEligible;
    std::vector<char>        texDataStringData;
    std::vector<int>         texDataStringTable;
    std::vector<BSPModel>    models;
    std::vector<char>        pakfileData;

    std::string entityData;
    std::map<int, unsigned int> glTextures;
    std::vector<bool> faceRenderable;
    std::vector<bool> faceCollision;
    std::vector<GeneratedDispTri> dispTriangles;
    std::vector<BSPFaceBounds> faceBounds;
    std::vector<MapTrigger> changelevelTriggers;
    Texture_L* textureSystem = nullptr;

    BVHTree_L collisionBVH;
    std::vector<BSPSector> sectors;
    bool chunkStreamingEnabled = false;
    bool hasVisibilityState = false;
    int activeChunkX = 0;
    int activeChunkZ = 0;
    float chunkSize = 2048.0f;
    int chunkRadius = 1;
    float worldExtent = 0.0f;
    Vec3 worldMinBounds{0,0,0};
    Vec3 worldMaxBounds{0,0,0};

    std::string mapSkyboxName = "";
    std::string sourceMapKey = "";
    uint64_t mapContentHash = 0;
    bool loadedFromCache = false;
    std::vector<char> staticPropData;
    int staticPropVersion = 0;

    bool loadMap(const std::string& filename);
    bool loadMapFromData(const std::vector<char>& data, const std::string& sourceName = "<memory>");
    void setupTextures(Texture_L& texL);
    void buildDisplacements();
    void buildLightmaps();
    void buildModelLightmapVolume();

    void updateVisibility(const FrustumCuller& frustum, const OcclusionCuller_L* occlusion, const Vec3& cameraPos);
    void issueOcclusionQueries(OcclusionCuller_L& occlusion, const FrustumCuller& frustum);
    int findSectorAt(const Vec3& pos) const;
    bool isSectorVisible(int sectorIndex) const;
    std::string getSauceCachePath() const;
    bool tryLoadCachedNavGrid(NavGrid_L& navOut) const;
    void saveFullSauceCache(const NavGrid_L* navIn = nullptr) const;

    void renderWorld();
    void renderTransparentWorld();
    void renderFlashlight(const Vec3& origin, const Vec3& direction, float range = 1200.0f, float coneDegrees = 42.0f);
    void renderCubemapReflections(const Vec3& viewerPosition, const Cubemap_L& cubemaps);
    void renderLightmaps();
    float sampleLightmapBrightness(const Vec3& worldPos) const;
    Vec3 sampleLightmapColor(const Vec3& worldPos) const;
    Vec3 sampleLightmapLighting(const Vec3& worldPos, float* outBrightness = nullptr) const;
    bool sampleLightmapLighting(const Vec3& worldPos, Vec3& outColor, float* outBrightness) const;
    Vec3 getPlayerSpawn();
    bool traceRay(const Vec3& orig, const Vec3& dir, float& outDist, Vec3& outNormal);
    std::string getHitTextureName(const Vec3& orig, const Vec3& dir);
    TriggerResult checkTriggers(const Vec3& pos, float radius, float height);
    bool findLandmark(const std::string& name, Vec3& outPos);
    bool textureHasAlpha(unsigned int texture) const;
    void releaseRenderResources();
    void setChunkRadius(int radius) { chunkRadius = std::max(1, std::min(4, radius)); }

private:
    float parseSafeFloat(const std::string& str, float def = 0.0f);
    int parseSafeInt(const std::string& str, int def = 0);

    template<typename T>
    bool readLumpSafe(std::ifstream& file, const BSPLump& lump,
        std::vector<T>& vec, size_t fileSize, const char* lumpName)
    {
        vec.clear();
        if (lump.length <= 0 || lump.offset <= 0) return true;
        size_t off = static_cast<size_t>(lump.offset);
        size_t len = static_cast<size_t>(lump.length);
        if (off >= fileSize || len > fileSize || off + len > fileSize) {
            std::cout << "[BSP] WARNING: Lump '" << lumpName << "' out of bounds, skipping." << std::endl;
            return true;
        }
        size_t elemSize = sizeof(T);
        size_t count = len / elemSize;
        if (count == 0) return true;
        if (count > 50000000) {
            std::cout << "[BSP] WARNING: Lump '" << lumpName << "' too large (" << count << " elements), skipping." << std::endl;
            return true;
        }
        try {
            vec.resize(count);
        } catch (...) {
            std::cout << "[BSP] ERROR: Out of memory for lump '" << lumpName << "'" << std::endl;
            return false;
        }
        file.seekg(static_cast<std::streamoff>(off), std::ios::beg);
        file.read(reinterpret_cast<char*>(vec.data()), count * elemSize);
        if (!file.good()) {
            std::cout << "[BSP] WARNING: Read error on lump '" << lumpName << "'" << std::endl;
            vec.clear();
        }
        return true;
    }

    template<typename T>
    bool readLumpSafe(const std::vector<char>& data, const BSPLump& lump,
        std::vector<T>& vec, size_t fileSize, const char* lumpName)
    {
        vec.clear();
        if (lump.length <= 0 || lump.offset <= 0) return true;
        const size_t off = static_cast<size_t>(lump.offset);
        const size_t len = static_cast<size_t>(lump.length);
        if (off >= fileSize || len > fileSize || off + len > fileSize) {
            std::cout << "[BSP] WARNING: Lump '" << lumpName << "' out of bounds, skipping." << std::endl;
            return true;
        }
        const size_t elemSize = sizeof(T);
        const size_t count = len / elemSize;
        if (count == 0) return true;
        if (count > 50000000) {
            std::cout << "[BSP] WARNING: Lump '" << lumpName << "' too large (" << count << " elements), skipping." << std::endl;
            return true;
        }
        try { vec.resize(count); }
        catch (...) {
            std::cout << "[BSP] ERROR: Out of memory for lump '" << lumpName << "'" << std::endl;
            return false;
        }
        std::memcpy(vec.data(), data.data() + off, count * elemSize);
        return true;
    }

    void validateFaces();
    void classifyFaces();
    void buildCollisionBVH();
    void buildSectors();
    void uploadSectorGPU(BSPSector& s);
    void releaseSectorGPU(BSPSector& s);
    void updateStreamingChunks(const Vec3& cameraPos, bool forceAll = false);
    void bindSectorBatchTextures();
    bool tryLoadSauceCache(NavGrid_L* navOut = nullptr);
    void uploadModelLightmapVolumeTexture();
    void parseEntities();
    std::string extractEntityValue(const std::string& block, const std::string& key);
    void precalculateBounds();
    Vec3 getFaceOutwardNormal(size_t fIdx) const;
    std::string getTexDataName(int tData) const;
};