#include "bsp_l.h"
#include "gl_ext_l.h"
#include "fs_compat.h"
#include "cubemap_l.h"
#include "../core/navgrid_l.h"
#include <iostream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <filesystem>
#include <unordered_map>
#include <GLFW/glfw3.h>

#if defined(_WIN32) && defined(_M_IX86)
#define BSP_GLAPIENTRY __stdcall
#else
#define BSP_GLAPIENTRY
#endif

#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_TEXTURE1
#define GL_TEXTURE1 0x84C1
#endif
#ifndef GL_ACTIVE_TEXTURE
#define GL_ACTIVE_TEXTURE 0x84E0
#endif
#ifndef GL_TEXTURE_BINDING_3D
#define GL_TEXTURE_BINDING_3D 0x806A
#endif
#ifndef GL_COMBINE
#define GL_COMBINE 0x8570
#endif
#ifndef GL_RGB_SCALE
#define GL_RGB_SCALE 0x8573
#endif
#ifndef GL_SOURCE0_RGB
#define GL_SOURCE0_RGB 0x8580
#endif
#ifndef GL_SOURCE1_RGB
#define GL_SOURCE1_RGB 0x8581
#endif
#ifndef GL_OPERAND0_RGB
#define GL_OPERAND0_RGB 0x8590
#endif
#ifndef GL_OPERAND1_RGB
#define GL_OPERAND1_RGB 0x8591
#endif
#ifndef GL_SOURCE0_ALPHA
#define GL_SOURCE0_ALPHA 0x8588
#endif
#ifndef GL_SOURCE1_ALPHA
#define GL_SOURCE1_ALPHA 0x8589
#endif
#ifndef GL_OPERAND0_ALPHA
#define GL_OPERAND0_ALPHA 0x8598
#endif
#ifndef GL_OPERAND1_ALPHA
#define GL_OPERAND1_ALPHA 0x8599
#endif
#ifndef GL_PREVIOUS
#define GL_PREVIOUS 0x8578
#endif
#ifndef GL_PRIMARY_COLOR
#define GL_PRIMARY_COLOR 0x8577
#endif
#ifndef GL_TEXTURE_ENV_MODE
#define GL_TEXTURE_ENV_MODE 0x2200
#endif
#ifndef GL_COMBINE_RGB
#define GL_COMBINE_RGB 0x8571
#endif
#ifndef GL_COMBINE_ALPHA
#define GL_COMBINE_ALPHA 0x8572
#endif
#ifndef GL_MODULATE
#define GL_MODULATE 0x2100
#endif
#ifndef GL_REPLACE
#define GL_REPLACE 0x1E01
#endif
typedef void (*PFNGLACTIVETEXTUREPROC_BSP)(GLenum);
typedef void (*PFNGLMULTITEXCOORD2FPROC_BSP)(GLenum, GLfloat, GLfloat);
typedef void (*PFNGLMULTITEXCOORD3FPROC_BSP)(GLenum, GLfloat, GLfloat, GLfloat);
static PFNGLACTIVETEXTUREPROC_BSP glActiveTexture_BSP = nullptr;
static PFNGLMULTITEXCOORD2FPROC_BSP glMultiTexCoord2f_BSP = nullptr;
static PFNGLMULTITEXCOORD3FPROC_BSP glMultiTexCoord3f_BSP = nullptr;

namespace {
static void EnsureBSPMultitexture() {
    InitGLExt();
    if (!glActiveTexture_BSP) glActiveTexture_BSP = reinterpret_cast<PFNGLACTIVETEXTUREPROC_BSP>(glfwGetProcAddress("glActiveTexture"));
    if (!glMultiTexCoord2f_BSP) glMultiTexCoord2f_BSP = reinterpret_cast<PFNGLMULTITEXCOORD2FPROC_BSP>(glfwGetProcAddress("glMultiTexCoord2f"));
    if (!glMultiTexCoord3f_BSP) glMultiTexCoord3f_BSP = reinterpret_cast<PFNGLMULTITEXCOORD3FPROC_BSP>(glfwGetProcAddress("glMultiTexCoord3f"));
}

static uint64_t hashBytesFNV1a(const void* data, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint64_t h = 14695981039346656037ULL;
    const size_t step = len > 65536 ? (len / 16384) : 1;
    for (size_t i = 0; i < len; i += step) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    h ^= static_cast<uint64_t>(len);
    h *= 1099511628211ULL;
    return h;
}

static std::string sanitizeKey(const std::string& raw) {
    std::string base = raw;
    const size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base = base.substr(slash + 1);
    std::string out;
    out.reserve(base.size());
    for (unsigned char c : base) {
        if (std::isalnum(c) || c == '_' || c == '-') out.push_back(static_cast<char>(std::tolower(c)));
        else out.push_back('_');
    }
    if (out.empty()) out = "map";
    return out;
}

static bool isToolNonRenderableName(const std::string& low) {
    if (low.find("tools/") != std::string::npos || low.find("tools\\") != std::string::npos || low.rfind("tools", 0) == 0) {
        if (low.find("trigger") != std::string::npos ||
            low.find("playerclip") != std::string::npos ||
            low.find("npcclip") != std::string::npos ||
            low.find("clip") != std::string::npos ||
            low.find("skybox") != std::string::npos ||
            low.find("skip") != std::string::npos ||
            low.find("hint") != std::string::npos ||
            low.find("invisible") != std::string::npos ||
            low.find("fog") != std::string::npos ||
            low.find("areaportal") != std::string::npos ||
            low.find("blocklight") != std::string::npos) {
            return true;
        }
    }
    return low.find("toolstrigger") != std::string::npos ||
           low.find("toolsplayerclip") != std::string::npos ||
           low.find("toolsnpcclip") != std::string::npos ||
           low.find("toolsclip") != std::string::npos ||
           low.find("toolshint") != std::string::npos ||
           low.find("toolsskip") != std::string::npos;
}

static bool isNonSolidToolName(const std::string& low) {
    if (low.find("trigger") != std::string::npos ||
        low.find("hint") != std::string::npos ||
        low.find("skip") != std::string::npos ||
        low.find("skybox") != std::string::npos ||
        low.find("fog") != std::string::npos ||
        low.find("areaportal") != std::string::npos ||
        low.find("blocklight") != std::string::npos) {
        return true;
    }
    return false;
}
}

float BSP_L::parseSafeFloat(const std::string& str, float def) {
    if (str.empty()) return def;
    std::istringstream ss(str);
    float val;
    if (ss >> val) return val;
    return def;
}

int BSP_L::parseSafeInt(const std::string& str, int def) {
    if (str.empty()) return def;
    std::istringstream ss(str);
    int val;
    if (ss >> val) return val;
    return def;
}

bool BSP_L::loadMap(const std::string& filename) {
    std::ifstream file(FsCompat::fromUtf8(filename), std::ios::binary);
    if (!file.is_open()) {
        std::cout << "[BSP] ERROR: Cannot open file " << filename << std::endl;
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size < 0 || size > static_cast<std::streamoff>(1024ll * 1024ll * 1024ll)) {
        std::cout << "[BSP] ERROR: Invalid BSP size" << std::endl;
        return false;
    }
    file.seekg(0, std::ios::beg);
    std::vector<char> data(static_cast<size_t>(size));
    if (!data.empty() && !file.read(data.data(), size)) {
        std::cout << "[BSP] ERROR: Cannot read BSP file " << filename << std::endl;
        return false;
    }
    return loadMapFromData(data, filename);
}

void BSP_L::releaseSectorGPU(BSPSector& s) {
    GLExtFunctions& ext = GetGLExt();
    if (ext.hasVBO && ext.DeleteBuffers) {
        if (s.vbo) { ext.DeleteBuffers(1, &s.vbo); s.vbo = 0; }
        if (s.ibo) { ext.DeleteBuffers(1, &s.ibo); s.ibo = 0; }
    }
    s.resident = !chunkStreamingEnabled;
}

void BSP_L::uploadSectorGPU(BSPSector& s) {
    if (s.cpuIndices.empty() || s.cpuVertices.empty()) return;
    GLExtFunctions& ext = GetGLExt();
    if (!ext.hasVBO || !ext.GenBuffers || !ext.BindBuffer || !ext.BufferData) return;

    if (!s.vbo) ext.GenBuffers(1, &s.vbo);
    if (!s.ibo) ext.GenBuffers(1, &s.ibo);
    if (!s.vbo || !s.ibo) return;

    ext.BindBuffer(GL_ARRAY_BUFFER, s.vbo);
    ext.BufferData(GL_ARRAY_BUFFER,
                   static_cast<GLsizeiptr_EXT>(s.cpuVertices.size() * sizeof(BSPVertexGPU)),
                   s.cpuVertices.data(), GL_STATIC_DRAW);
    ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, s.ibo);
    ext.BufferData(GL_ELEMENT_ARRAY_BUFFER,
                   static_cast<GLsizeiptr_EXT>(s.cpuIndices.size() * sizeof(uint32_t)),
                   s.cpuIndices.data(), GL_STATIC_DRAW);
    ext.BindBuffer(GL_ARRAY_BUFFER, 0);
    ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    s.resident = true;
}

void BSP_L::releaseRenderResources() {
    for (auto& s : sectors) {
        releaseSectorGPU(s);
    }
    sectors.clear();
    collisionBVH.clear();
    chunkStreamingEnabled = false;
    hasVisibilityState = false;
    loadedFromCache = false;
    modelLightmapVolPixels.clear();
    modelLightmapVolW = modelLightmapVolH = modelLightmapVolD = 0;

    if (!faceLightmapTextures.empty()) {
        std::vector<unsigned int> ids;
        for (unsigned int id : faceLightmapTextures) if (id) ids.push_back(id);
        if (!ids.empty()) glDeleteTextures(static_cast<GLsizei>(ids.size()), ids.data());
    }
    faceLightmapTextures.clear();
    if (modelLightmapVolumeTexture) {
        glDeleteTextures(1, &modelLightmapVolumeTexture);
        modelLightmapVolumeTexture = 0;
    }
    modelLightmapVolumeMin = {0, 0, 0};
    modelLightmapVolumeMax = {1, 1, 1};
}

bool BSP_L::loadMapFromData(const std::vector<char>& data, const std::string& sourceName) {
    releaseRenderResources();
    planes.clear();
    vertices.clear(); edges.clear(); surfedges.clear(); faces.clear(); texinfos.clear();
    texdatas.clear(); dispinfos.clear(); dispverts.clear(); lightingData.clear();
    faceLightmapTextures.clear(); faceBloomEligible.clear(); texDataStringData.clear();
    texDataStringTable.clear(); models.clear(); pakfileData.clear(); entityData.clear();
    staticPropData.clear(); staticPropVersion = 0; changelevelTriggers.clear();
    faceRenderable.clear(); faceCollision.clear(); faceBounds.clear(); dispTriangles.clear();
    mapSkyboxName.clear();
    glTextures.clear();

    if (data.size() < sizeof(BSPHeader)) {
        std::cout << "[BSP] ERROR: File too small to contain BSP header: " << sourceName << std::endl;
        return false;
    }

    sourceMapKey = sanitizeKey(sourceName);
    mapContentHash = hashBytesFNV1a(data.data(), data.size());

    BSPHeader h{};
    std::memcpy(&h, data.data(), sizeof(h));
    if (h.magic != 0x50534256) {
        std::cout << "[BSP] ERROR: Invalid BSP magic in " << sourceName << std::endl;
        return false;
    }

    const size_t fileSize = data.size();
    bool ok = true;
    readLumpSafe(data, h.lumps[LUMP_PLANES], planes, fileSize, "Planes");
    ok &= readLumpSafe(data, h.lumps[LUMP_VERTICES], vertices, fileSize, "Vertices");
    ok &= readLumpSafe(data, h.lumps[LUMP_EDGES], edges, fileSize, "Edges");
    ok &= readLumpSafe(data, h.lumps[LUMP_SURFEDGES], surfedges, fileSize, "Surfedges");
    ok &= readLumpSafe(data, h.lumps[LUMP_TEXINFO], texinfos, fileSize, "TexInfo");
    ok &= readLumpSafe(data, h.lumps[LUMP_TEXDATA], texdatas, fileSize, "TexData");
    ok &= readLumpSafe(data, h.lumps[LUMP_LIGHTING], lightingData, fileSize, "Lighting");
    std::vector<ColorRGBExp32> lightingHDR;
    readLumpSafe(data, h.lumps[LUMP_LIGHTING_HDR], lightingHDR, fileSize, "Lighting HDR");
    ok &= readLumpSafe(data, h.lumps[LUMP_MODELS], models, fileSize, "Models");
    ok &= readLumpSafe(data, h.lumps[LUMP_DISPINFO], dispinfos, fileSize, "DispInfo");
    ok &= readLumpSafe(data, h.lumps[LUMP_DISPVERTS], dispverts, fileSize, "DispVerts");
    ok &= readLumpSafe(data, h.lumps[LUMP_TEXDATA_STRING_DATA], texDataStringData, fileSize, "TexDataStringData");
    ok &= readLumpSafe(data, h.lumps[LUMP_TEXDATA_STRING_TABLE], texDataStringTable, fileSize, "TexDataStringTable");
    if (!ok) {
        std::cout << "[BSP] ERROR: Critical lump read failure, cannot continue." << std::endl;
        return false;
    }

    readLumpSafe(data, h.lumps[LUMP_FACES], faces, fileSize, "Faces");
    std::vector<BSPFace> facesHDR;
    readLumpSafe(data, h.lumps[LUMP_FACES_HDR], facesHDR, fileSize, "Faces HDR");
    if (faces.empty() && !facesHDR.empty()) faces = facesHDR;
    if (!lightingHDR.empty()) {
        lightingData.swap(lightingHDR);
        if (facesHDR.size() == faces.size()) faces = facesHDR;
    }

    {
        const auto& pak = h.lumps[LUMP_PAKFILE];
        const size_t off = static_cast<size_t>(pak.offset);
        const size_t len = static_cast<size_t>(pak.length);
        if (len > 0 && off > 0 && off <= fileSize && len <= fileSize - off) {
            pakfileData.assign(data.data() + off, data.data() + off + len);
        }
    }

    {
        const auto& ent = h.lumps[LUMP_ENTITIES];
        const size_t off = static_cast<size_t>(ent.offset);
        const size_t len = static_cast<size_t>(ent.length);
        if (len > 0 && off > 0 && off <= fileSize && len <= fileSize - off && len < 100ull * 1024ull * 1024ull) {
            entityData.assign(data.data() + off, data.data() + off + len);
        }
    }

    {
        const int LUMP_GAME_LUMP = 35;
        const auto& gl = h.lumps[LUMP_GAME_LUMP];
        const size_t glOff = static_cast<size_t>(gl.offset);
        const size_t glLen = static_cast<size_t>(gl.length);
        if (glLen > 4 && glOff > 0 && glOff <= fileSize && glLen <= fileSize - glOff) {
            const size_t base = glOff;
            const char* ptr = data.data() + base;
            auto readI32 = [&](size_t rel, int32_t& out) -> bool {
                if (rel + 4 > glLen) return false;
                std::memcpy(&out, ptr + rel, 4);
                return true;
            };
            auto readU16 = [&](size_t rel, uint16_t& out) -> bool {
                if (rel + 2 > glLen) return false;
                std::memcpy(&out, ptr + rel, 2);
                return true;
            };
            int32_t count = 0;
            if (readI32(0, count) && count > 0 && count < 64 && 4ull + static_cast<size_t>(count) * 16ull <= glLen) {
                size_t cursor = 4;
                for (int i = 0; i < count; ++i) {
                    int32_t glId = 0, glFileOfs = 0, glFileLen = 0;
                    uint16_t glFlags = 0, glVersion = 0;
                    if (!readI32(cursor, glId) || !readU16(cursor + 4, glFlags) ||
                        !readU16(cursor + 6, glVersion) || !readI32(cursor + 8, glFileOfs) ||
                        !readI32(cursor + 12, glFileLen)) break;
                    cursor += 16;
                    if (glId == 0x70727073 && glFileLen > 0 && glFileOfs > 0) {
                        const size_t sOff = static_cast<size_t>(glFileOfs);
                        const size_t sLen = static_cast<size_t>(glFileLen);
                        if (sOff <= fileSize && sLen <= fileSize - sOff) {
                            staticPropVersion = glVersion;
                            staticPropData.assign(data.data() + sOff, data.data() + sOff + sLen);
                        }
                        break;
                    }
                }
            }
        }
    }

    for (auto& p : planes) { float ty = p.normal.y; p.normal.y = p.normal.z; p.normal.z = -ty; }
    for (auto& v : vertices) { float ty = v.position.y; v.position.y = v.position.z; v.position.z = -ty; }
    for (auto& d : dispinfos) { float ty = d.startPosition.y; d.startPosition.y = d.startPosition.z; d.startPosition.z = -ty; }
    for (auto& dv : dispverts) { float ty = dv.vec.y; dv.vec.y = dv.vec.z; dv.vec.z = -ty; }

    faceRenderable.assign(faces.size(), true);
    faceCollision.assign(faces.size(), true);
    validateFaces();
    classifyFaces();
    parseEntities();
    precalculateBounds();
    return true;
}

