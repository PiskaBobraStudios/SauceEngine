#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <mutex>
#include <thread>

class ShaderCache_L {
public:
    static ShaderCache_L& Get();

    void init(const std::string& cacheDirectory = "shadercache");
    void shutdown();

    unsigned int getOrCreateProgram(const std::string& name,
                                    const char* vertexSource,
                                    const char* fragmentSource,
                                    const std::vector<std::pair<unsigned int, std::string>>& attribBindings = {});

    void prewarmAll();

private:
    ShaderCache_L() = default;
    ~ShaderCache_L();

    struct DiskBlob {
        uint32_t format = 0;
        std::vector<uint8_t> bytes;
    };

    std::string m_cacheDir = "shadercache";
    std::string m_driverSignature;
    std::unordered_map<std::string, unsigned int> m_programs;
    std::unordered_map<std::string, DiskBlob> m_preloadedBlobs;
    std::mutex m_mutex;
    std::thread m_preloadThread;
    bool m_initialized = false;
    bool m_prewarmed = false;

    std::string computeKey(const std::string& name, const char* vs, const char* fs) const;
    bool loadFromDisk(const std::string& key, DiskBlob& outBlob) const;
    void saveToDisk(const std::string& key, uint32_t format, const std::vector<uint8_t>& data) const;
    void waitPreload();
};