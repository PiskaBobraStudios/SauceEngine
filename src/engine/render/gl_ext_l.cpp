#include "gl_ext_l.h"
#include <cstring>
#include <string>

namespace {
template<typename T>
T loadGLProc(const char* a, const char* b = nullptr) {
    T fn = reinterpret_cast<T>(glfwGetProcAddress(a));
    if (!fn && b) fn = reinterpret_cast<T>(glfwGetProcAddress(b));
    return fn;
}
}

GLExtFunctions& GetGLExt() {
    static GLExtFunctions ext;
    return ext;
}

void InitGLExt() {
    GLExtFunctions& ext = GetGLExt();
    if (ext.initialized) return;
    ext.initialized = true;

    ext.GenBuffers = loadGLProc<decltype(ext.GenBuffers)>("glGenBuffers", "glGenBuffersARB");
    ext.DeleteBuffers = loadGLProc<decltype(ext.DeleteBuffers)>("glDeleteBuffers", "glDeleteBuffersARB");
    ext.BindBuffer = loadGLProc<decltype(ext.BindBuffer)>("glBindBuffer", "glBindBufferARB");
    ext.BufferData = loadGLProc<decltype(ext.BufferData)>("glBufferData", "glBufferDataARB");
    ext.BufferSubData = loadGLProc<decltype(ext.BufferSubData)>("glBufferSubData", "glBufferSubDataARB");
    ext.hasVBO = ext.GenBuffers && ext.DeleteBuffers && ext.BindBuffer && ext.BufferData && ext.BufferSubData;

    ext.ActiveTexture = loadGLProc<decltype(ext.ActiveTexture)>("glActiveTexture", "glActiveTextureARB");
    ext.ClientActiveTexture = loadGLProc<decltype(ext.ClientActiveTexture)>("glClientActiveTexture", "glClientActiveTextureARB");
    ext.MultiTexCoord2f = loadGLProc<decltype(ext.MultiTexCoord2f)>("glMultiTexCoord2f", "glMultiTexCoord2fARB");
    ext.MultiTexCoord3f = loadGLProc<decltype(ext.MultiTexCoord3f)>("glMultiTexCoord3f", "glMultiTexCoord3fARB");
    ext.hasMultitexture = ext.ActiveTexture && ext.MultiTexCoord2f;

    ext.VertexAttribPointer = loadGLProc<decltype(ext.VertexAttribPointer)>("glVertexAttribPointer", "glVertexAttribPointerARB");
    ext.EnableVertexAttribArray = loadGLProc<decltype(ext.EnableVertexAttribArray)>("glEnableVertexAttribArray", "glEnableVertexAttribArrayARB");
    ext.DisableVertexAttribArray = loadGLProc<decltype(ext.DisableVertexAttribArray)>("glDisableVertexAttribArray", "glDisableVertexAttribArrayARB");
    ext.VertexAttribDivisor = loadGLProc<decltype(ext.VertexAttribDivisor)>("glVertexAttribDivisor", "glVertexAttribDivisorARB");
    ext.DrawElementsInstanced = loadGLProc<decltype(ext.DrawElementsInstanced)>("glDrawElementsInstanced", "glDrawElementsInstancedARB");

    ext.CreateShader = loadGLProc<decltype(ext.CreateShader)>("glCreateShader");
    ext.ShaderSource = loadGLProc<decltype(ext.ShaderSource)>("glShaderSource");
    ext.CompileShader = loadGLProc<decltype(ext.CompileShader)>("glCompileShader");
    ext.GetShaderiv = loadGLProc<decltype(ext.GetShaderiv)>("glGetShaderiv");
    ext.GetShaderInfoLog = loadGLProc<decltype(ext.GetShaderInfoLog)>("glGetShaderInfoLog");
    ext.DeleteShader = loadGLProc<decltype(ext.DeleteShader)>("glDeleteShader");
    ext.CreateProgram = loadGLProc<decltype(ext.CreateProgram)>("glCreateProgram");
    ext.AttachShader = loadGLProc<decltype(ext.AttachShader)>("glAttachShader");
    ext.LinkProgram = loadGLProc<decltype(ext.LinkProgram)>("glLinkProgram");
    ext.GetProgramiv = loadGLProc<decltype(ext.GetProgramiv)>("glGetProgramiv");
    ext.GetProgramInfoLog = loadGLProc<decltype(ext.GetProgramInfoLog)>("glGetProgramInfoLog");
    ext.DeleteProgram = loadGLProc<decltype(ext.DeleteProgram)>("glDeleteProgram");
    ext.UseProgram = loadGLProc<decltype(ext.UseProgram)>("glUseProgram");
    ext.GetUniformLocation = loadGLProc<decltype(ext.GetUniformLocation)>("glGetUniformLocation");
    ext.GetAttribLocation = loadGLProc<decltype(ext.GetAttribLocation)>("glGetAttribLocation");
    ext.BindAttribLocation = loadGLProc<decltype(ext.BindAttribLocation)>("glBindAttribLocation");
    ext.Uniform1i = loadGLProc<decltype(ext.Uniform1i)>("glUniform1i");
    ext.Uniform1f = loadGLProc<decltype(ext.Uniform1f)>("glUniform1f");
    ext.Uniform2f = loadGLProc<decltype(ext.Uniform2f)>("glUniform2f");
    ext.Uniform3f = loadGLProc<decltype(ext.Uniform3f)>("glUniform3f");
    ext.Uniform4f = loadGLProc<decltype(ext.Uniform4f)>("glUniform4f");
    ext.UniformMatrix4fv = loadGLProc<decltype(ext.UniformMatrix4fv)>("glUniformMatrix4fv");
    ext.hasShaders = ext.CreateShader && ext.ShaderSource && ext.CompileShader && ext.GetShaderiv &&
                     ext.DeleteShader && ext.CreateProgram && ext.AttachShader && ext.LinkProgram &&
                     ext.GetProgramiv && ext.DeleteProgram && ext.UseProgram && ext.GetUniformLocation;

    ext.hasInstancing = ext.hasVBO && ext.hasShaders && ext.VertexAttribPointer &&
                        ext.EnableVertexAttribArray && ext.DisableVertexAttribArray &&
                        ext.VertexAttribDivisor && ext.DrawElementsInstanced;

    ext.ProgramParameteri = loadGLProc<decltype(ext.ProgramParameteri)>("glProgramParameteri", "glProgramParameteriARB");
    ext.GetProgramBinary = loadGLProc<decltype(ext.GetProgramBinary)>("glGetProgramBinary", "glGetProgramBinaryARB");
    ext.ProgramBinary = loadGLProc<decltype(ext.ProgramBinary)>("glProgramBinary", "glProgramBinaryARB");
    ext.hasProgramBinary = ext.hasShaders && ext.ProgramParameteri && ext.GetProgramBinary && ext.ProgramBinary;

    ext.GenQueries = loadGLProc<decltype(ext.GenQueries)>("glGenQueries", "glGenQueriesARB");
    ext.DeleteQueries = loadGLProc<decltype(ext.DeleteQueries)>("glDeleteQueries", "glDeleteQueriesARB");
    ext.BeginQuery = loadGLProc<decltype(ext.BeginQuery)>("glBeginQuery", "glBeginQueryARB");
    ext.EndQuery = loadGLProc<decltype(ext.EndQuery)>("glEndQuery", "glEndQueryARB");
    ext.GetQueryObjectuiv = loadGLProc<decltype(ext.GetQueryObjectuiv)>("glGetQueryObjectuiv", "glGetQueryObjectuivARB");
    ext.hasOcclusionQuery = ext.GenQueries && ext.DeleteQueries && ext.BeginQuery && ext.EndQuery && ext.GetQueryObjectuiv;

    const char* versionStr = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    int majorVer = 0;
    int minorVer = 0;
    if (versionStr) {
        majorVer = versionStr[0] - '0';
        if (std::strlen(versionStr) >= 3 && versionStr[1] == '.') minorVer = versionStr[2] - '0';
    }
    ext.hasAnySamplesPassed = glfwExtensionSupported("GL_ARB_occlusion_query2") == GLFW_TRUE ||
                              (majorVer > 3 || (majorVer == 3 && minorVer >= 3));

    ext.CompressedTexImage2D = loadGLProc<decltype(ext.CompressedTexImage2D)>("glCompressedTexImage2D", "glCompressedTexImage2DARB");
    ext.TexImage3D = loadGLProc<decltype(ext.TexImage3D)>("glTexImage3D", "glTexImage3DEXT");
}