std::string BSP_L::getTexDataName(int tData) const {
    if (tData < 0 || tData >= static_cast<int>(texdatas.size())) return "";
    const int stID = texdatas[tData].nameStringTableID;
    if (stID < 0 || stID >= static_cast<int>(texDataStringTable.size())) return "";
    const int stringOffset = texDataStringTable[stID];
    if (stringOffset < 0 || stringOffset >= static_cast<int>(texDataStringData.size())) return "";
    std::string texName;
    for (int i = stringOffset; i < static_cast<int>(texDataStringData.size()); ++i) {
        if (texDataStringData[i] == '\0') break;
        texName += texDataStringData[i];
        if (texName.length() > 256) break;
    }
    return texName;
}

Vec3 BSP_L::getFaceOutwardNormal(size_t fIdx) const {
    const auto& f = faces[fIdx];
    if (f.planenum < planes.size()) {
        Vec3 pn = planes[f.planenum].normal;
        if (f.side != 0) pn = pn * -1.0f;
        const float len = pn.length();
        if (len > 1e-5f) return pn * (1.0f / len);
    }
    if (f.numedges >= 3) {
        const int a = surfedges[f.firstedge], b = surfedges[f.firstedge + 1], c = surfedges[f.firstedge + 2];
        const Vec3 v0 = vertices[edges[std::abs(a)].v[a < 0 ? 1 : 0]].position;
        const Vec3 v1 = vertices[edges[std::abs(b)].v[b < 0 ? 1 : 0]].position;
        const Vec3 v2 = vertices[edges[std::abs(c)].v[c < 0 ? 1 : 0]].position;
        return (v1 - v0).cross(v2 - v0).normalize();
    }
    return {0.0f, 1.0f, 0.0f};
}

void BSP_L::validateFaces() {
    for (size_t fi = 0; fi < faces.size(); ++fi) {
        const auto& f = faces[fi];
        if (f.texinfo < 0 || f.texinfo >= static_cast<int>(texinfos.size()) ||
            f.numedges < 3 || f.numedges > 512 ||
            f.firstedge < 0 || f.firstedge + f.numedges > static_cast<int>(surfedges.size())) {
            faceRenderable[fi] = false;
            faceCollision[fi] = false;
            continue;
        }

        bool valid = true;
        for (int j = 0; j < f.numedges && valid; ++j) {
            int seIdx = f.firstedge + j;
            int se = surfedges[seIdx];
            int eIdx = std::abs(se);
            if (eIdx < 0 || eIdx >= static_cast<int>(edges.size())) { valid = false; break; }
            int vIdx = edges[eIdx].v[se < 0 ? 1 : 0];
            if (vIdx < 0 || vIdx >= static_cast<int>(vertices.size())) { valid = false; break; }
        }
        if (!valid) {
            faceRenderable[fi] = false;
            faceCollision[fi] = false;
        }
    }
}

void BSP_L::classifyFaces() {
    for (size_t f = 0; f < faces.size(); ++f) {
        if (!faceRenderable[f] && !faceCollision[f]) continue;
        const auto& ti = texinfos[faces[f].texinfo];
        std::string texName = getTexDataName(ti.texdata);
        std::string low = texName;
        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        const bool surfaceSkip = (ti.flags & (0x0200 | 0x0100)) != 0;
        if (isToolNonRenderableName(low) || surfaceSkip) {
            faceRenderable[f] = false;
        }
        if (isNonSolidToolName(low) || (ti.flags & (0x0200 | 0x0100)) != 0) {
            faceCollision[f] = false;
        }
    }
}

void BSP_L::precalculateBounds() {
    faceBounds.resize(faces.size());
    for (size_t fIdx = 0; fIdx < faces.size(); ++fIdx) {
        if (!faceRenderable[fIdx] && !faceCollision[fIdx] && faces[fIdx].dispinfo < 0) {
            faceBounds[fIdx] = { 0, 0, 0, 0, 0, 0 };
            continue;
        }

        const auto& f = faces[fIdx];
        if (f.numedges < 3 || f.firstedge < 0 || f.firstedge + f.numedges > static_cast<int>(surfedges.size())) {
            faceBounds[fIdx] = { 0, 0, 0, 0, 0, 0 };
            continue;
        }
        float minX = 1e9f, minY = 1e9f, minZ = 1e9f;
        float maxX = -1e9f, maxY = -1e9f, maxZ = -1e9f;

        for (int i = 0; i < f.numedges; ++i) {
            int seIdx = f.firstedge + i;
            int se = surfedges[seIdx];
            int eIdx = std::abs(se);
            int vIdx = edges[eIdx].v[se < 0 ? 1 : 0];
            const Vec3& v = vertices[vIdx].position;

            if (v.x < minX) minX = v.x;
            if (v.y < minY) minY = v.y;
            if (v.z < minZ) minZ = v.z;
            if (v.x > maxX) maxX = v.x;
            if (v.y > maxY) maxY = v.y;
            if (v.z > maxZ) maxZ = v.z;
        }
        faceBounds[fIdx] = { minX, minY, minZ, maxX, maxY, maxZ };
    }
}

std::string BSP_L::extractEntityValue(const std::string& block, const std::string& key) {
    std::string search = "\"" + key + "\"";
    size_t pos = block.find(search);
    if (pos == std::string::npos) return "";

    size_t valStart = block.find('\"', pos + search.length());
    if (valStart == std::string::npos) return "";
    valStart++;

    size_t valEnd = block.find('\"', valStart);
    if (valEnd == std::string::npos) return "";

    return block.substr(valStart, valEnd - valStart);
}

void BSP_L::parseEntities() {
    changelevelTriggers.clear();
    size_t pos = 0;
    while ((pos = entityData.find('{', pos)) != std::string::npos) {
        size_t endPos = entityData.find('}', pos);
        if (endPos == std::string::npos) break;

        std::string block = entityData.substr(pos, endPos - pos);
        std::string classname = extractEntityValue(block, "classname");

        if (classname == "worldspawn") {
            mapSkyboxName = extractEntityValue(block, "skyname");
        }
        else if (classname == "trigger_changelevel") {
            std::string mapName = extractEntityValue(block, "map");
            std::string modelStr = extractEntityValue(block, "model");
            std::string landmarkStr = extractEntityValue(block, "landmark");

            if (!mapName.empty() && !modelStr.empty() && modelStr[0] == '*') {
                int modelIdx = parseSafeInt(modelStr.substr(1), -1);
                if (modelIdx >= 0 && modelIdx < static_cast<int>(models.size())) {
                    MapTrigger trig;
                    trig.targetMap = mapName;
                    trig.landmark = landmarkStr;

                    trig.bounds.minX = models[modelIdx].mins.x;
                    trig.bounds.maxX = models[modelIdx].maxs.x;
                    trig.bounds.minY = models[modelIdx].mins.z;
                    trig.bounds.maxY = models[modelIdx].maxs.z;
                    trig.bounds.minZ = -models[modelIdx].maxs.y;
                    trig.bounds.maxZ = -models[modelIdx].mins.y;

                    changelevelTriggers.push_back(trig);
                }
            }
        }
        pos = endPos + 1;
    }
}

TriggerResult BSP_L::checkTriggers(const Vec3& pos, float radius, float height) {
    float pMinX = pos.x - radius, pMaxX = pos.x + radius;
    float pMinY = pos.y, pMaxY = pos.y + height;
    float pMinZ = pos.z - radius, pMaxZ = pos.z + radius;

    for (const auto& trig : changelevelTriggers) {
        if (pMinX <= trig.bounds.maxX && pMaxX >= trig.bounds.minX &&
            pMinY <= trig.bounds.maxY && pMaxY >= trig.bounds.minY &&
            pMinZ <= trig.bounds.maxZ && pMaxZ >= trig.bounds.minZ)
        {
            return { trig.targetMap, trig.landmark };
        }
    }
    return { "", "" };
}

bool BSP_L::findLandmark(const std::string& name, Vec3& outPos) {
    if (name.empty()) return false;

    size_t pos = 0;
    while ((pos = entityData.find('{', pos)) != std::string::npos) {
        size_t endPos = entityData.find('}', pos);
        if (endPos == std::string::npos) break;

        std::string block = entityData.substr(pos, endPos - pos);
        std::string classname = extractEntityValue(block, "classname");

        if (classname == "info_landmark" && extractEntityValue(block, "targetname") == name) {
            std::string originStr = extractEntityValue(block, "origin");
            if (!originStr.empty()) {
                std::istringstream ss(originStr);
                float x, y, z;
                if (ss >> x >> y >> z) {
                    outPos = { x, z, -y };
                    return true;
                }
            }
        }
        pos = endPos + 1;
    }
    return false;
}

void BSP_L::buildCollisionBVH() {
    std::vector<BVHTriangle_L> tris;
    tris.reserve(faces.size() * 2 + dispTriangles.size());
    for (size_t fIdx = 0; fIdx < faces.size(); ++fIdx) {
        if (!faceCollision[fIdx]) continue;
        const auto& f = faces[fIdx];
        if (f.dispinfo >= 0) continue;
        if (f.numedges < 3 || f.texinfo < 0 || static_cast<size_t>(f.texinfo) >= texinfos.size()) continue;
        const int tData = texinfos[f.texinfo].texdata;
        const Vec3 outN = getFaceOutwardNormal(fIdx);

        const int se0 = surfedges[f.firstedge];
        const Vec3 v0 = vertices[edges[std::abs(se0)].v[se0 < 0 ? 1 : 0]].position;
        for (int i = 1; i < f.numedges - 1; ++i) {
            const int se1 = surfedges[f.firstedge + i];
            const int se2 = surfedges[f.firstedge + i + 1];
            const Vec3 v1 = vertices[edges[std::abs(se1)].v[se1 < 0 ? 1 : 0]].position;
            const Vec3 v2 = vertices[edges[std::abs(se2)].v[se2 < 0 ? 1 : 0]].position;
            if ((v1 - v0).cross(v2 - v0).dot(outN) >= 0.0f) {
                tris.push_back({v0, v1, v2, tData});
            } else {
                tris.push_back({v0, v2, v1, tData});
            }
        }
    }
    for (const auto& tri : dispTriangles) {
        tris.push_back({tri.v[0], tri.v[1], tri.v[2], tri.texID});
    }
    collisionBVH.build(std::move(tris));
}

