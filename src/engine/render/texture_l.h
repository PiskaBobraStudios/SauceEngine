#pragma once
#include <string>
#include <map>
#include <vector>
#include <utility>
#include <array>
#include <queue>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <atomic>

struct VPKFileEntry {
    unsigned short preloadBytes = 0;
    unsigned short archiveIndex = 0;
    unsigned int entryLength = 0;
    size_t absoluteDataOffset = 0;
    size_t dirFilePreloadOffset = 0;
    std::string dirFilePath;
};

struct StreamTextureRequest {
    unsigned int textureId = 0;
    std::string path;
    bool srgb = false;
};

struct StreamMipData {
    int level = 0;
    int width = 0;
    int height = 0;
    std::vector<unsigned char> pixels;
};

struct PendingTextureUpload {
    unsigned int textureId = 0;
    unsigned int internalFormat = 0;
    unsigned int pixelFormat = 0;
    bool compressed = false;
    int mipCount = 0;
    std::vector<StreamMipData> mips;
};

void ApplyTextureAnisotropy();

class Texture_L {
public:
    std::string gameDir;
    std::vector<std::string> vpkFiles;
    std::vector<std::string> searchRoots;
    std::map<std::string, std::vector<VPKFileEntry>> vpkFileSystem;
    std::map<std::string, std::vector<char>> embeddedFiles;
    std::map<std::string, unsigned int> cache;
    std::map<unsigned int, bool> alphaByTexture;
    std::map<unsigned int, bool> transparentByTexture;
    std::map<unsigned int, bool> alphaTestByTexture;
    std::map<unsigned int, bool> nocullByTexture;
    std::map<unsigned int, bool> envmapByTexture;
    std::map<unsigned int, unsigned int> envmapMaskByTexture;
    std::map<unsigned int, bool> envmapBaseAlphaMaskByTexture;
    std::map<unsigned int, unsigned int> envmapNormalAlphaMaskByTexture;
    std::map<unsigned int, std::array<float, 3>> envmapTintByTexture;
    std::map<unsigned int, std::pair<int, int>> sizeByTexture;
    std::map<unsigned int, std::string> surfacePropByTexture;
    bool disableTextures = false;
    bool asyncStreamingEnabled = true;

    ~Texture_L();

    void init(const std::string& gameDir);
    void initPakFile(const std::vector<char>& pakData);
    void shutdownStreaming();
    void resetStreamingQueue();
    void pumpStreamingUploads(double budgetMs = 2.0);
    size_t pendingStreamCount() const;

    unsigned int getMaterial(const std::string& name);
    unsigned int tryGetMaterial(const std::string& name);
    std::string getSurfaceProp(const std::string& name);
    std::string getSurfaceProp(unsigned int textureId) const;
    bool textureHasAlpha(unsigned int textureId) const;
    bool materialUsesTransparency(unsigned int textureId) const;
    bool materialUsesAlphaTest(unsigned int textureId) const;
    bool materialUsesNoCull(unsigned int textureId) const;
    bool materialUsesEnvmap(unsigned int textureId) const;
    unsigned int getEnvmapMaskTexture(unsigned int textureId) const;
    bool materialUsesBaseAlphaEnvmapMask(unsigned int textureId) const;
    unsigned int getEnvmapNormalAlphaMaskTexture(unsigned int textureId) const;
    std::array<float, 3> getEnvmapTint(unsigned int textureId) const;
    bool getTextureSize(unsigned int textureId, int& width, int& height) const;
    bool materialUsesEnvmap(const std::string& name);

    bool getFileRawData(std::string fileName, std::vector<char>& out);

private:
    bool bptcSupported = false;
    mutable std::mutex dataMutex;
    mutable std::mutex streamMutex;
    std::condition_variable streamCv;
    std::deque<StreamTextureRequest> streamRequests;
    std::deque<PendingTextureUpload> pendingUploads;
    std::vector<std::thread> streamWorkers;
    std::atomic<bool> stopWorkers{false};
    std::atomic<uint64_t> streamGeneration{0};

    void startStreamWorkers();
    void streamWorkerLoop();
    bool parseVTFHeaderAndMips(const std::vector<char>& buffer,
                               int& outWidth,
                               int& outHeight,
                               int& outMipCount,
                               unsigned int& outInternalFormat,
                               unsigned int& outPixelFormat,
                               bool& outCompressed,
                               bool& outHasAlpha,
                               std::vector<size_t>& outMipOffsets,
                               int& outFormatId) const;

    std::string parseVMT(const std::string& path);
    std::string parseVMTKey(const std::string& path, const std::string& key);
    unsigned int getMaterialInternal(const std::string& name, bool allowFallback);
    unsigned int loadVTF(const std::string& path);
    unsigned int createFallbackTexture();
    static int getVTFMipSize(int w, int h, int fmt);
};