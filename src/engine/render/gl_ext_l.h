#pragma once
#include <GLFW/glfw3.h>
#include <cstddef>
#include <cstdint>

#if defined(_WIN32) && defined(_M_IX86)
#define GL_EXT_API __stdcall
#else
#define GL_EXT_API
#endif

#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_ELEMENT_ARRAY_BUFFER
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#endif
#ifndef GL_STATIC_DRAW
#define GL_STATIC_DRAW 0x88E4
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW 0x88E8
#endif
#ifndef GL_STREAM_DRAW
#define GL_STREAM_DRAW 0x88E0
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
#ifndef GL_TEXTURE_3D
#define GL_TEXTURE_3D 0x806F
#endif
#ifndef GL_TEXTURE_BINDING_3D
#define GL_TEXTURE_BINDING_3D 0x806A
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_CURRENT_PROGRAM
#define GL_CURRENT_PROGRAM 0x8B8D
#endif
#ifndef GL_SAMPLES_PASSED
#define GL_SAMPLES_PASSED 0x8914
#endif
#ifndef GL_ANY_SAMPLES_PASSED
#define GL_ANY_SAMPLES_PASSED 0x8C2F
#endif
#ifndef GL_QUERY_RESULT
#define GL_QUERY_RESULT 0x8866
#endif
#ifndef GL_QUERY_RESULT_AVAILABLE
#define GL_QUERY_RESULT_AVAILABLE 0x8867
#endif
#ifndef GL_PROGRAM_BINARY_RETRIEVABLE_HINT
#define GL_PROGRAM_BINARY_RETRIEVABLE_HINT 0x8257
#endif
#ifndef GL_PROGRAM_BINARY_LENGTH
#define GL_PROGRAM_BINARY_LENGTH 0x8741
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_COMPRESSED_RGBA_BPTC_UNORM
#define GL_COMPRESSED_RGBA_BPTC_UNORM 0x8E8C
#endif

typedef std::ptrdiff_t GLsizeiptr_EXT;
typedef std::ptrdiff_t GLintptr_EXT;
typedef char GLchar_EXT;

struct GLExtFunctions {
    bool initialized = false;
    bool hasVBO = false;
    bool hasShaders = false;
    bool hasInstancing = false;
    bool hasOcclusionQuery = false;
    bool hasAnySamplesPassed = false;
    bool hasProgramBinary = false;
    bool hasMultitexture = false;

    void (GL_EXT_API *GenBuffers)(GLsizei, GLuint*) = nullptr;
    void (GL_EXT_API *DeleteBuffers)(GLsizei, const GLuint*) = nullptr;
    void (GL_EXT_API *BindBuffer)(GLenum, GLuint) = nullptr;
    void (GL_EXT_API *BufferData)(GLenum, GLsizeiptr_EXT, const void*, GLenum) = nullptr;
    void (GL_EXT_API *BufferSubData)(GLenum, GLintptr_EXT, GLsizeiptr_EXT, const void*) = nullptr;

    void (GL_EXT_API *ActiveTexture)(GLenum) = nullptr;
    void (GL_EXT_API *ClientActiveTexture)(GLenum) = nullptr;
    void (GL_EXT_API *MultiTexCoord2f)(GLenum, GLfloat, GLfloat) = nullptr;
    void (GL_EXT_API *MultiTexCoord3f)(GLenum, GLfloat, GLfloat, GLfloat) = nullptr;

    void (GL_EXT_API *VertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) = nullptr;
    void (GL_EXT_API *EnableVertexAttribArray)(GLuint) = nullptr;
    void (GL_EXT_API *DisableVertexAttribArray)(GLuint) = nullptr;
    void (GL_EXT_API *VertexAttribDivisor)(GLuint, GLuint) = nullptr;
    void (GL_EXT_API *DrawElementsInstanced)(GLenum, GLsizei, GLenum, const void*, GLsizei) = nullptr;

    GLuint (GL_EXT_API *CreateShader)(GLenum) = nullptr;
    void (GL_EXT_API *ShaderSource)(GLuint, GLsizei, const GLchar_EXT* const*, const GLint*) = nullptr;
    void (GL_EXT_API *CompileShader)(GLuint) = nullptr;
    void (GL_EXT_API *GetShaderiv)(GLuint, GLenum, GLint*) = nullptr;
    void (GL_EXT_API *GetShaderInfoLog)(GLuint, GLsizei, GLsizei*, GLchar_EXT*) = nullptr;
    void (GL_EXT_API *DeleteShader)(GLuint) = nullptr;
    GLuint (GL_EXT_API *CreateProgram)() = nullptr;
    void (GL_EXT_API *AttachShader)(GLuint, GLuint) = nullptr;
    void (GL_EXT_API *LinkProgram)(GLuint) = nullptr;
    void (GL_EXT_API *GetProgramiv)(GLuint, GLenum, GLint*) = nullptr;
    void (GL_EXT_API *GetProgramInfoLog)(GLuint, GLsizei, GLsizei*, GLchar_EXT*) = nullptr;
    void (GL_EXT_API *DeleteProgram)(GLuint) = nullptr;
    void (GL_EXT_API *UseProgram)(GLuint) = nullptr;
    GLint (GL_EXT_API *GetUniformLocation)(GLuint, const GLchar_EXT*) = nullptr;
    GLint (GL_EXT_API *GetAttribLocation)(GLuint, const GLchar_EXT*) = nullptr;
    void (GL_EXT_API *BindAttribLocation)(GLuint, GLuint, const GLchar_EXT*) = nullptr;
    void (GL_EXT_API *Uniform1i)(GLint, GLint) = nullptr;
    void (GL_EXT_API *Uniform1f)(GLint, GLfloat) = nullptr;
    void (GL_EXT_API *Uniform2f)(GLint, GLfloat, GLfloat) = nullptr;
    void (GL_EXT_API *Uniform3f)(GLint, GLfloat, GLfloat, GLfloat) = nullptr;
    void (GL_EXT_API *Uniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
    void (GL_EXT_API *UniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat*) = nullptr;

    void (GL_EXT_API *ProgramParameteri)(GLuint, GLenum, GLint) = nullptr;
    void (GL_EXT_API *GetProgramBinary)(GLuint, GLsizei, GLsizei*, GLenum*, void*) = nullptr;
    void (GL_EXT_API *ProgramBinary)(GLuint, GLenum, const void*, GLsizei) = nullptr;

    void (GL_EXT_API *GenQueries)(GLsizei, GLuint*) = nullptr;
    void (GL_EXT_API *DeleteQueries)(GLsizei, const GLuint*) = nullptr;
    void (GL_EXT_API *BeginQuery)(GLenum, GLuint) = nullptr;
    void (GL_EXT_API *EndQuery)(GLenum) = nullptr;
    void (GL_EXT_API *GetQueryObjectuiv)(GLuint, GLenum, GLuint*) = nullptr;

    void (GL_EXT_API *CompressedTexImage2D)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void*) = nullptr;
    void (GL_EXT_API *TexImage3D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*) = nullptr;
};

GLExtFunctions& GetGLExt();
void InitGLExt();