void BSP_L::buildSectors() {
    sectors.clear();
    worldMinBounds = {1e9f, 1e9f, 1e9f};
    worldMaxBounds = {-1e9f, -1e9f, -1e9f};
    bool hasRenderGeo = false;

    for (size_t fIdx = 0; fIdx < faces.size(); ++fIdx) {
        if (!faceRenderable[fIdx]) continue;
        const auto& b = faceBounds[fIdx];
        if (b.maxX < b.minX) continue;
        worldMinBounds.x = std::min(worldMinBounds.x, b.minX);
        worldMinBounds.y = std::min(worldMinBounds.y, b.minY);
        worldMinBounds.z = std::min(worldMinBounds.z, b.minZ);
        worldMaxBounds.x = std::max(worldMaxBounds.x, b.maxX);
        worldMaxBounds.y = std::max(worldMaxBounds.y, b.maxY);
        worldMaxBounds.z = std::max(worldMaxBounds.z, b.maxZ);
        hasRenderGeo = true;
    }
    for (const auto& tri : dispTriangles) {
        for (int k = 0; k < 3; ++k) {
            worldMinBounds.x = std::min(worldMinBounds.x, tri.v[k].x);
            worldMinBounds.y = std::min(worldMinBounds.y, tri.v[k].y);
            worldMinBounds.z = std::min(worldMinBounds.z, tri.v[k].z);
            worldMaxBounds.x = std::max(worldMaxBounds.x, tri.v[k].x);
            worldMaxBounds.y = std::max(worldMaxBounds.y, tri.v[k].y);
            worldMaxBounds.z = std::max(worldMaxBounds.z, tri.v[k].z);
            hasRenderGeo = true;
        }
    }
    if (!hasRenderGeo) return;

    const float spanX = std::max(1.0f, worldMaxBounds.x - worldMinBounds.x);
    const float spanY = std::max(1.0f, worldMaxBounds.y - worldMinBounds.y);
    const float spanZ = std::max(1.0f, worldMaxBounds.z - worldMinBounds.z);
    worldExtent = std::max(spanX, spanZ);
    chunkStreamingEnabled = (worldExtent > 65536.0f);
    chunkSize = 2048.0f;

    const float maxAnySpan = std::max({spanX, spanY, spanZ});
    const float sectorSize = std::clamp(maxAnySpan / 12.0f, 512.0f, 1536.0f);

    struct TriEntry {
        BSPVertexGPU v[3];
        int texData;
        int faceIndex;
        bool isDisp;
        bool alphaTest;
        bool transparent;
        bool nocull;
    };

    std::unordered_map<uint64_t, size_t> cellToSector;
    std::vector<std::vector<TriEntry>> sectorTris;

    auto getOrCreateSector = [&](const Vec3& c) -> size_t {
        const int sx = static_cast<int>(std::floor((c.x - worldMinBounds.x) / sectorSize));
        const int sy = static_cast<int>(std::floor((c.y - worldMinBounds.y) / sectorSize));
        const int sz = static_cast<int>(std::floor((c.z - worldMinBounds.z) / sectorSize));
        const uint64_t key = (static_cast<uint64_t>(sx & 0xFFFFF)) |
                             (static_cast<uint64_t>(sy & 0xFFFFF) << 20) |
                             (static_cast<uint64_t>(sz & 0xFFFFF) << 40);
        auto it = cellToSector.find(key);
        if (it != cellToSector.end()) return it->second;
        const size_t idx = sectors.size();
        BSPSector sec;
        sec.minBounds = {1e9f, 1e9f, 1e9f};
        sec.maxBounds = {-1e9f, -1e9f, -1e9f};
        sec.chunkX = static_cast<int>(std::floor((c.x - worldMinBounds.x) / chunkSize));
        sec.chunkZ = static_cast<int>(std::floor((c.z - worldMinBounds.z) / chunkSize));
        sec.resident = !chunkStreamingEnabled;
        sec.visible = true;
        sectors.push_back(std::move(sec));
        sectorTris.emplace_back();
        cellToSector[key] = idx;
        return idx;
    };

    for (size_t fIdx = 0; fIdx < faces.size(); ++fIdx) {
        if (!faceRenderable[fIdx]) continue;
        const auto& f = faces[fIdx];
        if (f.numedges < 3 || f.texinfo < 0 || static_cast<size_t>(f.texinfo) >= texinfos.size()) continue;
        const auto& ti = texinfos[f.texinfo];
        const int tData = ti.texdata;
        unsigned int tex = 0;
        if (tData >= 0) {
            auto tit = glTextures.find(tData);
            if (tit != glTextures.end()) tex = tit->second;
        }
        const bool isTrans = textureSystem && textureSystem->materialUsesTransparency(tex);
        const bool isAlpha = textureSystem && textureSystem->materialUsesAlphaTest(tex);
        const bool isNoCull = textureSystem && textureSystem->materialUsesNoCull(tex);
        const Vec3 outN = getFaceOutwardNormal(fIdx);

        auto buildVert = [&](int vIdx) -> BSPVertexGPU {
            const Vec3& p = vertices[vIdx].position;
            float u = p.x * ti.textureVecs[0][0] + (-p.z) * ti.textureVecs[0][1] + p.y * ti.textureVecs[0][2] + ti.textureVecs[0][3];
            float vt = p.x * ti.textureVecs[1][0] + (-p.z) * ti.textureVecs[1][1] + p.y * ti.textureVecs[1][2] + ti.textureVecs[1][3];
            if (tData >= 0 && tData < static_cast<int>(texdatas.size())) {
                const float tw = static_cast<float>(texdatas[tData].width);
                const float th = static_cast<float>(texdatas[tData].height);
                if (tw > 0.0f && th > 0.0f) { u /= tw; vt /= th; }
            }
            float ox = p.x, oy = -p.z, oz = p.y;
            float lu = ox * ti.lightmapVecs[0][0] + oy * ti.lightmapVecs[0][1] + oz * ti.lightmapVecs[0][2] + ti.lightmapVecs[0][3];
            float lv = ox * ti.lightmapVecs[1][0] + oy * ti.lightmapVecs[1][1] + oz * ti.lightmapVecs[1][2] + ti.lightmapVecs[1][3];
            lu = (lu - f.LightmapTextureMinsInLuxels[0]) + 0.5f;
            lv = (lv - f.LightmapTextureMinsInLuxels[1]) + 0.5f;
            lu /= (f.LightmapTextureSizeInLuxels[0] + 1);
            lv /= (f.LightmapTextureSizeInLuxels[1] + 1);
            return {p.x, p.y, p.z, outN.x, outN.y, outN.z, u, vt, lu, lv};
        };

        const int se0 = surfedges[f.firstedge];
        const int vi0 = edges[std::abs(se0)].v[se0 < 0 ? 1 : 0];
        const BSPVertexGPU gv0 = buildVert(vi0);

        for (int i = 1; i < f.numedges - 1; ++i) {
            const int se1 = surfedges[f.firstedge + i];
            const int se2 = surfedges[f.firstedge + i + 1];
            const int vi1 = edges[std::abs(se1)].v[se1 < 0 ? 1 : 0];
            const int vi2 = edges[std::abs(se2)].v[se2 < 0 ? 1 : 0];
            BSPVertexGPU gv1 = buildVert(vi1);
            BSPVertexGPU gv2 = buildVert(vi2);

            const Vec3 p0{gv0.px, gv0.py, gv0.pz};
            const Vec3 p1{gv1.px, gv1.py, gv1.pz};
            const Vec3 p2{gv2.px, gv2.py, gv2.pz};
            if ((p1 - p0).cross(p2 - p0).dot(outN) < 0.0f) {
                std::swap(gv1, gv2);
            }

            const Vec3 centroid = (p0 + p1 + p2) * (1.0f / 3.0f);
            const size_t sIdx = getOrCreateSector(centroid);
            BSPSector& sec = sectors[sIdx];
            for (const Vec3& vp : {p0, p1, p2}) {
                sec.minBounds.x = std::min(sec.minBounds.x, vp.x);
                sec.minBounds.y = std::min(sec.minBounds.y, vp.y);
                sec.minBounds.z = std::min(sec.minBounds.z, vp.z);
                sec.maxBounds.x = std::max(sec.maxBounds.x, vp.x);
                sec.maxBounds.y = std::max(sec.maxBounds.y, vp.y);
                sec.maxBounds.z = std::max(sec.maxBounds.z, vp.z);
            }
            if (sec.faceIndices.empty() || sec.faceIndices.back() != static_cast<int>(fIdx)) {
                sec.faceIndices.push_back(static_cast<int>(fIdx));
            }
            sectorTris[sIdx].push_back({{gv0, gv1, gv2}, tData, static_cast<int>(fIdx), false, isAlpha, isTrans, isNoCull});
        }
    }

    for (size_t di = 0; di < dispTriangles.size(); ++di) {
        const auto& tri = dispTriangles[di];
        unsigned int tex = 0;
        if (tri.texID >= 0) {
            auto tit = glTextures.find(tri.texID);
            if (tit != glTextures.end()) tex = tit->second;
        }
        const bool isNoCull = textureSystem && textureSystem->materialUsesNoCull(tex);
        Vec3 n = (tri.v[1] - tri.v[0]).cross(tri.v[2] - tri.v[0]).normalize();
        BSPVertexGPU gv0{tri.v[0].x, tri.v[0].y, tri.v[0].z, n.x, n.y, n.z, tri.uv[0].x, tri.uv[0].y, tri.luv[0].x, tri.luv[0].y};
        BSPVertexGPU gv1{tri.v[1].x, tri.v[1].y, tri.v[1].z, n.x, n.y, n.z, tri.uv[1].x, tri.uv[1].y, tri.luv[1].x, tri.luv[1].y};
        BSPVertexGPU gv2{tri.v[2].x, tri.v[2].y, tri.v[2].z, n.x, n.y, n.z, tri.uv[2].x, tri.uv[2].y, tri.luv[2].x, tri.luv[2].y};
        const Vec3 centroid = (tri.v[0] + tri.v[1] + tri.v[2]) * (1.0f / 3.0f);
        const size_t sIdx = getOrCreateSector(centroid);
        BSPSector& sec = sectors[sIdx];
        for (int k = 0; k < 3; ++k) {
            sec.minBounds.x = std::min(sec.minBounds.x, tri.v[k].x);
            sec.minBounds.y = std::min(sec.minBounds.y, tri.v[k].y);
            sec.minBounds.z = std::min(sec.minBounds.z, tri.v[k].z);
            sec.maxBounds.x = std::max(sec.maxBounds.x, tri.v[k].x);
            sec.maxBounds.y = std::max(sec.maxBounds.y, tri.v[k].y);
            sec.maxBounds.z = std::max(sec.maxBounds.z, tri.v[k].z);
        }
        sec.dispIndices.push_back(static_cast<int>(di));
        sectorTris[sIdx].push_back({{gv0, gv1, gv2}, tri.texID, tri.faceIndex, true, false, false, isNoCull});
    }

    for (size_t sIdx = 0; sIdx < sectors.size(); ++sIdx) {
        BSPSector& sec = sectors[sIdx];
        std::vector<TriEntry>& tris = sectorTris[sIdx];

        std::vector<TriEntry> opTris, trTris;
        for (const auto& t : tris) {
            if (t.transparent) trTris.push_back(t);
            else opTris.push_back(t);
        }

        std::sort(opTris.begin(), opTris.end(), [](const TriEntry& a, const TriEntry& b) {
            if (a.alphaTest != b.alphaTest) return a.alphaTest < b.alphaTest;
            if (a.nocull != b.nocull) return a.nocull < b.nocull;
            if (a.isDisp != b.isDisp) return a.isDisp < b.isDisp;
            return a.texData < b.texData;
        });

        auto appendTriVerts = [&](const TriEntry& t) {
            const uint32_t base = static_cast<uint32_t>(sec.cpuVertices.size());
            sec.cpuVertices.push_back(t.v[0]);
            sec.cpuVertices.push_back(t.v[1]);
            sec.cpuVertices.push_back(t.v[2]);
            sec.cpuIndices.push_back(base);
            sec.cpuIndices.push_back(base + 1);
            sec.cpuIndices.push_back(base + 2);
        };

        if (!opTris.empty()) {
            size_t bStart = 0;
            while (bStart < opTris.size()) {
                size_t bEnd = bStart + 1;
                while (bEnd < opTris.size() &&
                       opTris[bEnd].texData == opTris[bStart].texData &&
                       opTris[bEnd].alphaTest == opTris[bStart].alphaTest &&
                       opTris[bEnd].isDisp == opTris[bStart].isDisp &&
                       opTris[bEnd].nocull == opTris[bStart].nocull) {
                    ++bEnd;
                }
                BSPSectorBatch batch;
                batch.texDataIndex = opTris[bStart].texData;
                batch.alphaTest = opTris[bStart].alphaTest;
                batch.nocull = opTris[bStart].nocull;
                batch.isDisp = opTris[bStart].isDisp;
                batch.transparent = false;
                batch.indexOffset = static_cast<uint32_t>(sec.cpuIndices.size());
                for (size_t k = bStart; k < bEnd; ++k) appendTriVerts(opTris[k]);
                batch.indexCount = static_cast<uint32_t>(sec.cpuIndices.size()) - batch.indexOffset;
                sec.opaqueBatches.push_back(batch);
                bStart = bEnd;
            }
        }

        if (!opTris.empty()) {
            std::vector<TriEntry> lmTris = opTris;
            std::sort(lmTris.begin(), lmTris.end(), [](const TriEntry& a, const TriEntry& b) {
                if (a.faceIndex != b.faceIndex) return a.faceIndex < b.faceIndex;
                if (a.alphaTest != b.alphaTest) return a.alphaTest < b.alphaTest;
                return a.texData < b.texData;
            });
            size_t bStart = 0;
            while (bStart < lmTris.size()) {
                size_t bEnd = bStart + 1;
                while (bEnd < lmTris.size() &&
                       lmTris[bEnd].faceIndex == lmTris[bStart].faceIndex &&
                       (!lmTris[bStart].alphaTest || lmTris[bEnd].texData == lmTris[bStart].texData)) {
                    ++bEnd;
                }
                if (lmTris[bStart].faceIndex >= 0) {
                    BSPSectorBatch batch;
                    batch.faceIndex = lmTris[bStart].faceIndex;
                    batch.texDataIndex = lmTris[bStart].texData;
                    batch.alphaTest = lmTris[bStart].alphaTest;
                    batch.nocull = lmTris[bStart].nocull;
                    batch.isDisp = lmTris[bStart].isDisp;
                    batch.indexOffset = static_cast<uint32_t>(sec.cpuIndices.size());
                    for (size_t k = bStart; k < bEnd; ++k) appendTriVerts(lmTris[k]);
                    batch.indexCount = static_cast<uint32_t>(sec.cpuIndices.size()) - batch.indexOffset;
                    sec.lightmapBatches.push_back(batch);
                }
                bStart = bEnd;
            }
        }

        if (!trTris.empty()) {
            std::sort(trTris.begin(), trTris.end(), [](const TriEntry& a, const TriEntry& b) {
                if (a.texData != b.texData) return a.texData < b.texData;
                return a.faceIndex < b.faceIndex;
            });
            size_t bStart = 0;
            while (bStart < trTris.size()) {
                size_t bEnd = bStart + 1;
                while (bEnd < trTris.size() &&
                       trTris[bEnd].texData == trTris[bStart].texData &&
                       trTris[bEnd].faceIndex == trTris[bStart].faceIndex) {
                    ++bEnd;
                }
                BSPSectorBatch batch;
                batch.texDataIndex = trTris[bStart].texData;
                batch.faceIndex = trTris[bStart].faceIndex;
                batch.alphaTest = trTris[bStart].alphaTest;
                batch.nocull = trTris[bStart].nocull;
                batch.transparent = true;
                batch.indexOffset = static_cast<uint32_t>(sec.cpuIndices.size());
                for (size_t k = bStart; k < bEnd; ++k) appendTriVerts(trTris[k]);
                batch.indexCount = static_cast<uint32_t>(sec.cpuIndices.size()) - batch.indexOffset;
                sec.transparentBatches.push_back(batch);
                bStart = bEnd;
            }
        }
    }
}

void BSP_L::bindSectorBatchTextures() {
    for (auto& sec : sectors) {
        auto resolveTex = [&](int td) -> unsigned int {
            if (td < 0) return 0u;
            auto it = glTextures.find(td);
            return it == glTextures.end() ? 0u : it->second;
        };
        auto resolveLM = [&](int fi) -> unsigned int {
            if (fi < 0 || static_cast<size_t>(fi) >= faceLightmapTextures.size()) return 0u;
            return faceLightmapTextures[static_cast<size_t>(fi)];
        };
        for (auto& b : sec.opaqueBatches) {
            b.texture = resolveTex(b.texDataIndex);
            b.alphaTest = textureSystem && textureSystem->materialUsesAlphaTest(b.texture);
            b.nocull = b.isDisp || (textureSystem && textureSystem->materialUsesNoCull(b.texture));
        }
        for (auto& b : sec.lightmapBatches) {
            b.texture = resolveTex(b.texDataIndex);
            b.lightmap = resolveLM(b.faceIndex);
            b.alphaTest = textureSystem && textureSystem->materialUsesAlphaTest(b.texture);
            b.nocull = b.isDisp || (textureSystem && textureSystem->materialUsesNoCull(b.texture));
        }
        for (auto& b : sec.transparentBatches) {
            b.texture = resolveTex(b.texDataIndex);
            b.lightmap = resolveLM(b.faceIndex);
            b.alphaTest = textureSystem && textureSystem->materialUsesAlphaTest(b.texture);
            b.nocull = textureSystem && textureSystem->materialUsesNoCull(b.texture);
        }
    }
}

void BSP_L::updateStreamingChunks(const Vec3& cameraPos, bool forceAll) {
    if (!chunkStreamingEnabled || forceAll) {
        for (auto& sec : sectors) {
            if (!sec.vbo || !sec.ibo) uploadSectorGPU(sec);
            else sec.resident = true;
        }
        return;
    }

    const int cx = static_cast<int>(std::floor((cameraPos.x - worldMinBounds.x) / chunkSize));
    const int cz = static_cast<int>(std::floor((cameraPos.z - worldMinBounds.z) / chunkSize));
    activeChunkX = cx;
    activeChunkZ = cz;

    for (auto& sec : sectors) {
        const bool inWindow = (std::abs(sec.chunkX - cx) <= chunkRadius) && (std::abs(sec.chunkZ - cz) <= chunkRadius);
        if (inWindow) {
            if (!sec.vbo || !sec.ibo) uploadSectorGPU(sec);
            sec.resident = true;
        } else {
            if (sec.vbo || sec.ibo) releaseSectorGPU(sec);
            sec.resident = false;
        }
    }
}

std::string BSP_L::getSauceCachePath() const {
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%s_%016llx.saucecache",
                  sourceMapKey.c_str(),
                  static_cast<unsigned long long>(mapContentHash));
    return "mapcache/" + std::string(buf);
}

