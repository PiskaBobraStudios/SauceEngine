#include "shader_cache_l.h"
#include "gl_ext_l.h"
#include "fs_compat.h"
#include <fstream>
#include <filesystem>
#include <cstring>
#include <cstdio>

namespace {
uint64_t fnv1a64(const void* data, size_t len, uint64_t seed = 14695981039346656037ULL) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint64_t h = seed;
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

const char* kInstancedPropVS =
    "#version 120\n"
    "attribute vec3 aPos;\n"
    "attribute vec3 aNormal;\n"
    "attribute vec2 aUV;\n"
    "attribute vec4 aRow0;\n"
    "attribute vec4 aRow1;\n"
    "attribute vec4 aRow2;\n"
    "attribute vec4 aTint;\n"
    "varying vec2 vUV;\n"
    "varying vec3 vWorldPos;\n"
    "varying vec3 vWorldNormal;\n"
    "varying vec4 vTint;\n"
    "void main(){\n"
    "  vec4 lp = vec4(aPos, 1.0);\n"
    "  vec3 wp = vec3(dot(aRow0, lp), dot(aRow1, lp), dot(aRow2, lp));\n"
    "  vec3 wn = normalize(vec3(dot(aRow0.xyz, aNormal), dot(aRow1.xyz, aNormal), dot(aRow2.xyz, aNormal)));\n"
    "  vWorldPos = wp;\n"
    "  vWorldNormal = wn;\n"
    "  vUV = aUV;\n"
    "  vTint = aTint;\n"
    "  gl_Position = gl_ModelViewProjectionMatrix * vec4(wp, 1.0);\n"
    "}\n";

const char* kInstancedPropFS =
    "#version 120\n"
    "uniform sampler2D uBaseTex;\n"
    "uniform sampler3D uLightVolume;\n"
    "uniform vec3 uVolumeMin;\n"
    "uniform vec3 uVolumeExtent;\n"
    "uniform float uUseLightmap;\n"
    "uniform float uAlphaCutoff;\n"
    "varying vec2 vUV;\n"
    "varying vec3 vWorldPos;\n"
    "varying vec3 vWorldNormal;\n"
    "varying vec4 vTint;\n"
    "void main(){\n"
    "  vec4 tex = texture2D(uBaseTex, vUV) * vTint;\n"
    "  if(uAlphaCutoff > 0.0 && tex.a <= uAlphaCutoff) discard;\n"
    "  vec3 lightCol = vec3(1.0);\n"
    "  if(uUseLightmap > 0.5){\n"
    "    vec3 uvw = (vWorldPos - uVolumeMin) / uVolumeExtent;\n"
    "    if(all(greaterThanEqual(uvw, vec3(0.0))) && all(lessThanEqual(uvw, vec3(1.0)))){\n"
    "      lightCol = texture3D(uLightVolume, uvw).rgb;\n"
    "    }\n"
    "  }\n"
    "  gl_FragColor = vec4(tex.rgb * lightCol, tex.a);\n"
    "}\n";
}

ShaderCache_L& ShaderCache_L::Get() {
    static ShaderCache_L instance;
    return instance;
}

ShaderCache_L::~ShaderCache_L() {
    shutdown();
}