bool BSP_L::tryLoadSauceCache(NavGrid_L* navOut) {
    const std::filesystem::path p = FsCompat::fromUtf8(getSauceCachePath());
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;

    uint32_t magic = 0, version = 0;
    uint64_t hash = 0, navOffset = 0;
    if (!f.read(reinterpret_cast<char*>(&magic), 4) || magic != 0x53415532u) return false;
    if (!f.read(reinterpret_cast<char*>(&version), 4) || version != 6u) return false;
    if (!f.read(reinterpret_cast<char*>(&hash), 8) || hash != mapContentHash) return false;
    if (!f.read(reinterpret_cast<char*>(&navOffset), 8)) return false;

    if (!f.read(reinterpret_cast<char*>(&worldMinBounds), sizeof(Vec3)) ||
        !f.read(reinterpret_cast<char*>(&worldMaxBounds), sizeof(Vec3)) ||
        !f.read(reinterpret_cast<char*>(&worldExtent), sizeof(float))) return false;
    uint8_t streamFlag = 0;
    if (!f.read(reinterpret_cast<char*>(&streamFlag), 1)) return false;
    chunkStreamingEnabled = (streamFlag != 0);
    chunkSize = 2048.0f;

    uint32_t frCount = 0;
    if (!f.read(reinterpret_cast<char*>(&frCount), 4) || frCount != faces.size()) return false;
    std::vector<uint8_t> frBuf(frCount), fcBuf(frCount);
    if (frCount > 0) {
        if (!f.read(reinterpret_cast<char*>(frBuf.data()), frCount)) return false;
        if (!f.read(reinterpret_cast<char*>(fcBuf.data()), frCount)) return false;
        for (uint32_t i = 0; i < frCount; ++i) {
            faceRenderable[i] = frBuf[i] != 0;
            faceCollision[i] = fcBuf[i] != 0;
        }
    }

    uint32_t dispCount = 0;
    if (!f.read(reinterpret_cast<char*>(&dispCount), 4) || dispCount > 5000000u) return false;
    dispTriangles.resize(dispCount);
    if (dispCount > 0 && !f.read(reinterpret_cast<char*>(dispTriangles.data()), static_cast<std::streamsize>(dispCount) * sizeof(GeneratedDispTri))) {
        return false;
    }

    if (!collisionBVH.readFromStream(f)) return false;

    uint32_t secCount = 0;
    if (!f.read(reinterpret_cast<char*>(&secCount), 4) || secCount > 100000u) return false;
    sectors.resize(secCount);
    auto readBatches = [&](std::vector<BSPSectorBatch>& batches) -> bool {
        uint32_t bc = 0;
        if (!f.read(reinterpret_cast<char*>(&bc), 4) || bc > 100000u) return false;
        batches.resize(bc);
        for (uint32_t i = 0; i < bc; ++i) {
            BSPSectorBatch& b = batches[i];
            if (!f.read(reinterpret_cast<char*>(&b.texDataIndex), 4)) return false;
            if (!f.read(reinterpret_cast<char*>(&b.faceIndex), 4)) return false;
            uint8_t flags = 0;
            if (!f.read(reinterpret_cast<char*>(&flags), 1)) return false;
            b.alphaTest = (flags & 1) != 0;
            b.transparent = (flags & 2) != 0;
            b.nocull = (flags & 4) != 0;
            b.isDisp = (flags & 8) != 0;
            if (!f.read(reinterpret_cast<char*>(&b.indexOffset), 4)) return false;
            if (!f.read(reinterpret_cast<char*>(&b.indexCount), 4)) return false;
        }
        return true;
    };

    for (uint32_t sIdx = 0; sIdx < secCount; ++sIdx) {
        BSPSector& s = sectors[sIdx];
        if (!f.read(reinterpret_cast<char*>(&s.minBounds), sizeof(Vec3)) ||
            !f.read(reinterpret_cast<char*>(&s.maxBounds), sizeof(Vec3)) ||
            !f.read(reinterpret_cast<char*>(&s.chunkX), 4) ||
            !f.read(reinterpret_cast<char*>(&s.chunkZ), 4)) return false;
        uint32_t vc = 0, ic = 0, fc = 0;
        if (!f.read(reinterpret_cast<char*>(&vc), 4) || vc > 5000000u) return false;
        s.cpuVertices.resize(vc);
        if (vc > 0 && !f.read(reinterpret_cast<char*>(s.cpuVertices.data()), static_cast<std::streamsize>(vc) * sizeof(BSPVertexGPU))) return false;
        if (!f.read(reinterpret_cast<char*>(&ic), 4) || ic > 15000000u) return false;
        s.cpuIndices.resize(ic);
        if (ic > 0 && !f.read(reinterpret_cast<char*>(s.cpuIndices.data()), static_cast<std::streamsize>(ic) * 4)) return false;
        if (!f.read(reinterpret_cast<char*>(&fc), 4) || fc > 2000000u) return false;
        s.faceIndices.resize(fc);
        if (fc > 0 && !f.read(reinterpret_cast<char*>(s.faceIndices.data()), static_cast<std::streamsize>(fc) * 4)) return false;
        if (!readBatches(s.opaqueBatches)) return false;
        if (!readBatches(s.lightmapBatches)) return false;
        if (!readBatches(s.transparentBatches)) return false;
        s.resident = !chunkStreamingEnabled;
        s.visible = true;
    }

    if (!f.read(reinterpret_cast<char*>(&modelLightmapVolumeMin), sizeof(Vec3)) ||
        !f.read(reinterpret_cast<char*>(&modelLightmapVolumeMax), sizeof(Vec3)) ||
        !f.read(reinterpret_cast<char*>(&modelLightmapVolW), 4) ||
        !f.read(reinterpret_cast<char*>(&modelLightmapVolH), 4) ||
        !f.read(reinterpret_cast<char*>(&modelLightmapVolD), 4)) return false;

    uint32_t volBytes = 0;
    if (!f.read(reinterpret_cast<char*>(&volBytes), 4) || volBytes > 64u * 1024u * 1024u) return false;
    modelLightmapVolPixels.resize(volBytes);
    if (volBytes > 0 && !f.read(reinterpret_cast<char*>(modelLightmapVolPixels.data()), volBytes)) return false;

    if (navOut && navOffset > 0) {
        f.seekg(static_cast<std::streamoff>(navOffset), std::ios::beg);
        navOut->readFromStream(f);
    }

    return !sectors.empty();
}

bool BSP_L::tryLoadCachedNavGrid(NavGrid_L& navOut) const {
    const std::filesystem::path p = FsCompat::fromUtf8(getSauceCachePath());
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    uint32_t magic = 0, version = 0;
    uint64_t hash = 0, navOffset = 0;
    if (!f.read(reinterpret_cast<char*>(&magic), 4) || magic != 0x53415532u) return false;
    if (!f.read(reinterpret_cast<char*>(&version), 4) || version != 6u) return false;
    if (!f.read(reinterpret_cast<char*>(&hash), 8) || hash != mapContentHash) return false;
    if (!f.read(reinterpret_cast<char*>(&navOffset), 8) || navOffset == 0) return false;
    f.seekg(static_cast<std::streamoff>(navOffset), std::ios::beg);
    return navOut.readFromStream(f);
}

void BSP_L::saveFullSauceCache(const NavGrid_L* navIn) const {
    if (sectors.empty() || sourceMapKey.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(FsCompat::fromUtf8("mapcache"), ec);
    const std::filesystem::path p = FsCompat::fromUtf8(getSauceCachePath());
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return;

    const uint32_t magic = 0x53415532u;
    const uint32_t version = 6u;
    uint64_t navOffset = 0;
    f.write(reinterpret_cast<const char*>(&magic), 4);
    f.write(reinterpret_cast<const char*>(&version), 4);
    f.write(reinterpret_cast<const char*>(&mapContentHash), 8);
    const std::streampos navOffPos = f.tellp();
    f.write(reinterpret_cast<const char*>(&navOffset), 8);

    f.write(reinterpret_cast<const char*>(&worldMinBounds), sizeof(Vec3));
    f.write(reinterpret_cast<const char*>(&worldMaxBounds), sizeof(Vec3));
    f.write(reinterpret_cast<const char*>(&worldExtent), sizeof(float));
    const uint8_t streamFlag = chunkStreamingEnabled ? 1 : 0;
    f.write(reinterpret_cast<const char*>(&streamFlag), 1);

    const uint32_t frCount = static_cast<uint32_t>(faces.size());
    f.write(reinterpret_cast<const char*>(&frCount), 4);
    if (frCount > 0) {
        std::vector<uint8_t> frBuf(frCount), fcBuf(frCount);
        for (uint32_t i = 0; i < frCount; ++i) {
            frBuf[i] = (i < faceRenderable.size() && faceRenderable[i]) ? 1 : 0;
            fcBuf[i] = (i < faceCollision.size() && faceCollision[i]) ? 1 : 0;
        }
        f.write(reinterpret_cast<const char*>(frBuf.data()), frCount);
        f.write(reinterpret_cast<const char*>(fcBuf.data()), frCount);
    }

    const uint32_t dispCount = static_cast<uint32_t>(dispTriangles.size());
    f.write(reinterpret_cast<const char*>(&dispCount), 4);
    if (dispCount > 0) {
        f.write(reinterpret_cast<const char*>(dispTriangles.data()), static_cast<std::streamsize>(dispCount) * sizeof(GeneratedDispTri));
    }

    collisionBVH.writeToStream(f);

    auto writeBatches = [&](const std::vector<BSPSectorBatch>& batches) {
        const uint32_t bc = static_cast<uint32_t>(batches.size());
        f.write(reinterpret_cast<const char*>(&bc), 4);
        for (const auto& b : batches) {
            f.write(reinterpret_cast<const char*>(&b.texDataIndex), 4);
            f.write(reinterpret_cast<const char*>(&b.faceIndex), 4);
            uint8_t flags = (b.alphaTest ? 1 : 0) | (b.transparent ? 2 : 0) | (b.nocull ? 4 : 0) | (b.isDisp ? 8 : 0);
            f.write(reinterpret_cast<const char*>(&flags), 1);
            f.write(reinterpret_cast<const char*>(&b.indexOffset), 4);
            f.write(reinterpret_cast<const char*>(&b.indexCount), 4);
        }
    };

    const uint32_t secCount = static_cast<uint32_t>(sectors.size());
    f.write(reinterpret_cast<const char*>(&secCount), 4);
    for (const auto& s : sectors) {
        f.write(reinterpret_cast<const char*>(&s.minBounds), sizeof(Vec3));
        f.write(reinterpret_cast<const char*>(&s.maxBounds), sizeof(Vec3));
        f.write(reinterpret_cast<const char*>(&s.chunkX), 4);
        f.write(reinterpret_cast<const char*>(&s.chunkZ), 4);
        const uint32_t vc = static_cast<uint32_t>(s.cpuVertices.size());
        const uint32_t ic = static_cast<uint32_t>(s.cpuIndices.size());
        const uint32_t fc = static_cast<uint32_t>(s.faceIndices.size());
        f.write(reinterpret_cast<const char*>(&vc), 4);
        if (vc > 0) f.write(reinterpret_cast<const char*>(s.cpuVertices.data()), static_cast<std::streamsize>(vc) * sizeof(BSPVertexGPU));
        f.write(reinterpret_cast<const char*>(&ic), 4);
        if (ic > 0) f.write(reinterpret_cast<const char*>(s.cpuIndices.data()), static_cast<std::streamsize>(ic) * 4);
        f.write(reinterpret_cast<const char*>(&fc), 4);
        if (fc > 0) f.write(reinterpret_cast<const char*>(s.faceIndices.data()), static_cast<std::streamsize>(fc) * 4);
        writeBatches(s.opaqueBatches);
        writeBatches(s.lightmapBatches);
        writeBatches(s.transparentBatches);
    }

    f.write(reinterpret_cast<const char*>(&modelLightmapVolumeMin), sizeof(Vec3));
    f.write(reinterpret_cast<const char*>(&modelLightmapVolumeMax), sizeof(Vec3));
    f.write(reinterpret_cast<const char*>(&modelLightmapVolW), 4);
    f.write(reinterpret_cast<const char*>(&modelLightmapVolH), 4);
    f.write(reinterpret_cast<const char*>(&modelLightmapVolD), 4);
    const uint32_t volBytes = static_cast<uint32_t>(modelLightmapVolPixels.size());
    f.write(reinterpret_cast<const char*>(&volBytes), 4);
    if (volBytes > 0) f.write(reinterpret_cast<const char*>(modelLightmapVolPixels.data()), volBytes);

    if (navIn && navIn->built) {
        navOffset = static_cast<uint64_t>(f.tellp());
        navIn->writeToStream(f);
        f.seekp(navOffPos);
        f.write(reinterpret_cast<const char*>(&navOffset), 8);
    }
}

void BSP_L::uploadModelLightmapVolumeTexture() {
    if (modelLightmapVolW <= 0 || modelLightmapVolH <= 0 || modelLightmapVolD <= 0 || modelLightmapVolPixels.empty()) return;
    if (modelLightmapVolumeTexture) {
        glDeleteTextures(1, &modelLightmapVolumeTexture);
        modelLightmapVolumeTexture = 0;
    }
    using PFNGLTEXIMAGE3DPROC_BSP = void (BSP_GLAPIENTRY *)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
    static PFNGLTEXIMAGE3DPROC_BSP texImage3D = reinterpret_cast<PFNGLTEXIMAGE3DPROC_BSP>(glfwGetProcAddress("glTexImage3D"));
    if (!texImage3D) return;
    glGenTextures(1, &modelLightmapVolumeTexture);
    if (!modelLightmapVolumeTexture) return;
    constexpr GLenum texture3D = 0x806F;
    constexpr GLenum clampToEdge = 0x812F;
    constexpr GLint rgb8 = 0x8051;
    GLint previousActiveTexture = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActiveTexture);
    EnsureBSPMultitexture();
    if (glActiveTexture_BSP) glActiveTexture_BSP(GL_TEXTURE0);
    GLint previousTexture3DBinding = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_3D, &previousTexture3DBinding);
    glBindTexture(texture3D, modelLightmapVolumeTexture);
    glTexParameteri(texture3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(texture3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(texture3D, GL_TEXTURE_WRAP_S, clampToEdge);
    glTexParameteri(texture3D, GL_TEXTURE_WRAP_T, clampToEdge);
    glTexParameteri(texture3D, 0x8072, clampToEdge);
    GLint previousUnpackAlignment = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousUnpackAlignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    texImage3D(texture3D, 0, rgb8, modelLightmapVolW, modelLightmapVolH, modelLightmapVolD, 0, GL_RGB, GL_UNSIGNED_BYTE, modelLightmapVolPixels.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, previousUnpackAlignment);
    glBindTexture(texture3D, static_cast<GLuint>(std::max(0, previousTexture3DBinding)));
    if (glActiveTexture_BSP) glActiveTexture_BSP(static_cast<GLenum>(previousActiveTexture));
}

void BSP_L::setupTextures(Texture_L& texL) {
    textureSystem = &texL;
    texL.initPakFile(pakfileData);
    EnsureBSPMultitexture();

    const bool cacheLoaded = tryLoadSauceCache(nullptr);
    loadedFromCache = cacheLoaded;

    for (size_t f = 0; f < faces.size(); ++f) {
        if (!faceRenderable[f] && faces[f].dispinfo < 0) continue;

        const auto& face = faces[f];
        int tData = texinfos[face.texinfo].texdata;
        if (tData < 0 || tData >= static_cast<int>(texdatas.size())) continue;
        if (glTextures.count(tData)) continue;

        std::string texName = getTexDataName(tData);
        if (texName.empty()) continue;

        std::string low = texName;
        std::transform(low.begin(), low.end(), low.begin(), ::tolower);
        if (isToolNonRenderableName(low)) {
            faceRenderable[f] = false;
            continue;
        }

        glTextures[tData] = texL.getMaterial(texName);
    }

    if (!cacheLoaded) {
        buildDisplacements();
        buildLightmaps();
        buildModelLightmapVolume();
        buildCollisionBVH();
        buildSectors();
    } else {
        buildLightmaps();
        uploadModelLightmapVolumeTexture();
    }

    bindSectorBatchTextures();
    updateStreamingChunks(getPlayerSpawn(), !chunkStreamingEnabled);

    if (!cacheLoaded) {
        saveFullSauceCache(nullptr);
    }
}

void BSP_L::buildDisplacements() {
    dispTriangles.clear();
    if (dispinfos.empty()) return;

    for (size_t di = 0; di < dispinfos.size(); ++di) {
        const auto& d = dispinfos[di];
        if (d.mapFace >= faces.size() || d.power < 2 || d.power > 4) continue;
        if (!faceRenderable[d.mapFace]) continue;

        const BSPFace& f = faces[d.mapFace];
        faceRenderable[d.mapFace] = false;

        if (f.texinfo < 0 || f.texinfo >= static_cast<int>(texinfos.size())) continue;
        if (f.firstedge < 0 || f.numedges < 4 || f.firstedge + f.numedges > static_cast<int>(surfedges.size())) continue;

        const Vec3 outN = getFaceOutwardNormal(d.mapFace);

        std::vector<Vec3> fv;
        std::vector<Vec2> fuv;
        bool faceValid = true;

        for (int i = 0; i < f.numedges; ++i) {
            int seIdx = f.firstedge + i;
            int se = surfedges[seIdx];
            int eIdx = std::abs(se);

            if (eIdx >= static_cast<int>(edges.size())) { faceValid = false; break; }
            int vIdx = edges[eIdx].v[se < 0 ? 1 : 0];
            if (vIdx >= static_cast<int>(vertices.size())) { faceValid = false; break; }

            fv.push_back(vertices[vIdx].position);

            const auto& ti = texinfos[f.texinfo];
            float ox = vertices[vIdx].position.x, oy = -vertices[vIdx].position.z, oz = vertices[vIdx].position.y;
            float u = ox * ti.textureVecs[0][0] + oy * ti.textureVecs[0][1] + oz * ti.textureVecs[0][2] + ti.textureVecs[0][3];
            float vt = ox * ti.textureVecs[1][0] + oy * ti.textureVecs[1][1] + oz * ti.textureVecs[1][2] + ti.textureVecs[1][3];

            if (ti.texdata >= 0 && ti.texdata < static_cast<int>(texdatas.size())) {
                float tw = static_cast<float>(texdatas[ti.texdata].width);
                float th = static_cast<float>(texdatas[ti.texdata].height);
                if (tw > 0 && th > 0) { u /= tw; vt /= th; }
            }
            fuv.push_back({ u, vt });
        }

        if (!faceValid || fv.size() != 4) continue;

        int startIdx = 0;
        float minDist = 1e9f;
        for (int i = 0; i < 4; ++i) {
            float dist = (fv[i] - d.startPosition).length();
            if (dist < minDist) { minDist = dist; startIdx = i; }
        }

        Vec3 c[4]; Vec2 cuv[4];
        for (int i = 0; i < 4; ++i) {
            c[i] = fv[(startIdx + i) % 4];
            cuv[i] = fuv[(startIdx + i) % 4];
        }

        int dim = (1 << d.power) + 1;
        int totalVerts = dim * dim;

        if (d.dispVertStart < 0 || d.dispVertStart + totalVerts > static_cast<int>(dispverts.size())) continue;

        std::vector<Vec3> grid(totalVerts);
        std::vector<Vec2> griduv(totalVerts);
        std::vector<Vec2> gridluv(totalVerts);
        const auto& lti = texinfos[f.texinfo];

        for (int y = 0; y < dim; ++y) {
            float v = static_cast<float>(y) / (dim - 1);
            Vec3 e0 = c[0] + (c[1] - c[0]) * v;
            Vec3 e1 = c[3] + (c[2] - c[3]) * v;
            Vec2 uv0 = { cuv[0].x + (cuv[1].x - cuv[0].x) * v, cuv[0].y + (cuv[1].y - cuv[0].y) * v };
            Vec2 uv1 = { cuv[3].x + (cuv[2].x - cuv[3].x) * v, cuv[3].y + (cuv[2].y - cuv[3].y) * v };

            for (int x = 0; x < dim; ++x) {
                float u = static_cast<float>(x) / (dim - 1);
                int ptIdx = d.dispVertStart + x + y * dim;

                Vec3 pt = e0 + (e1 - e0) * u;
                Vec2 ptuv = { uv0.x + (uv1.x - uv0.x) * u, uv0.y + (uv1.y - uv0.y) * u };

                const auto& dv = dispverts[ptIdx];
                grid[x + y * dim] = pt + dv.vec * dv.dist;
                griduv[x + y * dim] = ptuv;
                Vec3 lp = grid[x + y * dim];
                float lu = lp.x * lti.lightmapVecs[0][0] + (-lp.z) * lti.lightmapVecs[0][1] + lp.y * lti.lightmapVecs[0][2] + lti.lightmapVecs[0][3];
                float lv = lp.x * lti.lightmapVecs[1][0] + (-lp.z) * lti.lightmapVecs[1][1] + lp.y * lti.lightmapVecs[1][2] + lti.lightmapVecs[1][3];
                lu = (lu - f.LightmapTextureMinsInLuxels[0]) + 0.5f;
                lv = (lv - f.LightmapTextureMinsInLuxels[1]) + 0.5f;
                lu /= (f.LightmapTextureSizeInLuxels[0] + 1);
                lv /= (f.LightmapTextureSizeInLuxels[1] + 1);
                gridluv[x + y * dim] = {lu,lv};
            }
        }

        int tex = texinfos[f.texinfo].texdata;
        auto pushOrientedTri = [&](int a, int b, int cIdx) {
            const Vec3 p0 = grid[a], p1 = grid[b], p2 = grid[cIdx];
            if ((p1 - p0).cross(p2 - p0).dot(outN) >= 0.0f) {
                dispTriangles.push_back({ { p0, p1, p2 }, { griduv[a], griduv[b], griduv[cIdx] }, { gridluv[a], gridluv[b], gridluv[cIdx] }, tex, static_cast<int>(d.mapFace) });
            } else {
                dispTriangles.push_back({ { p0, p2, p1 }, { griduv[a], griduv[cIdx], griduv[b] }, { gridluv[a], gridluv[cIdx], gridluv[b] }, tex, static_cast<int>(d.mapFace) });
            }
        };

        for (int y = 0; y < dim - 1; ++y) {
            for (int x = 0; x < dim - 1; ++x) {
                int i0 = x + y * dim;
                int i1 = i0 + 1;
                int i2 = x + (y + 1) * dim;
                int i3 = i2 + 1;

                pushOrientedTri(i0, i2, i1);
                pushOrientedTri(i1, i2, i3);
            }
        }
    }
}

void BSP_L::buildLightmaps() {
    faceLightmapTextures.assign(faces.size(), 0);
    faceBloomEligible.assign(faces.size(), 0);
    if (lightingData.empty()) return;

    constexpr int kMaxLightStyles = 4;
    constexpr int kBumpLightmapsPerStyle = 4;

    for (size_t fIdx = 0; fIdx < faces.size(); ++fIdx) {
        const auto& f = faces[fIdx];
        if (!faceRenderable[fIdx] && f.dispinfo < 0) continue;

        if (f.lightofs < 0 || (f.lightofs % static_cast<int>(sizeof(ColorRGBExp32))) != 0) continue;
        if (f.texinfo < 0 || static_cast<size_t>(f.texinfo) >= texinfos.size()) continue;

        const auto& ti = texinfos[f.texinfo];
        int width = f.LightmapTextureSizeInLuxels[0] + 1;
        int height = f.LightmapTextureSizeInLuxels[1] + 1;

        if (width <= 0 || height <= 0 || width > 256 || height > 256) continue;

        const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
        const size_t dataIdx = static_cast<size_t>(f.lightofs) / sizeof(ColorRGBExp32);

        int styleCount = 0;
        while (styleCount < kMaxLightStyles &&
               static_cast<unsigned char>(f.styles[styleCount]) != 255) {
            ++styleCount;
        }
        if (styleCount == 0) continue;

        const bool hasBumpLight = (ti.flags & 0x0800) != 0;
        const size_t styleStride = count * (hasBumpLight ? kBumpLightmapsPerStyle : 1u);
        if (styleStride == 0 || styleCount > std::numeric_limits<size_t>::max() / styleStride) continue;

        const size_t required = styleStride * static_cast<size_t>(styleCount);
        if (dataIdx > lightingData.size() || required > lightingData.size() - dataIdx) {
            continue;
        }

        std::vector<unsigned char> pixels;
        try {
            pixels.resize(count * 3);
        } catch (...) {
            continue;
        }

        for (size_t i = 0; i < count; ++i) {
            float linearR = 0.0f;
            float linearG = 0.0f;
            float linearB = 0.0f;

            for (int style = 0; style < styleCount; ++style) {
                const size_t base = dataIdx + static_cast<size_t>(style) * styleStride + i;
                if (hasBumpLight) {
                    float br = 0.0f, bg = 0.0f, bb = 0.0f;
                    for (size_t basis = 0; basis < kBumpLightmapsPerStyle; ++basis) {
                        const auto& luxel = lightingData[base + basis * count];
                        const float multiplier = std::ldexp(1.0f, static_cast<int>(luxel.exponent));
                        br += (static_cast<float>(luxel.r) / 255.0f) * multiplier;
                        bg += (static_cast<float>(luxel.g) / 255.0f) * multiplier;
                        bb += (static_cast<float>(luxel.b) / 255.0f) * multiplier;
                    }
                    linearR += br * 0.25f;
                    linearG += bg * 0.25f;
                    linearB += bb * 0.25f;
                } else {
                    const auto& luxel = lightingData[base];
                    const float multiplier = std::ldexp(1.0f, static_cast<int>(luxel.exponent));
                    linearR += (static_cast<float>(luxel.r) / 255.0f) * multiplier;
                    linearG += (static_cast<float>(luxel.g) / 255.0f) * multiplier;
                    linearB += (static_cast<float>(luxel.b) / 255.0f) * multiplier;
                }
            }

            const auto encode = [](float v) { return std::pow(std::clamp(v, 0.0f, 1.0f), 0.45454547f); };
            const int r = std::min(255, std::max(0, static_cast<int>(std::lround(encode(linearR) * 255.0f))));
            const int g = std::min(255, std::max(0, static_cast<int>(std::lround(encode(linearG) * 255.0f))));
            const int b = std::min(255, std::max(0, static_cast<int>(std::lround(encode(linearB) * 255.0f))));

            if (std::max(r, std::max(g, b)) >= 225) faceBloomEligible[fIdx] = 1;

            pixels[i * 3 + 0] = static_cast<unsigned char>(r);
            pixels[i * 3 + 1] = static_cast<unsigned char>(g);
            pixels[i * 3 + 2] = static_cast<unsigned char>(b);
        }

        unsigned int tex = 0;
        glGenTextures(1, &tex);
        if (tex == 0) continue;
        glBindTexture(GL_TEXTURE_2D, tex);

        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, width, height, 0, GL_RGB,
                     GL_UNSIGNED_BYTE, pixels.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);

        faceLightmapTextures[fIdx] = tex;
    }
}

void BSP_L::updateVisibility(const FrustumCuller& frustum, const OcclusionCuller_L* occlusion, const Vec3& cameraPos) {
    if (chunkStreamingEnabled) {
        updateStreamingChunks(cameraPos, false);
    }
    hasVisibilityState = true;
    const int camSec = findSectorAt(cameraPos);

    for (size_t i = 0; i < sectors.size(); ++i) {
        BSPSector& s = sectors[i];
        if (!s.resident) {
            s.visible = false;
            continue;
        }
        if (!frustum.isAABBVisible(s.minBounds, s.maxBounds)) {
            s.visible = false;
            continue;
        }
        const float cx = std::max(s.minBounds.x, std::min(cameraPos.x, s.maxBounds.x));
        const float cy = std::max(s.minBounds.y, std::min(cameraPos.y, s.maxBounds.y));
        const float cz = std::max(s.minBounds.z, std::min(cameraPos.z, s.maxBounds.z));
        const float dx = cameraPos.x - cx;
        const float dy = cameraPos.y - cy;
        const float dz = cameraPos.z - cz;
        const bool nearCam = (dx * dx + dy * dy + dz * dz) <= (256.0f * 256.0f);
        if (occlusion && static_cast<int>(i) != camSec && !nearCam &&
            !frustum.isInBackBuffer(s.minBounds, s.maxBounds) &&
            occlusion->isOccluded(static_cast<int>(i))) {
            s.visible = false;
            continue;
        }
        s.visible = true;
    }
}

void BSP_L::issueOcclusionQueries(OcclusionCuller_L& occlusion, const FrustumCuller& frustum) {
    for (size_t i = 0; i < sectors.size(); ++i) {
        const BSPSector& s = sectors[i];
        if (!s.resident) continue;
        if (!frustum.isAABBVisible(s.minBounds, s.maxBounds)) continue;
        if (frustum.isInBackBuffer(s.minBounds, s.maxBounds)) continue;
        const float cx = std::max(s.minBounds.x, std::min(frustum.cameraPos.x, s.maxBounds.x));
        const float cy = std::max(s.minBounds.y, std::min(frustum.cameraPos.y, s.maxBounds.y));
        const float cz = std::max(s.minBounds.z, std::min(frustum.cameraPos.z, s.maxBounds.z));
        const float dx = frustum.cameraPos.x - cx;
        const float dy = frustum.cameraPos.y - cy;
        const float dz = frustum.cameraPos.z - cz;
        if ((dx * dx + dy * dy + dz * dz) <= (256.0f * 256.0f)) continue;
        occlusion.issueAABBQuery(static_cast<int>(i), s.minBounds, s.maxBounds, frustum.cameraPos, 16.0f);
    }
}