void ShaderCache_L::init(const std::string& cacheDirectory) {
    if (m_initialized) return;
    InitGLExt();
    m_cacheDir = cacheDirectory;

    const char* vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    m_driverSignature = std::string(vendor ? vendor : "") + "|" +
                        std::string(renderer ? renderer : "") + "|" +
                        std::string(version ? version : "");

    std::error_code ec;
    std::filesystem::create_directories(FsCompat::fromUtf8(m_cacheDir), ec);

    m_preloadThread = std::thread([this]() {
        std::error_code dirEc;
        const std::filesystem::path dir = FsCompat::fromUtf8(m_cacheDir);
        if (!std::filesystem::is_directory(dir, dirEc)) return;
        std::filesystem::directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied, dirEc), end;
        while (it != end && !dirEc) {
            if (it->is_regular_file(dirEc) && it->path().extension() == ".bin") {
                std::ifstream f(it->path(), std::ios::binary);
                if (f) {
                    uint32_t magic = 0;
                    uint32_t fmt = 0;
                    uint32_t sz = 0;
                    if (f.read(reinterpret_cast<char*>(&magic), 4) && magic == 0x53434231u &&
                        f.read(reinterpret_cast<char*>(&fmt), 4) &&
                        f.read(reinterpret_cast<char*>(&sz), 4) &&
                        sz > 0 && sz < 32u * 1024u * 1024u) {
                        DiskBlob blob;
                        blob.format = fmt;
                        blob.bytes.resize(sz);
                        if (f.read(reinterpret_cast<char*>(blob.bytes.data()), sz)) {
                            std::lock_guard<std::mutex> lock(m_mutex);
                            m_preloadedBlobs.emplace(FsCompat::toUtf8(it->path().stem()), std::move(blob));
                        }
                    }
                }
            }
            it.increment(dirEc);
        }
    });

    m_initialized = true;
}

void ShaderCache_L::waitPreload() {
    if (m_preloadThread.joinable()) m_preloadThread.join();
}

void ShaderCache_L::shutdown() {
    waitPreload();
    GLExtFunctions& ext = GetGLExt();
    if (ext.hasShaders && ext.DeleteProgram) {
        for (auto& kv : m_programs) {
            if (kv.second) ext.DeleteProgram(kv.second);
        }
    }
    m_programs.clear();
    m_preloadedBlobs.clear();
    m_initialized = false;
    m_prewarmed = false;
}

std::string ShaderCache_L::computeKey(const std::string& name, const char* vs, const char* fs) const {
    uint64_t h = fnv1a64(name.data(), name.size());
    h = fnv1a64(m_driverSignature.data(), m_driverSignature.size(), h);
    if (vs) h = fnv1a64(vs, std::strlen(vs), h);
    if (fs) h = fnv1a64(fs, std::strlen(fs), h);
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%s_%016llx", name.c_str(), static_cast<unsigned long long>(h));
    return std::string(buf);
}

bool ShaderCache_L::loadFromDisk(const std::string& key, DiskBlob& outBlob) const {
    const std::filesystem::path p = FsCompat::fromUtf8(m_cacheDir) / FsCompat::fromUtf8(key + ".bin");
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    uint32_t magic = 0, fmt = 0, sz = 0;
    if (!f.read(reinterpret_cast<char*>(&magic), 4) || magic != 0x53434231u) return false;
    if (!f.read(reinterpret_cast<char*>(&fmt), 4)) return false;
    if (!f.read(reinterpret_cast<char*>(&sz), 4) || sz == 0 || sz > 32u * 1024u * 1024u) return false;
    outBlob.format = fmt;
    outBlob.bytes.resize(sz);
    return static_cast<bool>(f.read(reinterpret_cast<char*>(outBlob.bytes.data()), sz));
}

void ShaderCache_L::saveToDisk(const std::string& key, uint32_t format, const std::vector<uint8_t>& data) const {
    if (data.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(FsCompat::fromUtf8(m_cacheDir), ec);
    const std::filesystem::path p = FsCompat::fromUtf8(m_cacheDir) / FsCompat::fromUtf8(key + ".bin");
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return;
    const uint32_t magic = 0x53434231u;
    const uint32_t sz = static_cast<uint32_t>(data.size());
    f.write(reinterpret_cast<const char*>(&magic), 4);
    f.write(reinterpret_cast<const char*>(&format), 4);
    f.write(reinterpret_cast<const char*>(&sz), 4);
    f.write(reinterpret_cast<const char*>(data.data()), sz);
}

unsigned int ShaderCache_L::getOrCreateProgram(
    const std::string& name,
    const char* vertexSource,
    const char* fragmentSource,
    const std::vector<std::pair<unsigned int, std::string>>& attribBindings) {
    if (!m_initialized) init();
    waitPreload();

    auto existing = m_programs.find(name);
    if (existing != m_programs.end()) return existing->second;

    GLExtFunctions& ext = GetGLExt();
    if (!ext.hasShaders || !vertexSource || !fragmentSource) return 0;

    const std::string key = computeKey(name, vertexSource, fragmentSource);

    if (ext.hasProgramBinary) {
        DiskBlob blob;
        bool hasBlob = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_preloadedBlobs.find(key);
            if (it != m_preloadedBlobs.end()) {
                blob = it->second;
                hasBlob = true;
            }
        }
        if (!hasBlob) hasBlob = loadFromDisk(key, blob);
        if (hasBlob && !blob.bytes.empty()) {
            GLuint prog = ext.CreateProgram();
            if (prog) {
                ext.ProgramBinary(prog, static_cast<GLenum>(blob.format), blob.bytes.data(), static_cast<GLsizei>(blob.bytes.size()));
                GLint linked = 0;
                ext.GetProgramiv(prog, GL_LINK_STATUS, &linked);
                if (linked) {
                    m_programs[name] = prog;
                    return prog;
                }
                ext.DeleteProgram(prog);
            }
        }
    }

    auto compile = [&](GLenum type, const char* src) -> GLuint {
        GLuint s = ext.CreateShader(type);
        if (!s) return 0;
        const GLint len = static_cast<GLint>(std::strlen(src));
        ext.ShaderSource(s, 1, &src, &len);
        ext.CompileShader(s);
        GLint ok = 0;
        ext.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            ext.DeleteShader(s);
            return 0;
        }
        return s;
    };

    GLuint vs = compile(GL_VERTEX_SHADER, vertexSource);
    if (!vs) return 0;
    GLuint fs = compile(GL_FRAGMENT_SHADER, fragmentSource);
    if (!fs) {
        ext.DeleteShader(vs);
        return 0;
    }

    GLuint prog = ext.CreateProgram();
    if (!prog) {
        ext.DeleteShader(vs);
        ext.DeleteShader(fs);
        return 0;
    }

    if (ext.BindAttribLocation) {
        for (const auto& ab : attribBindings) {
            ext.BindAttribLocation(prog, ab.first, ab.second.c_str());
        }
    }
    if (ext.hasProgramBinary && ext.ProgramParameteri) {
        ext.ProgramParameteri(prog, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    }

    ext.AttachShader(prog, vs);
    ext.AttachShader(prog, fs);
    ext.LinkProgram(prog);
    ext.DeleteShader(vs);
    ext.DeleteShader(fs);

    GLint linked = 0;
    ext.GetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        ext.DeleteProgram(prog);
        return 0;
    }

    if (ext.hasProgramBinary && ext.GetProgramBinary) {
        GLint binLen = 0;
        ext.GetProgramiv(prog, GL_PROGRAM_BINARY_LENGTH, &binLen);
        if (binLen > 0 && binLen < 32 * 1024 * 1024) {
            std::vector<uint8_t> bytes(static_cast<size_t>(binLen));
            GLenum binFmt = 0;
            GLsizei written = 0;
            ext.GetProgramBinary(prog, binLen, &written, &binFmt, bytes.data());
            if (written > 0) {
                bytes.resize(static_cast<size_t>(written));
                saveToDisk(key, static_cast<uint32_t>(binFmt), bytes);
            }
        }
    }

    m_programs[name] = prog;
    return prog;
}

void ShaderCache_L::prewarmAll() {
    if (m_prewarmed) return;
    m_prewarmed = true;
    getOrCreateProgram(
        "instanced_prop",
        kInstancedPropVS,
        kInstancedPropFS,
        {
            {0, "aPos"},
            {1, "aNormal"},
            {2, "aUV"},
            {3, "aRow0"},
            {4, "aRow1"},
            {5, "aRow2"},
            {6, "aTint"}
        }
    );
}