int BSP_L::findSectorAt(const Vec3& pos) const {
    for (size_t i = 0; i < sectors.size(); ++i) {
        const auto& s = sectors[i];
        if (pos.x >= s.minBounds.x && pos.x <= s.maxBounds.x &&
            pos.y >= s.minBounds.y && pos.y <= s.maxBounds.y &&
            pos.z >= s.minBounds.z && pos.z <= s.maxBounds.z) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool BSP_L::isSectorVisible(int sectorIndex) const {
    if (!hasVisibilityState) return true;
    if (sectorIndex < 0 || sectorIndex >= static_cast<int>(sectors.size())) return true;
    return sectors[static_cast<size_t>(sectorIndex)].visible;
}

void BSP_L::renderWorld() {
    GLExtFunctions& ext = GetGLExt();
    if (glActiveTexture_BSP) glActiveTexture_BSP(GL_TEXTURE0);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glColor4f(1, 1, 1, 1);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_CULL_FACE);

    if (ext.hasVBO && ext.BindBuffer && !sectors.empty()) {
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);

        bool alphaEnabled = false;
        unsigned int lastTex = 0xFFFFFFFFu;

        for (const auto& s : sectors) {
            if (!s.resident) continue;
            if (hasVisibilityState && !s.visible) continue;
            if (!s.vbo || !s.ibo || s.opaqueBatches.empty()) continue;

            ext.BindBuffer(GL_ARRAY_BUFFER, s.vbo);
            ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, s.ibo);
            glVertexPointer(3, GL_FLOAT, sizeof(BSPVertexGPU), reinterpret_cast<const void*>(offsetof(BSPVertexGPU, px)));
            glNormalPointer(GL_FLOAT, sizeof(BSPVertexGPU), reinterpret_cast<const void*>(offsetof(BSPVertexGPU, nx)));
            glTexCoordPointer(2, GL_FLOAT, sizeof(BSPVertexGPU), reinterpret_cast<const void*>(offsetof(BSPVertexGPU, u)));

            for (const auto& b : s.opaqueBatches) {
                if (b.indexCount == 0) continue;
                if (b.alphaTest != alphaEnabled) {
                    if (b.alphaTest) { glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f); }
                    else glDisable(GL_ALPHA_TEST);
                    alphaEnabled = b.alphaTest;
                }
                if (b.texture != lastTex) {
                    glBindTexture(GL_TEXTURE_2D, b.texture);
                    lastTex = b.texture;
                }
                glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(b.indexCount), GL_UNSIGNED_INT,
                               reinterpret_cast<const void*>(static_cast<uintptr_t>(b.indexOffset) * sizeof(uint32_t)));
            }
        }

        ext.BindBuffer(GL_ARRAY_BUFFER, 0);
        ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        glDisableClientState(GL_VERTEX_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glEnable(GL_CULL_FACE);
        if (alphaEnabled) glDisable(GL_ALPHA_TEST);
        return;
    }

    for (const auto& s : sectors) {
        if (!s.resident) continue;
        if (hasVisibilityState && !s.visible) continue;
        for (const auto& b : s.opaqueBatches) {
            glDisable(GL_CULL_FACE);
            if (b.alphaTest) { glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f); }
            else glDisable(GL_ALPHA_TEST);
            glBindTexture(GL_TEXTURE_2D, b.texture);
            glBegin(GL_TRIANGLES);
            for (uint32_t i = 0; i < b.indexCount; ++i) {
                const BSPVertexGPU& v = s.cpuVertices[s.cpuIndices[b.indexOffset + i]];
                glNormal3f(v.nx, v.ny, v.nz);
                glTexCoord2f(v.u, v.v);
                glVertex3f(v.px, v.py, v.pz);
            }
            glEnd();
        }
    }
    glEnable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
}

void BSP_L::renderLightmaps() {
    if (lightingData.empty() || sectors.empty()) return;

    EnsureBSPMultitexture();
    GLExtFunctions& ext = GetGLExt();
    const bool multitextureAvailable = glActiveTexture_BSP && glMultiTexCoord2f_BSP;

    glDepthFunc(GL_LEQUAL);
    glEnable(GL_BLEND);
    glBlendFunc(GL_DST_COLOR, GL_ZERO);
    glDisable(GL_LIGHTING);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_CULL_FACE);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    if (multitextureAvailable) glActiveTexture_BSP(GL_TEXTURE0);

    if (ext.hasVBO && ext.BindBuffer) {
        glEnableClientState(GL_VERTEX_ARRAY);

        for (const auto& s : sectors) {
            if (!s.resident) continue;
            if (hasVisibilityState && !s.visible) continue;
            if (!s.vbo || !s.ibo || s.lightmapBatches.empty()) continue;

            ext.BindBuffer(GL_ARRAY_BUFFER, s.vbo);
            ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, s.ibo);
            glVertexPointer(3, GL_FLOAT, sizeof(BSPVertexGPU), reinterpret_cast<const void*>(offsetof(BSPVertexGPU, px)));

            for (const auto& b : s.lightmapBatches) {
                if (b.indexCount == 0 || !b.lightmap) continue;

                const bool masked = multitextureAvailable && b.alphaTest && b.texture != 0;
                if (masked) {
                    if (ext.ClientActiveTexture) ext.ClientActiveTexture(GL_TEXTURE0);
                    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
                    glTexCoordPointer(2, GL_FLOAT, sizeof(BSPVertexGPU), reinterpret_cast<const void*>(offsetof(BSPVertexGPU, u)));
                    glActiveTexture_BSP(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, b.texture);
                    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
                    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_REPLACE);
                    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_PRIMARY_COLOR);
                    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB, GL_SRC_COLOR);
                    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
                    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_TEXTURE);
                    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA, GL_SRC_ALPHA);

                    if (ext.ClientActiveTexture) ext.ClientActiveTexture(GL_TEXTURE1);
                    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
                    glTexCoordPointer(2, GL_FLOAT, sizeof(BSPVertexGPU), reinterpret_cast<const void*>(offsetof(BSPVertexGPU, lu)));
                    glActiveTexture_BSP(GL_TEXTURE1);
                    glEnable(GL_TEXTURE_2D);
                    glBindTexture(GL_TEXTURE_2D, b.lightmap);
                    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
                    glActiveTexture_BSP(GL_TEXTURE0);
                    glEnable(GL_ALPHA_TEST);
                    glAlphaFunc(GL_GREATER, 0.5f);

                    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(b.indexCount), GL_UNSIGNED_INT,
                                   reinterpret_cast<const void*>(static_cast<uintptr_t>(b.indexOffset) * sizeof(uint32_t)));

                    glDisable(GL_ALPHA_TEST);
                    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
                    glActiveTexture_BSP(GL_TEXTURE1);
                    glDisable(GL_TEXTURE_2D);
                    glBindTexture(GL_TEXTURE_2D, 0);
                    if (ext.ClientActiveTexture) {
                        ext.ClientActiveTexture(GL_TEXTURE1);
                        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
                        ext.ClientActiveTexture(GL_TEXTURE0);
                    }
                    glActiveTexture_BSP(GL_TEXTURE0);
                } else {
                    if (multitextureAvailable) {
                        glActiveTexture_BSP(GL_TEXTURE0);
                        if (ext.ClientActiveTexture) ext.ClientActiveTexture(GL_TEXTURE0);
                    }
                    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
                    glTexCoordPointer(2, GL_FLOAT, sizeof(BSPVertexGPU), reinterpret_cast<const void*>(offsetof(BSPVertexGPU, lu)));
                    glBindTexture(GL_TEXTURE_2D, b.lightmap);
                    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
                    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(b.indexCount), GL_UNSIGNED_INT,
                                   reinterpret_cast<const void*>(static_cast<uintptr_t>(b.indexOffset) * sizeof(uint32_t)));
                }
            }
        }

        ext.BindBuffer(GL_ARRAY_BUFFER, 0);
        ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        if (ext.ClientActiveTexture) {
            ext.ClientActiveTexture(GL_TEXTURE1);
            glDisableClientState(GL_TEXTURE_COORD_ARRAY);
            ext.ClientActiveTexture(GL_TEXTURE0);
        }
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }

    glColor4f(1, 1, 1, 1);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_CULL_FACE);
    glDepthFunc(GL_LESS);
}

void BSP_L::renderTransparentWorld() {
    glColor4f(1, 1, 1, 1);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_ALPHA_TEST);
    EnsureBSPMultitexture();
    const bool multitextureAvailable = glActiveTexture_BSP && glMultiTexCoord2f_BSP;
    if (multitextureAvailable) glActiveTexture_BSP(GL_TEXTURE0);
    glDisable(GL_CULL_FACE);

    for (const auto& s : sectors) {
        if (!s.resident) continue;
        if (hasVisibilityState && !s.visible) continue;
        for (const auto& b : s.transparentBatches) {
            if (b.indexCount == 0) continue;
            if (multitextureAvailable) {
                glActiveTexture_BSP(GL_TEXTURE1);
                if (b.lightmap) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, b.lightmap); }
                else { glDisable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, 0); }
                glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
                glActiveTexture_BSP(GL_TEXTURE0);
            }
            glBindTexture(GL_TEXTURE_2D, b.texture);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            if (b.alphaTest) { glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f); }
            else glDisable(GL_ALPHA_TEST);

            glBegin(GL_TRIANGLES);
            for (uint32_t i = 0; i < b.indexCount; ++i) {
                const BSPVertexGPU& v = s.cpuVertices[s.cpuIndices[b.indexOffset + i]];
                glNormal3f(v.nx, v.ny, v.nz);
                if (multitextureAvailable && b.lightmap) {
                    glMultiTexCoord2f_BSP(GL_TEXTURE0, v.u, v.v);
                    glMultiTexCoord2f_BSP(GL_TEXTURE1, v.lu, v.lv);
                } else if (multitextureAvailable) {
                    glMultiTexCoord2f_BSP(GL_TEXTURE0, v.u, v.v);
                } else {
                    glTexCoord2f(v.u, v.v);
                }
                glVertex3f(v.px, v.py, v.pz);
            }
            glEnd();
        }
    }

    if (multitextureAvailable) {
        glActiveTexture_BSP(GL_TEXTURE1);
        glDisable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture_BSP(GL_TEXTURE0);
    }
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
}

void BSP_L::renderFlashlight(const Vec3& origin, const Vec3& direction, float range, float coneDegrees) {
    const Vec3 lightDir = direction.normalize();
    const float safeRange = std::max(1.0f, range);
    const float outer = std::cos(std::max(1.0f, std::min(89.0f, coneDegrees)) * 3.14159265358979323846f / 180.0f);
    const float inner = std::cos(std::max(0.5f, std::min(88.0f, coneDegrees * 0.72f)) * 3.14159265358979323846f / 180.0f);

    glEnable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    auto vertexIntensity = [&](const Vec3& point, const Vec3& normal) {
        const Vec3 toPoint = point - origin;
        const float dist = toPoint.length();
        if (dist <= 0.001f || dist >= safeRange) return 0.0f;
        const Vec3 toPointDir = toPoint * (1.0f / dist);
        const float coneDot = toPointDir.x * lightDir.x + toPointDir.y * lightDir.y + toPointDir.z * lightDir.z;
        if (coneDot <= outer) return 0.0f;
        float coneFade = (coneDot - outer) / std::max(0.001f, inner - outer);
        coneFade = std::max(0.0f, std::min(1.0f, coneFade));
        coneFade = coneFade * coneFade * (3.0f - 2.0f * coneFade);
        float distanceFade = 1.0f - dist / safeRange;
        distanceFade *= distanceFade;
        const Vec3 toLight = (origin - point).normalize();
        const float facing = std::abs(normal.x * toLight.x + normal.y * toLight.y + normal.z * toLight.z);
        const float surfaceFade = 0.25f + 0.75f * facing;
        return std::min(1.0f, coneFade * distanceFade * surfaceFade * 1.35f);
    };

    for (const auto& s : sectors) {
        if (!s.resident) continue;
        if (hasVisibilityState && !s.visible) continue;
        const Vec3 clamped{
            std::clamp(origin.x, s.minBounds.x, s.maxBounds.x),
            std::clamp(origin.y, s.minBounds.y, s.maxBounds.y),
            std::clamp(origin.z, s.minBounds.z, s.maxBounds.z)
        };
        const Vec3 delta = clamped - origin;
        if (delta.dot(delta) > safeRange * safeRange) continue;

        for (const auto& b : s.opaqueBatches) {
            if (b.indexCount == 0) continue;
            glBindTexture(GL_TEXTURE_2D, b.texture);
            glBegin(GL_TRIANGLES);
            for (uint32_t i = 0; i < b.indexCount; ++i) {
                const BSPVertexGPU& v = s.cpuVertices[s.cpuIndices[b.indexOffset + i]];
                const Vec3 pt{v.px, v.py, v.pz};
                const Vec3 n{v.nx, v.ny, v.nz};
                const float intensity = vertexIntensity(pt, n);
                glColor3f(intensity, intensity * 0.98f, intensity * 0.90f);
                glTexCoord2f(v.u, v.v);
                glVertex3f(v.px, v.py, v.pz);
            }
            glEnd();
        }
    }

    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glEnable(GL_CULL_FACE);
}

void BSP_L::renderCubemapReflections(const Vec3& viewerPosition, const Cubemap_L& cubemaps) {
    if (!textureSystem || !cubemaps.hasCubemaps()) return;
    const unsigned int cubeTexture = cubemaps.nearestTexture(viewerPosition);
    if (!cubeTexture) return;

    EnsureBSPMultitexture();
    const bool multitextureAvailable = glActiveTexture_BSP && glMultiTexCoord2f_BSP && glMultiTexCoord3f_BSP;
    if (!multitextureAvailable) return;

    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_EQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    auto setupMaskUnit = [&](unsigned int maskTexture, bool alphaMask) {
        glDisable(GL_TEXTURE_CUBE_MAP);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, maskTexture);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB, alphaMask ? GL_SRC_ALPHA : GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PRIMARY_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_RGB, GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_PRIMARY_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA, GL_SRC_ALPHA);
    };

    auto setupCubeUnit = [&](bool masked) {
        glDisable(GL_TEXTURE_2D);
        glEnable(GL_TEXTURE_CUBE_MAP);
        glBindTexture(GL_TEXTURE_CUBE_MAP, cubeTexture);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB, GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, masked ? GL_PREVIOUS : GL_PRIMARY_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_RGB, GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_PRIMARY_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA, GL_SRC_ALPHA);
    };

    float curTint[3] = { 0.5f, 0.5f, 0.5f };

    auto beginMaterial = [&](unsigned int tex) -> bool {
        if (!textureSystem->materialUsesEnvmap(tex)) return false;
        const unsigned int maskTexture = textureSystem->getEnvmapMaskTexture(tex);
        const bool baseAlphaMask = textureSystem->materialUsesBaseAlphaEnvmapMask(tex);
        const bool hasMask = baseAlphaMask || maskTexture != 0;
        const auto tint = textureSystem->getEnvmapTint(tex);
        const float strength = 0.5f;
        curTint[0] = std::max(0.0f, std::min(1.0f, tint[0])) * strength;
        curTint[1] = std::max(0.0f, std::min(1.0f, tint[1])) * strength;
        curTint[2] = std::max(0.0f, std::min(1.0f, tint[2])) * strength;
        const unsigned int normalAlphaMask = textureSystem->getEnvmapNormalAlphaMaskTexture(tex);
        const bool useNormalAlphaMask = !baseAlphaMask && maskTexture == 0 && normalAlphaMask != 0;
        const bool actualMask = hasMask || useNormalAlphaMask;
        glActiveTexture_BSP(GL_TEXTURE0);
        if (actualMask) setupMaskUnit(baseAlphaMask ? tex : (maskTexture ? maskTexture : normalAlphaMask), baseAlphaMask || useNormalAlphaMask);
        else {
            glDisable(GL_TEXTURE_2D);
            glDisable(GL_TEXTURE_CUBE_MAP);
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        glActiveTexture_BSP(GL_TEXTURE1);
        setupCubeUnit(actualMask);
        glActiveTexture_BSP(GL_TEXTURE0);
        return true;
    };

    auto endMaterial = [&]() {
        glActiveTexture_BSP(GL_TEXTURE1);
        glDisable(GL_TEXTURE_CUBE_MAP);
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
        glActiveTexture_BSP(GL_TEXTURE0);
        glDisable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, 0);
    };

    auto reflectionVector = [&](const Vec3& point, const Vec3& normal) {
        Vec3 toViewer = (viewerPosition - point).normalize();
        const float d = normal.dot(toViewer);
        Vec3 r = normal * (2.0f * d) - toViewer;
        const float len = r.length();
        if (len > 0.0001f) r = r * (1.0f / len);
        return r;
    };

    auto emitTexCoords = [&](float u, float v, const Vec3& r) {
        glMultiTexCoord2f_BSP(GL_TEXTURE0, u, v);
        glMultiTexCoord3f_BSP(GL_TEXTURE1, r.x, r.y, r.z);
    };

    for (const auto& s : sectors) {
        if (!s.resident) continue;
        if (hasVisibilityState && !s.visible) continue;
        for (const auto& b : s.opaqueBatches) {
            if (b.indexCount == 0 || !b.texture) continue;
            if (!beginMaterial(b.texture)) continue;

            glBegin(GL_TRIANGLES);
            for (uint32_t i = 0; i < b.indexCount; ++i) {
                const BSPVertexGPU& v = s.cpuVertices[s.cpuIndices[b.indexOffset + i]];
                const Vec3 pos{v.px, v.py, v.pz};
                const Vec3 normal{v.nx, v.ny, v.nz};
                const Vec3 toViewer = (viewerPosition - pos).normalize();
                const float ndv = std::abs(normal.dot(toViewer));
                const float rim = 1.0f - ndv;
                const float fres = 0.25f + 0.75f * rim * rim * rim;
                glColor4f(curTint[0] * fres, curTint[1] * fres, curTint[2] * fres, 1.0f);
                emitTexCoords(v.u, v.v, reflectionVector(pos, normal));
                glVertex3f(v.px, v.py, v.pz);
            }
            glEnd();
            endMaterial();
        }
    }

    glActiveTexture_BSP(GL_TEXTURE0);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glPopAttrib();
}

bool BSP_L::textureHasAlpha(unsigned int texture) const {
    return textureSystem && textureSystem->textureHasAlpha(texture);
}

Vec3 BSP_L::getPlayerSpawn() {
    size_t pos = 0;
    while ((pos = entityData.find('{', pos)) != std::string::npos) {
        size_t endPos = entityData.find('}', pos);
        if (endPos == std::string::npos) break;

        std::string block = entityData.substr(pos, endPos - pos);
        std::string classname = extractEntityValue(block, "classname");

        if (classname.find("info_player") != std::string::npos) {
            std::string originStr = extractEntityValue(block, "origin");
            if (!originStr.empty()) {
                std::istringstream ss(originStr);
                float x, y, z;
                if (ss >> x >> y >> z) {
                    return { x, z, -y };
                }
            }
        }
        pos = endPos + 1;
    }
    return { 0, 64, 0 };
}

bool BSP_L::traceRay(const Vec3& orig, const Vec3& dir, float& outDist, Vec3& outNormal) {
    if (!collisionBVH.empty()) {
        return collisionBVH.traceRay(orig, dir, 999999.0f, outDist, outNormal, nullptr);
    }

    outDist = 999999.0f;
    bool hit = false;

    float invDirX = (std::abs(dir.x) > 1e-8f) ? (1.0f / dir.x) : 0.0f;
    float invDirY = (std::abs(dir.y) > 1e-8f) ? (1.0f / dir.y) : 0.0f;
    float invDirZ = (std::abs(dir.z) > 1e-8f) ? (1.0f / dir.z) : 0.0f;
    bool dirXZero = (std::abs(dir.x) <= 1e-8f);
    bool dirYZero = (std::abs(dir.y) <= 1e-8f);
    bool dirZZero = (std::abs(dir.z) <= 1e-8f);
    const float pad = 1.0f;

    for (size_t fIdx = 0; fIdx < faces.size(); ++fIdx) {
        if (!faceCollision[fIdx] || faces[fIdx].dispinfo >= 0) continue;

        const auto& fb = faceBounds[fIdx];
        float tMin = -1e9f, tMax = 1e9f;

        if (dirXZero) { if (orig.x < fb.minX - pad || orig.x > fb.maxX + pad) continue; }
        else {
            float t1 = (fb.minX - pad - orig.x) * invDirX;
            float t2 = (fb.maxX + pad - orig.x) * invDirX;
            if (t1 > t2) std::swap(t1, t2);
            if (t1 > tMin) tMin = t1;
            if (t2 < tMax) tMax = t2;
            if (tMin > tMax) continue;
        }
        if (dirYZero) { if (orig.y < fb.minY - pad || orig.y > fb.maxY + pad) continue; }
        else {
            float t1 = (fb.minY - pad - orig.y) * invDirY;
            float t2 = (fb.maxY + pad - orig.y) * invDirY;
            if (t1 > t2) std::swap(t1, t2);
            if (t1 > tMin) tMin = t1;
            if (t2 < tMax) tMax = t2;
            if (tMin > tMax) continue;
        }
        if (dirZZero) { if (orig.z < fb.minZ - pad || orig.z > fb.maxZ + pad) continue; }
        else {
            float t1 = (fb.minZ - pad - orig.z) * invDirZ;
            float t2 = (fb.maxZ + pad - orig.z) * invDirZ;
            if (t1 > t2) std::swap(t1, t2);
            if (t1 > tMin) tMin = t1;
            if (t2 < tMax) tMax = t2;
            if (tMin > tMax) continue;
        }
        if (tMax < 0.0f || tMin > outDist) continue;

        const auto& f = faces[fIdx];
        int se0 = surfedges[f.firstedge];
        Vec3 v0 = vertices[edges[std::abs(se0)].v[se0 < 0 ? 1 : 0]].position;
        for (int i = 1; i < f.numedges - 1; ++i) {
            int se1 = surfedges[f.firstedge + i];
            int se2 = surfedges[f.firstedge + i + 1];
            Vec3 v1 = vertices[edges[std::abs(se1)].v[se1 < 0 ? 1 : 0]].position;
            Vec3 v2 = vertices[edges[std::abs(se2)].v[se2 < 0 ? 1 : 0]].position;
            float t; Vec3 n;
            if (rayTriangleIntersect(orig, dir, v0, v1, v2, t, n) && t < outDist) {
                outDist = t;
                outNormal = n;
                hit = true;
            }
        }
    }

    for (const auto& tri : dispTriangles) {
        float t; Vec3 n;
        if (rayTriangleIntersect(orig, dir, tri.v[0], tri.v[1], tri.v[2], t, n) && t < outDist) {
            outDist = t;
            outNormal = n;
            hit = true;
        }
    }

    return hit;
}

std::string BSP_L::getHitTextureName(const Vec3& orig, const Vec3& dir) {
    int32_t bestTexData = -1;
    if (!collisionBVH.empty()) {
        float dist = 999999.0f;
        Vec3 normal{0, 0, 0};
        if (!collisionBVH.traceRay(orig, dir, 999999.0f, dist, normal, &bestTexData)) return "";
        return getTexDataName(bestTexData);
    }

    float outDist = 999999.0f;
    float invDirX = (std::abs(dir.x) > 1e-8f) ? (1.0f / dir.x) : 0.0f;
    float invDirY = (std::abs(dir.y) > 1e-8f) ? (1.0f / dir.y) : 0.0f;
    float invDirZ = (std::abs(dir.z) > 1e-8f) ? (1.0f / dir.z) : 0.0f;
    bool dirXZero = (std::abs(dir.x) <= 1e-8f);
    bool dirYZero = (std::abs(dir.y) <= 1e-8f);
    bool dirZZero = (std::abs(dir.z) <= 1e-8f);
    const float pad = 1.0f;

    for (size_t fIdx = 0; fIdx < faces.size(); ++fIdx) {
        if (!faceCollision[fIdx] || faces[fIdx].dispinfo >= 0) continue;
        const auto& fb = faceBounds[fIdx];
        float tMin = -1e9f, tMax = 1e9f;
        if (dirXZero) { if (orig.x < fb.minX - pad || orig.x > fb.maxX + pad) continue; }
        else {
            float t1 = (fb.minX - pad - orig.x) * invDirX, t2 = (fb.maxX + pad - orig.x) * invDirX;
            if (t1 > t2) std::swap(t1, t2); tMin = std::max(tMin, t1); tMax = std::min(tMax, t2);
            if (tMin > tMax) continue;
        }
        if (dirYZero) { if (orig.y < fb.minY - pad || orig.y > fb.maxY + pad) continue; }
        else {
            float t1 = (fb.minY - pad - orig.y) * invDirY, t2 = (fb.maxY + pad - orig.y) * invDirY;
            if (t1 > t2) std::swap(t1, t2); tMin = std::max(tMin, t1); tMax = std::min(tMax, t2);
            if (tMin > tMax) continue;
        }
        if (dirZZero) { if (orig.z < fb.minZ - pad || orig.z > fb.maxZ + pad) continue; }
        else {
            float t1 = (fb.minZ - pad - orig.z) * invDirZ, t2 = (fb.maxZ + pad - orig.z) * invDirZ;
            if (t1 > t2) std::swap(t1, t2); tMin = std::max(tMin, t1); tMax = std::min(tMax, t2);
            if (tMin > tMax) continue;
        }
        if (tMax < 0.0f || tMin > outDist) continue;

        const auto& f = faces[fIdx];
        int se0 = surfedges[f.firstedge];
        Vec3 v0 = vertices[edges[std::abs(se0)].v[se0 < 0 ? 1 : 0]].position;
        for (int i = 1; i < f.numedges - 1; ++i) {
            int se1 = surfedges[f.firstedge + i];
            int se2 = surfedges[f.firstedge + i + 1];
            Vec3 v1 = vertices[edges[std::abs(se1)].v[se1 < 0 ? 1 : 0]].position;
            Vec3 v2 = vertices[edges[std::abs(se2)].v[se2 < 0 ? 1 : 0]].position;
            float t; Vec3 n;
            if (rayTriangleIntersect(orig, dir, v0, v1, v2, t, n) && t < outDist) {
                outDist = t;
                bestTexData = texinfos[f.texinfo].texdata;
            }
        }
    }

    for (const auto& tri : dispTriangles) {
        float t; Vec3 n;
        if (rayTriangleIntersect(orig, dir, tri.v[0], tri.v[1], tri.v[2], t, n) && t < outDist) {
            outDist = t;
            bestTexData = tri.texID;
        }
    }

    return getTexDataName(bestTexData);
}

static bool bspFindLightmapSample(const BSP_L* map,const Vec3& worldPos,size_t& best,float& lx,float& ly){
    if(!map || map->faces.empty() || map->lightingData.empty() || map->faceBounds.size()!=map->faces.size()) return false;
    const Vec3 srcPos{worldPos.x,-worldPos.z,worldPos.y};
    best=map->faces.size();
    float bestScore=1.0e30f;
    for(size_t i=0;i<map->faces.size();++i){
        if(i>=map->faceRenderable.size()) continue;
        const BSPFace& f=map->faces[i];
        if(!map->faceRenderable[i] && f.dispinfo<0) continue;
        if(f.lightofs<0 || f.texinfo<0 || f.texinfo>=(int)map->texinfos.size() || f.numedges<3) continue;
        const BSPFaceBounds& b=map->faceBounds[i];
        const float cx=std::max(b.minX,std::min(worldPos.x,b.maxX));
        const float cy=std::max(b.minY,std::min(worldPos.y,b.maxY));
        const float cz=std::max(b.minZ,std::min(worldPos.z,b.maxZ));
        const float dx=worldPos.x-cx,dy=worldPos.y-cy,dz=worldPos.z-cz;
        const float boundsD2=dx*dx+dy*dy+dz*dz;
        const int se0=map->surfedges[f.firstedge+0];
        const int se1=map->surfedges[f.firstedge+1];
        const int se2=map->surfedges[f.firstedge+2];
        if(std::abs(se0)>=(int)map->edges.size() || std::abs(se1)>=(int)map->edges.size() || std::abs(se2)>=(int)map->edges.size()) continue;
        const int vi0=map->edges[std::abs(se0)].v[se0<0?1:0];
        const int vi1=map->edges[std::abs(se1)].v[se1<0?1:0];
        const int vi2=map->edges[std::abs(se2)].v[se2<0?1:0];
        if(vi0<0||vi1<0||vi2<0 || vi0>=(int)map->vertices.size() || vi1>=(int)map->vertices.size() || vi2>=(int)map->vertices.size()) continue;
        const Vec3 p0=map->vertices[vi0].position;
        const Vec3 p1=map->vertices[vi1].position;
        const Vec3 p2=map->vertices[vi2].position;
        Vec3 n=(p1-p0).cross(p2-p0);
        const float nl=n.length();
        if(nl>1e-5f) n=n*(1.0f/nl);
        const float planeDist=nl>1e-5f ? std::abs((worldPos-p0).dot(n)) : 9999.0f;
        if(planeDist>256.0f && boundsD2>64.0f*64.0f) continue;
        const float score=boundsD2 + planeDist*planeDist*1.75f;
        if(score<bestScore){bestScore=score;best=i;}
    }
    if(best==map->faces.size()) return false;
    const BSPFace& f=map->faces[best];
    const auto& ti=map->texinfos[f.texinfo];
    const float u=srcPos.x*ti.lightmapVecs[0][0]+srcPos.y*ti.lightmapVecs[0][1]+srcPos.z*ti.lightmapVecs[0][2]+ti.lightmapVecs[0][3];
    const float v=srcPos.x*ti.lightmapVecs[1][0]+srcPos.y*ti.lightmapVecs[1][1]+srcPos.z*ti.lightmapVecs[1][2]+ti.lightmapVecs[1][3];
    lx=u-(float)f.LightmapTextureMinsInLuxels[0];
    ly=v-(float)f.LightmapTextureMinsInLuxels[1];
    return true;
}

static Vec3 bspSampleRawLightmap(const BSP_L* map, size_t face, float lx, float ly, float& brightness, bool* valid = nullptr) {
    if (valid) *valid = false;
    const BSPFace& f = map->faces[face];
    if (f.texinfo < 0 || static_cast<size_t>(f.texinfo) >= map->texinfos.size()) {
        brightness = 1.0f;
        return Vec3{1, 1, 1};
    }

    const int w = f.LightmapTextureSizeInLuxels[0] + 1;
    const int h = f.LightmapTextureSizeInLuxels[1] + 1;
    if (w <= 0 || h <= 0 || f.lightofs < 0 ||
        (f.lightofs % static_cast<int>(sizeof(ColorRGBExp32))) != 0) {
        brightness = 1.0f;
        return Vec3{1, 1, 1};
    }

    constexpr int kMaxLightStyles = 4;
    constexpr int kBumpLightmapsPerStyle = 4;
    const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);

    int styleCount = 0;
    while (styleCount < kMaxLightStyles &&
           static_cast<unsigned char>(f.styles[styleCount]) != 255) {
        ++styleCount;
    }
    if (styleCount == 0) {
        brightness = 1.0f;
        return Vec3{1, 1, 1};
    }

    const bool hasBumpLight = (map->texinfos[f.texinfo].flags & 0x0800) != 0;
    const size_t styleStride = count * (hasBumpLight ? kBumpLightmapsPerStyle : 1u);
    const size_t start = static_cast<size_t>(f.lightofs) / sizeof(ColorRGBExp32);

    if (styleStride == 0 ||
        static_cast<size_t>(styleCount) > std::numeric_limits<size_t>::max() / styleStride ||
        start > map->lightingData.size() ||
        styleStride * static_cast<size_t>(styleCount) > map->lightingData.size() - start) {
        brightness = 1.0f;
        return Vec3{1, 1, 1};
    }

    float sx = std::max(0.0f, std::min(static_cast<float>(w - 1), lx));
    float sy = std::max(0.0f, std::min(static_cast<float>(h - 1), ly));
    const int x0 = static_cast<int>(std::floor(sx));
    const int y0 = static_cast<int>(std::floor(sy));
    const int x1 = std::min(w - 1, x0 + 1);
    const int y1 = std::min(h - 1, y0 + 1);
    const float fx = sx - static_cast<float>(x0);
    const float fy = sy - static_cast<float>(y0);

    const int ids[4][2] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};
    const float weights[4] = {
        (1.0f - fx) * (1.0f - fy),
        fx * (1.0f - fy),
        (1.0f - fx) * fy,
        fx * fy
    };

    Vec3 sum{0, 0, 0};
    float lum = 0.0f;

    for (int i = 0; i < 4; ++i) {
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;

        const size_t sample = static_cast<size_t>(ids[i][1] * w + ids[i][0]);
        for (int style = 0; style < styleCount; ++style) {
            const size_t base = start + static_cast<size_t>(style) * styleStride + sample;
            if (hasBumpLight) {
                float br = 0.0f, bg = 0.0f, bb = 0.0f;
                for (size_t basis = 0; basis < kBumpLightmapsPerStyle; ++basis) {
                    const auto& c = map->lightingData[base + basis * count];
                    const float e = std::ldexp(1.0f, static_cast<int>(c.exponent));
                    br += (static_cast<float>(c.r) / 255.0f) * e;
                    bg += (static_cast<float>(c.g) / 255.0f) * e;
                    bb += (static_cast<float>(c.b) / 255.0f) * e;
                }
                r += br * 0.25f;
                g += bg * 0.25f;
                b += bb * 0.25f;
            } else {
                const auto& c = map->lightingData[base];
                const float e = std::ldexp(1.0f, static_cast<int>(c.exponent));
                r += (static_cast<float>(c.r) / 255.0f) * e;
                g += (static_cast<float>(c.g) / 255.0f) * e;
                b += (static_cast<float>(c.b) / 255.0f) * e;
            }
        }

        sum = sum + Vec3{r * weights[i], g * weights[i], b * weights[i]};
        lum += (0.2126f * r + 0.7152f * g + 0.0722f * b) * weights[i];
    }

    if (!std::isfinite(lum) || !std::isfinite(sum.x) ||
        !std::isfinite(sum.y) || !std::isfinite(sum.z)) {
        brightness = 1.0f;
        return Vec3{1, 1, 1};
    }

    brightness = std::max(0.0f, std::min(1.0f, lum));
    const auto encode=[](float v){ return std::pow(std::clamp(v,0.0f,1.0f),0.45454547f); };
    if (valid) *valid = true;
    return {encode(sum.x),encode(sum.y),encode(sum.z)};
}

namespace {
struct BSPModelVolumeFace {
    size_t face = 0;
    BSPFaceBounds bounds{};
    Vec3 point{0,0,0};
    Vec3 normal{0,0,0};
};

int bspVolumeCoord(float value, float minimum, float extent, int count) {
    if (count <= 1 || extent <= 0.0001f) return 0;
    const float normalized = (value - minimum) / extent;
    return std::clamp(static_cast<int>(normalized * static_cast<float>(count)), 0, count - 1);
}

void bspVolumeUpdateBounds(const BSPFaceBounds& bounds, Vec3& minimum, Vec3& maximum, bool& first) {
    if (first) {
        minimum = {bounds.minX,bounds.minY,bounds.minZ};
        maximum = {bounds.maxX,bounds.maxY,bounds.maxZ};
        first = false;
        return;
    }
    minimum.x = std::min(minimum.x,bounds.minX);
    minimum.y = std::min(minimum.y,bounds.minY);
    minimum.z = std::min(minimum.z,bounds.minZ);
    maximum.x = std::max(maximum.x,bounds.maxX);
    maximum.y = std::max(maximum.y,bounds.maxY);
    maximum.z = std::max(maximum.z,bounds.maxZ);
}

bool bspVolumeFaceSample(const BSP_L* map, const BSPModelVolumeFace& candidate,
                         const Vec3& worldPos, float& score, float& lx, float& ly) {
    const BSPFaceBounds& b = candidate.bounds;
    const float cx = std::max(b.minX,std::min(worldPos.x,b.maxX));
    const float cy = std::max(b.minY,std::min(worldPos.y,b.maxY));
    const float cz = std::max(b.minZ,std::min(worldPos.z,b.maxZ));
    const float dx = worldPos.x-cx;
    const float dy = worldPos.y-cy;
    const float dz = worldPos.z-cz;
    const float boundsD2 = dx*dx+dy*dy+dz*dz;
    const float signedDist = (worldPos - candidate.point).dot(candidate.normal);
    const float planeDist = std::abs(signedDist);
    if (planeDist > 256.0f && boundsD2 > 64.0f*64.0f) return false;
    const float backPenalty = (signedDist < -8.0f) ? 4096.0f : 0.0f;
    score = boundsD2 + planeDist*planeDist*1.75f + backPenalty;
    const BSPFace& face = map->faces[candidate.face];
    const BSPTexInfo& texInfo = map->texinfos[face.texinfo];
    const Vec3 sourcePos{worldPos.x,-worldPos.z,worldPos.y};
    const float u = sourcePos.x*texInfo.lightmapVecs[0][0] + sourcePos.y*texInfo.lightmapVecs[0][1] + sourcePos.z*texInfo.lightmapVecs[0][2] + texInfo.lightmapVecs[0][3];
    const float v = sourcePos.x*texInfo.lightmapVecs[1][0] + sourcePos.y*texInfo.lightmapVecs[1][1] + sourcePos.z*texInfo.lightmapVecs[1][2] + texInfo.lightmapVecs[1][3];
    lx = u-static_cast<float>(face.LightmapTextureMinsInLuxels[0]);
    ly = v-static_cast<float>(face.LightmapTextureMinsInLuxels[1]);
    return true;
}
}

void BSP_L::buildModelLightmapVolume() {
    if (modelLightmapVolumeTexture) {
        glDeleteTextures(1, &modelLightmapVolumeTexture);
        modelLightmapVolumeTexture = 0;
    }
    modelLightmapVolPixels.clear();
    modelLightmapVolW = modelLightmapVolH = modelLightmapVolD = 0;
    if (lightingData.empty() || faceBounds.size() != faces.size() || faceLightmapTextures.size() != faces.size()) return;

    std::vector<BSPModelVolumeFace> volumeFaces;
    volumeFaces.reserve(faces.size());
    Vec3 worldMin{0,0,0};
    Vec3 worldMax{0,0,0};
    bool firstBounds = true;
    for (size_t faceIndex = 0; faceIndex < faces.size(); ++faceIndex) {
        if (!faceLightmapTextures[faceIndex] || faceIndex >= faceRenderable.size()) continue;
        const BSPFace& face = faces[faceIndex];
        if (!faceRenderable[faceIndex]) continue;
        if (face.lightofs < 0 || face.texinfo < 0 || face.texinfo >= static_cast<int>(texinfos.size()) || face.numedges < 3 || face.firstedge < 0 || face.firstedge + face.numedges > static_cast<int>(surfedges.size())) continue;
        const BSPFaceBounds& bounds = faceBounds[faceIndex];
        const int se0 = surfedges[face.firstedge];
        const int se1 = surfedges[face.firstedge + 1];
        const int se2 = surfedges[face.firstedge + 2];
        if (std::abs(se0) >= static_cast<int>(edges.size()) || std::abs(se1) >= static_cast<int>(edges.size()) || std::abs(se2) >= static_cast<int>(edges.size())) continue;
        const int vi0 = edges[std::abs(se0)].v[se0 < 0 ? 1 : 0];
        const int vi1 = edges[std::abs(se1)].v[se1 < 0 ? 1 : 0];
        const int vi2 = edges[std::abs(se2)].v[se2 < 0 ? 1 : 0];
        if (vi0 < 0 || vi1 < 0 || vi2 < 0 || vi0 >= static_cast<int>(vertices.size()) || vi1 >= static_cast<int>(vertices.size()) || vi2 >= static_cast<int>(vertices.size())) continue;
        const Vec3 p0 = vertices[vi0].position;
        Vec3 normal = (vertices[vi1].position - p0).cross(vertices[vi2].position - p0);
        const float normalLength = normal.length();
        if (normalLength < 1.0e-5f) continue;
        normal = normal * (1.0f / normalLength);
        volumeFaces.push_back({faceIndex, bounds, p0, normal});
        bspVolumeUpdateBounds(bounds, worldMin, worldMax, firstBounds);
    }
    if (volumeFaces.empty() || firstBounds) return;

    constexpr float boundsPadding = 128.0f;
    modelLightmapVolumeMin = {worldMin.x - boundsPadding, worldMin.y - boundsPadding, worldMin.z - boundsPadding};
    modelLightmapVolumeMax = {worldMax.x + boundsPadding, worldMax.y + boundsPadding, worldMax.z + boundsPadding};
    const Vec3 volExtent = modelLightmapVolumeMax - modelLightmapVolumeMin;
    int width = std::clamp(static_cast<int>(std::ceil(volExtent.x / 16.0f)) + 1, 24, 144);
    int height = std::clamp(static_cast<int>(std::ceil(volExtent.y / 16.0f)) + 1, 24, 144);
    int depth = std::clamp(static_cast<int>(std::ceil(volExtent.z / 16.0f)) + 1, 24, 144);
    constexpr size_t maxVolumeCells = 1200000;
    while (static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(depth) > maxVolumeCells) {
        if (width >= height && width >= depth && width > 24) width = std::max(24, width - 1);
        else if (height >= depth && height > 24) height = std::max(24, height - 1);
        else if (depth > 24) depth = std::max(24, depth - 1);
        else break;
    }

    constexpr int bucketX = 24;
    constexpr int bucketY = 24;
    constexpr int bucketZ = 24;
    const size_t bucketCount = static_cast<size_t>(bucketX) * bucketY * bucketZ;
    std::vector<std::vector<unsigned int>> buckets(bucketCount);
    for (size_t candidateIndex = 0; candidateIndex < volumeFaces.size(); ++candidateIndex) {
        const BSPFaceBounds& b = volumeFaces[candidateIndex].bounds;
        const int minX = bspVolumeCoord(b.minX - boundsPadding * 2.0f, modelLightmapVolumeMin.x, volExtent.x, bucketX);
        const int maxX = bspVolumeCoord(b.maxX + boundsPadding * 2.0f, modelLightmapVolumeMin.x, volExtent.x, bucketX);
        const int minY = bspVolumeCoord(b.minY - boundsPadding * 2.0f, modelLightmapVolumeMin.y, volExtent.y, bucketY);
        const int maxY = bspVolumeCoord(b.maxY + boundsPadding * 2.0f, modelLightmapVolumeMin.y, volExtent.y, bucketY);
        const int minZ = bspVolumeCoord(b.minZ - boundsPadding * 2.0f, modelLightmapVolumeMin.z, volExtent.z, bucketZ);
        const int maxZ = bspVolumeCoord(b.maxZ + boundsPadding * 2.0f, modelLightmapVolumeMin.z, volExtent.z, bucketZ);
        for (int z = minZ; z <= maxZ; ++z) {
            for (int y = minY; y <= maxY; ++y) {
                for (int x = minX; x <= maxX; ++x) {
                    const size_t bucket = (static_cast<size_t>(z) * bucketY + static_cast<size_t>(y)) * bucketX + static_cast<size_t>(x);
                    buckets[bucket].push_back(static_cast<unsigned int>(candidateIndex));
                }
            }
        }
    }

    const size_t voxelCount = static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(depth);
    try {
        modelLightmapVolPixels.assign(voxelCount * 3, 255);
    } catch (...) {
        return;
    }
    for (int z = 0; z < depth; ++z) {
        const float wz = modelLightmapVolumeMin.z + (static_cast<float>(z) + 0.5f) / static_cast<float>(depth) * volExtent.z;
        const int bz = bspVolumeCoord(wz, modelLightmapVolumeMin.z, volExtent.z, bucketZ);
        for (int y = 0; y < height; ++y) {
            const float wy = modelLightmapVolumeMin.y + (static_cast<float>(y) + 0.5f) / static_cast<float>(height) * volExtent.y;
            const int by = bspVolumeCoord(wy, modelLightmapVolumeMin.y, volExtent.y, bucketY);
            for (int x = 0; x < width; ++x) {
                const float wx = modelLightmapVolumeMin.x + (static_cast<float>(x) + 0.5f) / static_cast<float>(width) * volExtent.x;
                const int bx = bspVolumeCoord(wx, modelLightmapVolumeMin.x, volExtent.x, bucketX);
                const size_t bucket = (static_cast<size_t>(bz) * bucketY + static_cast<size_t>(by)) * bucketX + static_cast<size_t>(bx);
                const Vec3 worldPos{wx, wy, wz};
                float bestScore = 1.0e30f;
                size_t bestFace = volumeFaces.size();
                float bestLx = 0.0f, bestLy = 0.0f;
                auto testFace = [&](unsigned int candidateIndex) {
                    if (candidateIndex >= volumeFaces.size()) return;
                    float score = 0.0f, lx = 0.0f, ly = 0.0f;
                    if (!bspVolumeFaceSample(this, volumeFaces[candidateIndex], worldPos, score, lx, ly)) return;
                    if (score < bestScore) {
                        bestScore = score;
                        bestFace = volumeFaces[candidateIndex].face;
                        bestLx = lx;
                        bestLy = ly;
                    }
                };
                for (unsigned int candidateIndex : buckets[bucket]) testFace(candidateIndex);
                if (bestFace >= faces.size()) continue;
                float brightness = 1.0f;
                bool valid = false;
                const Vec3 color = bspSampleRawLightmap(this, bestFace, bestLx, bestLy, brightness, &valid);
                if (!valid || !std::isfinite(color.x) || !std::isfinite(color.y) || !std::isfinite(color.z)) continue;
                const size_t pixel = ((static_cast<size_t>(z) * height + static_cast<size_t>(y)) * width + static_cast<size_t>(x)) * 3;
                modelLightmapVolPixels[pixel + 0] = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(color.x * 255.0f)), 10, 255));
                modelLightmapVolPixels[pixel + 1] = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(color.y * 255.0f)), 10, 255));
                modelLightmapVolPixels[pixel + 2] = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(color.z * 255.0f)), 10, 255));
            }
        }
    }

    modelLightmapVolW = width;
    modelLightmapVolH = height;
    modelLightmapVolD = depth;
    uploadModelLightmapVolumeTexture();
}

bool BSP_L::sampleLightmapLighting(const Vec3& worldPos, Vec3& outColor, float* outBrightness) const {
    size_t best = faces.size();
    float lx = 0.0f, ly = 0.0f;
    if (!bspFindLightmapSample(this, worldPos, best, lx, ly)) {
        outColor = {1, 1, 1};
        if (outBrightness) *outBrightness = 1.0f;
        return false;
    }
    float brightness = 1.0f;
    bool valid = false;
    outColor = bspSampleRawLightmap(this, best, lx, ly, brightness, &valid);
    if (outBrightness) *outBrightness = brightness;
    return valid;
}

Vec3 BSP_L::sampleLightmapLighting(const Vec3& worldPos, float* outBrightness) const {
    Vec3 color{1, 1, 1};
    sampleLightmapLighting(worldPos, color, outBrightness);
    return color;
}

Vec3 BSP_L::sampleLightmapColor(const Vec3& worldPos) const {
    return sampleLightmapLighting(worldPos, nullptr);
}

float BSP_L::sampleLightmapBrightness(const Vec3& worldPos) const {
    float brightness = 1.0f;
    (void)sampleLightmapLighting(worldPos, &brightness);
    return brightness;
}