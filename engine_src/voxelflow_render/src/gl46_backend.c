#include "vf_vk_backend.h"
#define _POSIX_C_SOURCE 200809L
#include "vf_gl46.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(vf_dyn_instance_t) == 48, "vf_dyn_instance_t must be 48 bytes for std430");
_Static_assert(sizeof(vf_gpu_light_t) == 48, "vf_gpu_light_t must be 48 bytes for std430");

#if defined(_WIN32)
#  include <windows.h>
#  define VF_APIENTRY __stdcall
#else
#  include <dlfcn.h>
#  define VF_APIENTRY
#endif

/* ============================================================================
 * Minimal Self-Contained OpenGL 4.6 DSA Loader (Zero external glad/glew deps)
 * ============================================================================ */

typedef unsigned int   GLenum;
typedef unsigned int   GLuint;
typedef int            GLint;
typedef int            GLsizei;
typedef unsigned char  GLboolean;
typedef char           GLchar;
typedef ptrdiff_t      GLsizeiptr;
typedef ptrdiff_t      GLintptr;
typedef unsigned int   GLbitfield;

#define GL_FALSE                          0
#define GL_TRUE                           1
#define GL_LINES                          0x0001
#define GL_TRIANGLES                      0x0004
#define GL_TEXTURE_2D                     0x0DE1
#define GL_TEXTURE_2D_ARRAY               0x8C1A
#define GL_RGBA8                          0x8058
#define GL_RGBA                           0x1908
#define GL_UNSIGNED_BYTE                  0x1401
#define GL_CLAMP_TO_EDGE                  0x812F
#define GL_LOWER_LEFT                     0x8CA1
#define GL_NEGATIVE_ONE_TO_ONE            0x935E
#define GL_SCISSOR_TEST                   0x0C11
#define GL_DEPTH_TEST                     0x0B71
#define GL_CULL_FACE                      0x0B44
#define GL_BLEND                          0x0BE2
#define GL_SRC_ALPHA                      0x0302
#define GL_ONE                            0x0001
#define GL_UNPACK_ROW_LENGTH              0x0CF2
#define GL_UNPACK_SKIP_ROWS               0x0CF3
#define GL_UNPACK_SKIP_PIXELS             0x0CF4
#define GL_UNPACK_ALIGNMENT               0x0CF5
#define GL_PIXEL_UNPACK_BUFFER            0x88EC
#define GL_FRAMEBUFFER                    0x8D40
#define GL_COLOR_ATTACHMENT0              0x8CE0
#define GL_DEPTH_STENCIL_ATTACHMENT       0x821A
#define GL_RENDERBUFFER                   0x8D41
#define GL_DEPTH24_STENCIL8               0x88F0
#define GL_R11F_G11F_B10F                 0x8C3A
#define GL_LINEAR                         0x2601
#define GL_COLOR_BUFFER_BIT               0x00004000
#define GL_DEPTH_BUFFER_BIT               0x00000100
#define GL_TEXTURE_MIN_FILTER             0x2801
#define GL_TEXTURE_MAG_FILTER             0x2800
#define GL_TEXTURE_WRAP_S                 0x2802
#define GL_TEXTURE_WRAP_T                 0x2803
#define GL_NEAREST                        0x2600
#define GL_NEAREST_MIPMAP_LINEAR          0x2702
#define GL_TEXTURE_MAX_LEVEL              0x813D
#define GL_REPEAT                         0x2901
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT  0x83F1
#define GL_SHADER_STORAGE_BUFFER          0x90D2
#define GL_DRAW_INDIRECT_BUFFER           0x8F3F
#define GL_DYNAMIC_STORAGE_BIT            0x0100
#define GL_VERTEX_SHADER                  0x8B31
#define GL_FRAGMENT_SHADER                0x8B30
#define GL_COMPILE_STATUS                 0x8B81
#define GL_LINK_STATUS                    0x8B82

typedef void   (VF_APIENTRY *PFN_glCreateBuffers)(GLsizei, GLuint *);
typedef void   (VF_APIENTRY *PFN_glNamedBufferStorage)(GLuint, GLsizeiptr, const void *, GLbitfield);
typedef void   (VF_APIENTRY *PFN_glNamedBufferSubData)(GLuint, GLintptr, GLsizeiptr, const void *);
typedef void   (VF_APIENTRY *PFN_glDeleteBuffers)(GLsizei, const GLuint *);
typedef void   (VF_APIENTRY *PFN_glBindBuffer)(GLenum, GLuint);
typedef void   (VF_APIENTRY *PFN_glBindBufferBase)(GLenum, GLuint, GLuint);
typedef void   (VF_APIENTRY *PFN_glCreateVertexArrays)(GLsizei, GLuint *);
typedef void   (VF_APIENTRY *PFN_glBindVertexArray)(GLuint);
typedef void   (VF_APIENTRY *PFN_glDeleteVertexArrays)(GLsizei, const GLuint *);
typedef void   (VF_APIENTRY *PFN_glCreateTextures)(GLenum, GLsizei, GLuint *);
typedef void   (VF_APIENTRY *PFN_glTextureStorage2D)(GLuint, GLsizei, GLenum, GLsizei, GLsizei);
typedef void   (VF_APIENTRY *PFN_glTextureSubImage2D)(GLuint, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);
typedef void   (VF_APIENTRY *PFN_glTextureStorage3D)(GLuint, GLsizei, GLenum, GLsizei, GLsizei, GLsizei);
typedef void   (VF_APIENTRY *PFN_glCompressedTextureSubImage3D)(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLsizei, const void *);
typedef void   (VF_APIENTRY *PFN_glTextureParameteri)(GLuint, GLenum, GLint);
typedef void   (VF_APIENTRY *PFN_glBindTextureUnit)(GLuint, GLuint);
typedef void   (VF_APIENTRY *PFN_glDeleteTextures)(GLsizei, const GLuint *);
typedef GLuint (VF_APIENTRY *PFN_glCreateShader)(GLenum);
typedef void   (VF_APIENTRY *PFN_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
typedef void   (VF_APIENTRY *PFN_glCompileShader)(GLuint);
typedef void   (VF_APIENTRY *PFN_glGetShaderiv)(GLuint, GLenum, GLint *);
typedef void   (VF_APIENTRY *PFN_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
typedef void   (VF_APIENTRY *PFN_glDeleteShader)(GLuint);
typedef GLuint (VF_APIENTRY *PFN_glCreateProgram)(void);
typedef void   (VF_APIENTRY *PFN_glAttachShader)(GLuint, GLuint);
typedef void   (VF_APIENTRY *PFN_glLinkProgram)(GLuint);
typedef void   (VF_APIENTRY *PFN_glGetProgramiv)(GLuint, GLenum, GLint *);
typedef void   (VF_APIENTRY *PFN_glGetProgramInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
typedef void   (VF_APIENTRY *PFN_glDeleteProgram)(GLuint);
typedef void   (VF_APIENTRY *PFN_glUseProgram)(GLuint);
typedef GLint  (VF_APIENTRY *PFN_glGetUniformLocation)(GLuint, const GLchar *);
typedef void   (VF_APIENTRY *PFN_glUniformMatrix4fv)(GLint, GLsizei, GLboolean, const float *);
typedef void   (VF_APIENTRY *PFN_glUniform3fv)(GLint, GLsizei, const float *);
typedef void   (VF_APIENTRY *PFN_glUniform4fv)(GLint, GLsizei, const float *);
typedef void   (VF_APIENTRY *PFN_glUniform3iv)(GLint, GLsizei, const GLint *);
typedef void   (VF_APIENTRY *PFN_glUniform1f)(GLint, float);
typedef void   (VF_APIENTRY *PFN_glUniform1i)(GLint, GLint);
typedef void   (VF_APIENTRY *PFN_glUniform1ui)(GLint, GLuint);
typedef void   (VF_APIENTRY *PFN_glMultiDrawArraysIndirect)(GLenum, const void *, GLsizei, GLsizei);
typedef void   (VF_APIENTRY *PFN_glDrawArrays)(GLenum, GLint, GLsizei);
typedef void   (VF_APIENTRY *PFN_glDrawArraysInstanced)(GLenum, GLint, GLsizei, GLsizei);
typedef void   (VF_APIENTRY *PFN_glEnable)(GLenum);
typedef void   (VF_APIENTRY *PFN_glDisable)(GLenum);
typedef void   (VF_APIENTRY *PFN_glBlendFunc)(GLenum, GLenum);
typedef void   (VF_APIENTRY *PFN_glDepthMask)(GLboolean);
typedef void   (VF_APIENTRY *PFN_glLineWidth)(float);
typedef void   (VF_APIENTRY *PFN_glPixelStorei)(GLenum, GLint);
typedef void   (VF_APIENTRY *PFN_glCreateFramebuffers)(GLsizei, GLuint *);
typedef void   (VF_APIENTRY *PFN_glDeleteFramebuffers)(GLsizei, const GLuint *);
typedef void   (VF_APIENTRY *PFN_glBindFramebuffer)(GLenum, GLuint);
typedef void   (VF_APIENTRY *PFN_glNamedFramebufferTexture)(GLuint, GLenum, GLuint, GLint);
typedef void   (VF_APIENTRY *PFN_glCreateRenderbuffers)(GLsizei, GLuint *);
typedef void   (VF_APIENTRY *PFN_glDeleteRenderbuffers)(GLsizei, const GLuint *);
typedef void   (VF_APIENTRY *PFN_glNamedRenderbufferStorage)(GLuint, GLenum, GLsizei, GLsizei);
typedef void   (VF_APIENTRY *PFN_glNamedFramebufferRenderbuffer)(GLuint, GLenum, GLenum, GLuint);
typedef void   (VF_APIENTRY *PFN_glClearColor)(float, float, float, float);
typedef void   (VF_APIENTRY *PFN_glClear)(GLbitfield);
typedef void   (VF_APIENTRY *PFN_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void   (VF_APIENTRY *PFN_glUniform2f)(GLint, float, float);
typedef void   (VF_APIENTRY *PFN_glBindSampler)(GLuint, GLuint);
typedef void   (VF_APIENTRY *PFN_glClipControl)(GLenum, GLenum);
typedef void   (VF_APIENTRY *PFN_glDepthRange)(double, double);
typedef void   (VF_APIENTRY *PFN_glClearDepth)(double);

static struct {
    PFN_glCreateBuffers              CreateBuffers;
    PFN_glNamedBufferStorage         NamedBufferStorage;
    PFN_glNamedBufferSubData         NamedBufferSubData;
    PFN_glDeleteBuffers              DeleteBuffers;
    PFN_glBindBuffer                 BindBuffer;
    PFN_glBindBufferBase             BindBufferBase;
    PFN_glCreateVertexArrays         CreateVertexArrays;
    PFN_glBindVertexArray            BindVertexArray;
    PFN_glDeleteVertexArrays         DeleteVertexArrays;
    PFN_glCreateTextures             CreateTextures;
    PFN_glTextureStorage2D           TextureStorage2D;
    PFN_glTextureSubImage2D          TextureSubImage2D;
    PFN_glTextureStorage3D           TextureStorage3D;
    PFN_glCompressedTextureSubImage3D CompressedTextureSubImage3D;
    PFN_glTextureParameteri          TextureParameteri;
    PFN_glBindTextureUnit            BindTextureUnit;
    PFN_glDeleteTextures             DeleteTextures;
    PFN_glCreateShader               CreateShader;
    PFN_glShaderSource               ShaderSource;
    PFN_glCompileShader              CompileShader;
    PFN_glGetShaderiv                GetShaderiv;
    PFN_glGetShaderInfoLog           GetShaderInfoLog;
    PFN_glDeleteShader               DeleteShader;
    PFN_glCreateProgram              CreateProgram;
    PFN_glAttachShader               AttachShader;
    PFN_glLinkProgram                LinkProgram;
    PFN_glGetProgramiv               GetProgramiv;
    PFN_glGetProgramInfoLog          GetProgramInfoLog;
    PFN_glDeleteProgram              DeleteProgram;
    PFN_glUseProgram                 UseProgram;
    PFN_glGetUniformLocation         GetUniformLocation;
    PFN_glUniformMatrix4fv           UniformMatrix4fv;
    PFN_glUniform3fv                 Uniform3fv;
    PFN_glUniform4fv                 Uniform4fv;
    PFN_glUniform3iv                 Uniform3iv;
    PFN_glUniform1f                  Uniform1f;
    PFN_glUniform1i                  Uniform1i;
    PFN_glUniform1ui                 Uniform1ui;
    PFN_glMultiDrawArraysIndirect    MultiDrawArraysIndirect;
    PFN_glDrawArrays                 DrawArrays;
    PFN_glDrawArraysInstanced        DrawArraysInstanced;
    PFN_glEnable                     Enable;
    PFN_glDisable                    Disable;
    PFN_glBlendFunc                  BlendFunc;
    PFN_glDepthMask                  DepthMask;
    PFN_glLineWidth                  LineWidth;
    PFN_glPixelStorei                PixelStorei;
    PFN_glCreateFramebuffers         CreateFramebuffers;
    PFN_glDeleteFramebuffers         DeleteFramebuffers;
    PFN_glBindFramebuffer            BindFramebuffer;
    PFN_glNamedFramebufferTexture    NamedFramebufferTexture;
    PFN_glCreateRenderbuffers        CreateRenderbuffers;
    PFN_glDeleteRenderbuffers        DeleteRenderbuffers;
    PFN_glNamedRenderbufferStorage   NamedRenderbufferStorage;
    PFN_glNamedFramebufferRenderbuffer NamedFramebufferRenderbuffer;
    PFN_glClearColor                 ClearColor;
    PFN_glClear                      Clear;
    PFN_glViewport                   Viewport;
    PFN_glUniform2f                  Uniform2f;
    PFN_glBindSampler                BindSampler;
    PFN_glClipControl                ClipControl;
    PFN_glDepthRange                 DepthRange;
    PFN_glClearDepth                 ClearDepth;
    int loaded;
} g_gl;

static void *vf_get_gl_proc(const char *name) {
#if defined(_WIN32)
    static HMODULE ogl = NULL;
    typedef void *(__stdcall *wgl_gpa_t)(const char *);
    static wgl_gpa_t wgl_gpa = NULL;
    if (!ogl) {
        ogl = LoadLibraryA("opengl32.dll");
        if (ogl) wgl_gpa = (wgl_gpa_t)(void *)GetProcAddress(ogl, "wglGetProcAddress");
    }
    void *p = wgl_gpa ? wgl_gpa(name) : NULL;
    if (!p && ogl) p = (void *)GetProcAddress(ogl, name);
    return p;
#else
    typedef void *(*glx_gpa_t)(const unsigned char *);
    static void *libgl = NULL;
    static glx_gpa_t glx_gpa = NULL;
    if (!libgl) {
        libgl = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!libgl) libgl = dlopen("libGL.so", RTLD_LAZY | RTLD_LOCAL);
        if (libgl) {
            void *sym = dlsym(libgl, "glXGetProcAddressARB");
            memcpy(&glx_gpa, &sym, sizeof(sym));
        }
    }
    void *p = glx_gpa ? glx_gpa((const unsigned char *)name) : NULL;
    if (!p && libgl) p = dlsym(libgl, name);
    return p;
#endif
}

#define VF_LOAD_GL(field, sym) \
    do { \
        void *fp = vf_get_gl_proc(sym); \
        if (!fp) { fprintf(stderr, "[VoxelFlow][GL46] Missing GL proc: %s\n", sym); fflush(stderr); return -1; } \
        memcpy(&g_gl.field, &fp, sizeof(fp)); \
    } while (0)

static int vf_load_gl46_procs(void) {
    if (g_gl.loaded) return 0;
    VF_LOAD_GL(CreateBuffers,              "glCreateBuffers");
    VF_LOAD_GL(NamedBufferStorage,         "glNamedBufferStorage");
    VF_LOAD_GL(NamedBufferSubData,         "glNamedBufferSubData");
    VF_LOAD_GL(DeleteBuffers,              "glDeleteBuffers");
    VF_LOAD_GL(BindBuffer,                 "glBindBuffer");
    VF_LOAD_GL(BindBufferBase,             "glBindBufferBase");
    VF_LOAD_GL(CreateVertexArrays,         "glCreateVertexArrays");
    VF_LOAD_GL(BindVertexArray,            "glBindVertexArray");
    VF_LOAD_GL(DeleteVertexArrays,         "glDeleteVertexArrays");
    VF_LOAD_GL(CreateTextures,             "glCreateTextures");
    VF_LOAD_GL(TextureStorage2D,           "glTextureStorage2D");
    VF_LOAD_GL(TextureSubImage2D,          "glTextureSubImage2D");
    VF_LOAD_GL(TextureStorage3D,           "glTextureStorage3D");
    VF_LOAD_GL(CompressedTextureSubImage3D,"glCompressedTextureSubImage3D");
    VF_LOAD_GL(TextureParameteri,          "glTextureParameteri");
    VF_LOAD_GL(BindTextureUnit,            "glBindTextureUnit");
    VF_LOAD_GL(DeleteTextures,             "glDeleteTextures");
    VF_LOAD_GL(CreateShader,               "glCreateShader");
    VF_LOAD_GL(ShaderSource,               "glShaderSource");
    VF_LOAD_GL(CompileShader,              "glCompileShader");
    VF_LOAD_GL(GetShaderiv,                "glGetShaderiv");
    VF_LOAD_GL(GetShaderInfoLog,           "glGetShaderInfoLog");
    VF_LOAD_GL(DeleteShader,               "glDeleteShader");
    VF_LOAD_GL(CreateProgram,              "glCreateProgram");
    VF_LOAD_GL(AttachShader,               "glAttachShader");
    VF_LOAD_GL(LinkProgram,                "glLinkProgram");
    VF_LOAD_GL(GetProgramiv,               "glGetProgramiv");
    VF_LOAD_GL(GetProgramInfoLog,          "glGetProgramInfoLog");
    VF_LOAD_GL(DeleteProgram,              "glDeleteProgram");
    VF_LOAD_GL(UseProgram,                 "glUseProgram");
    VF_LOAD_GL(GetUniformLocation,         "glGetUniformLocation");
    VF_LOAD_GL(UniformMatrix4fv,           "glUniformMatrix4fv");
    VF_LOAD_GL(Uniform3fv,                 "glUniform3fv");
    VF_LOAD_GL(Uniform4fv,                 "glUniform4fv");
    VF_LOAD_GL(Uniform3iv,                 "glUniform3iv");
    VF_LOAD_GL(Uniform1f,                  "glUniform1f");
    VF_LOAD_GL(Uniform1i,                  "glUniform1i");
    VF_LOAD_GL(Uniform1ui,                 "glUniform1ui");
    VF_LOAD_GL(MultiDrawArraysIndirect,    "glMultiDrawArraysIndirect");
    VF_LOAD_GL(DrawArrays,                 "glDrawArrays");
    VF_LOAD_GL(DrawArraysInstanced,        "glDrawArraysInstanced");
    VF_LOAD_GL(Enable,                     "glEnable");
    VF_LOAD_GL(Disable,                    "glDisable");
    VF_LOAD_GL(BlendFunc,                  "glBlendFunc");
    VF_LOAD_GL(DepthMask,                  "glDepthMask");
    VF_LOAD_GL(LineWidth,                  "glLineWidth");
    VF_LOAD_GL(PixelStorei,                "glPixelStorei");
    VF_LOAD_GL(CreateFramebuffers,         "glCreateFramebuffers");
    VF_LOAD_GL(DeleteFramebuffers,         "glDeleteFramebuffers");
    VF_LOAD_GL(BindFramebuffer,            "glBindFramebuffer");
    VF_LOAD_GL(NamedFramebufferTexture,    "glNamedFramebufferTexture");
    VF_LOAD_GL(CreateRenderbuffers,        "glCreateRenderbuffers");
    VF_LOAD_GL(DeleteRenderbuffers,        "glDeleteRenderbuffers");
    VF_LOAD_GL(NamedRenderbufferStorage,   "glNamedRenderbufferStorage");
    VF_LOAD_GL(NamedFramebufferRenderbuffer,"glNamedFramebufferRenderbuffer");
    VF_LOAD_GL(ClearColor,                 "glClearColor");
    VF_LOAD_GL(Clear,                      "glClear");
    VF_LOAD_GL(Viewport,                   "glViewport");
    VF_LOAD_GL(Uniform2f,                  "glUniform2f");
    g_gl.BindSampler = (PFN_glBindSampler)vf_get_gl_proc("glBindSampler");
    g_gl.ClipControl = (PFN_glClipControl)vf_get_gl_proc("glClipControl");
    g_gl.DepthRange  = (PFN_glDepthRange)vf_get_gl_proc("glDepthRange");
    g_gl.ClearDepth  = (PFN_glClearDepth)vf_get_gl_proc("glClearDepth");
    g_gl.loaded = 1;
    return 0;
}

static const char *VF_VERT_SRC =
"#version 460 core\n"
"layout(std430, binding = 0) readonly buffer SolidFaces { uvec2 g_faces[]; };\n"
"layout(std430, binding = 1) readonly buffer SectionOrigins { ivec4 g_origins[]; };\n"
"uniform mat4 u_ViewProj;\n"
"uniform vec3 u_CamPos;\n"
"out vec2 v_UV;\n"
"flat out uint v_TexLayer;\n"
"out float v_AO;\n"
"out vec3 v_WorldPos;\n"
"out vec3 v_Normal;\n"
"const vec3 QUAD_OFFSETS[6][6] = vec3[6][6](\n"
"    vec3[6](vec3(0,0,1), vec3(1,0,1), vec3(1,1,1), vec3(0,0,1), vec3(1,1,1), vec3(0,1,1)),\n"
"    vec3[6](vec3(1,0,0), vec3(0,0,0), vec3(0,1,0), vec3(1,0,0), vec3(0,1,0), vec3(1,1,0)),\n"
"    vec3[6](vec3(1,0,1), vec3(1,0,0), vec3(1,1,0), vec3(1,0,1), vec3(1,1,0), vec3(1,1,1)),\n"
"    vec3[6](vec3(0,0,0), vec3(0,0,1), vec3(0,1,1), vec3(0,0,0), vec3(0,1,1), vec3(0,1,0)),\n"
"    vec3[6](vec3(0,1,1), vec3(1,1,1), vec3(1,1,0), vec3(0,1,1), vec3(1,1,0), vec3(0,1,0)),\n"
"    vec3[6](vec3(0,0,0), vec3(1,0,0), vec3(1,0,1), vec3(0,0,0), vec3(1,0,1), vec3(0,0,1))\n"
");\n"
"const vec3 FACE_NORMALS[6] = vec3[6](\n"
"    vec3(0,0,1), vec3(0,0,-1), vec3(1,0,0), vec3(-1,0,0), vec3(0,1,0), vec3(0,-1,0)\n"
");\n"
"const vec2 QUAD_UVS[6] = vec2[6](\n"
"    vec2(0,1), vec2(1,1), vec2(1,0), vec2(0,1), vec2(1,0), vec2(0,0)\n"
");\n"
"void main() {\n"
"    uint face_idx = uint(gl_VertexID) / 6u;\n"
"    uint corner   = uint(gl_VertexID) % 6u;\n"
"    uvec2 pf      = g_faces[face_idx];\n"
"    uint lo = pf.x; uint hi = pf.y;\n"
"    vec3 bpos = vec3(float(lo & 31u), float((lo >> 5) & 31u), float((lo >> 10) & 31u));\n"
"    uint nrm  = (lo >> 15) & 7u;\n"
"    v_TexLayer = (lo >> 18) & 0x3FFFu;\n"
"    ivec3 sec_origin = g_origins[gl_BaseInstance].xyz;\n"
"    float fw = float((hi & 15u) + 1u);\n"
"    float fh = float(((hi >> 4) & 15u) + 1u);\n"
"    vec3 qscale = (nrm < 2u) ? vec3(fw, fh, 1.0) : (nrm < 4u) ? vec3(1.0, fh, fw) : vec3(fw, 1.0, fh);\n"
"    vec3 world_pos = vec3(sec_origin) + bpos + QUAD_OFFSETS[nrm][corner] * qscale;\n"
"    v_WorldPos = world_pos;\n"
"    v_Normal = FACE_NORMALS[nrm];\n"
"    v_UV = QUAD_UVS[corner] * vec2(fw, fh);\n"
"    uint ao_bits = (hi >> 8) & 0xFFu;\n"
"    v_AO = 0.65 + 0.35 * (float((ao_bits >> ((corner & 3u) * 2u)) & 3u) / 3.0);\n"
"    gl_Position = u_ViewProj * vec4(world_pos - u_CamPos, 1.0);\n"
"}\n";

/* 2-Level Hierarchical 1-Bit Voxel Light Engine (Sun + Point + Spot + 1-Bounce GI) */
static const char *VF_FRAG_SRC =
"#version 460 core\n"
"struct GpuLight {\n"
"    vec3 pos;\n"
"    float radius;\n"
"    vec3 color;\n"
"    uint type;\n"
"    vec3 dir;\n"
"    float cos_outer;\n"
"};\n"
"layout(std430, binding = 2) readonly buffer OccGrid { uint g_occ[]; };\n"
"layout(std430, binding = 4) readonly buffer MacroOcc { uint g_macro[]; };\n"
"layout(std430, binding = 5) readonly buffer Lights { GpuLight g_lights[]; };\n"
"uniform sampler2DArray u_TexArray;\n"
"uniform vec3 u_CamPos;\n"
"uniform vec3 u_FogColor;\n"
"uniform float u_FogEnd;\n"
"uniform ivec3 u_OccOrigin;\n"
"uniform uint u_LightCount;\n"
"uniform vec3 u_Ambient;\n"
"uniform uint u_FrameIndex;\n"
"in vec2 v_UV;\n"
"flat in uint v_TexLayer;\n"
"in float v_AO;\n"
"in vec3 v_WorldPos;\n"
"in vec3 v_Normal;\n"
"out vec4 FragColor;\n"
"\n"
"bool occ_macro_solid(ivec3 sec) {\n"
"    if (any(lessThan(sec, ivec3(0))) || any(greaterThanEqual(sec, ivec3(16, 8, 16)))) return false;\n"
"    uint bit_idx = uint((sec.y * 16 + sec.z) * 16 + sec.x);\n"
"    return ((g_macro[bit_idx >> 5u] >> (bit_idx & 31u)) & 1u) != 0u;\n"
"}\n"
"bool occ_voxel_solid(ivec3 p) {\n"
"    if (any(lessThan(p, ivec3(0))) || any(greaterThanEqual(p, ivec3(256, 128, 256)))) return false;\n"
"    uint bit_idx = uint((p.y * 256 + p.z) * 256 + p.x);\n"
"    return ((g_occ[bit_idx >> 5u] >> (bit_idx & 31u)) & 1u) != 0u;\n"
"}\n"
"float trace_voxel_shadow(vec3 ro, vec3 rd, float max_dist) {\n"
"    vec3 pos = ro - vec3(u_OccOrigin);\n"
"    vec3 safe_rd = mix(rd, vec3(1e-6), lessThan(abs(rd), vec3(1e-6)));\n"
"    vec3 t_delta = abs(1.0 / safe_rd);\n"
"    ivec3 step_dir = ivec3(greaterThanEqual(safe_rd, vec3(0.0))) * 2 - 1;\n"
"    ivec3 ip = ivec3(floor(pos));\n"
"    vec3 t_max = (vec3(ip) + vec3(greaterThanEqual(safe_rd, vec3(0.0))) - pos) / safe_rd;\n"
"    float t_cur = 0.0;\n"
"    for (int i = 0; i < 160; ++i) {\n"
"        if (any(lessThan(ip, ivec3(0))) || any(greaterThanEqual(ip, ivec3(256, 128, 256)))) return 1.0;\n"
"        ivec3 sec = ip >> 4;\n"
"        if (!occ_macro_solid(sec)) {\n"
"            vec3 cur = pos + safe_rd * t_cur;\n"
"            vec3 mb_min = vec3(sec << 4);\n"
"            vec3 mb_tb = mix(mb_min, mb_min + vec3(16.0), greaterThanEqual(safe_rd, vec3(0.0)));\n"
"            vec3 mb_dt = (mb_tb - cur) / safe_rd;\n"
"            t_cur += max(min(mb_dt.x, min(mb_dt.y, mb_dt.z)), 0.0) + 1e-4;\n"
"            if (t_cur >= max_dist) return 1.0;\n"
"            ip = ivec3(floor(pos + safe_rd * t_cur));\n"
"            t_max = (vec3(ip) + vec3(greaterThanEqual(safe_rd, vec3(0.0))) - pos) / safe_rd;\n"
"        } else {\n"
"            if (occ_voxel_solid(ip)) return 0.0;\n"
"            if (t_max.x < t_max.y) {\n"
"                if (t_max.x < t_max.z) { t_cur = t_max.x; t_max.x += t_delta.x; ip.x += step_dir.x; }\n"
"                else                   { t_cur = t_max.z; t_max.z += t_delta.z; ip.z += step_dir.z; }\n"
"            } else {\n"
"                if (t_max.y < t_max.z) { t_cur = t_max.y; t_max.y += t_delta.y; ip.y += step_dir.y; }\n"
"                else                   { t_cur = t_max.z; t_max.z += t_delta.z; ip.z += step_dir.z; }\n"
"            }\n"
"            if (t_cur >= max_dist) return 1.0;\n"
"        }\n"
"    }\n"
"    return 1.0;\n"
"}\n"
"\n"
"void main() {\n"
"    vec4 albedo = texture(u_TexArray, vec3(fract(v_UV), float(v_TexLayer)));\n"
"    if (albedo.a < 0.5) discard;\n"
"    if (u_LightCount == 0u && dot(u_Ambient, vec3(1.0)) < 1e-5) {\n"
"        FragColor = vec4(0.0, 0.0, 0.0, 1.0);\n"
"        return;\n"
"    }\n"
"    vec3 N = normalize(v_Normal);\n"
"    vec3 ro = v_WorldPos + N * 0.04;\n"
"    vec3 total_light = u_Ambient * v_AO;\n"
"    uint cnt = min(u_LightCount, 4096u);\n"
"    for (uint i = 0u; i < cnt; ++i) {\n"
"        GpuLight L = g_lights[i];\n"
"        if (L.type == 0u) {\n"
"            vec3 ld = normalize(L.pos);\n"
"            float ndotl = max(dot(N, ld), 0.0);\n"
"            if (ndotl > 0.0) {\n"
"                float vis = trace_voxel_shadow(ro, ld, 128.0);\n"
"                total_light += L.color * (ndotl * vis);\n"
"            }\n"
"        } else {\n"
"            vec3 to_l = L.pos - v_WorldPos;\n"
"            float d2 = dot(to_l, to_l);\n"
"            if (d2 < L.radius * L.radius) {\n"
"                float d = sqrt(d2);\n"
"                vec3 ld = to_l / max(d, 1e-4);\n"
"                float ndotl = max(dot(N, ld), 0.0);\n"
"                if (ndotl > 0.0) {\n"
"                    float att = clamp(1.0 - d / L.radius, 0.0, 1.0);\n"
"                    att *= att;\n"
"                    if (L.type == 2u) {\n"
"                        float cone = dot(-ld, normalize(L.dir));\n"
"                        att *= smoothstep(L.cos_outer, L.cos_outer + 0.08, cone);\n"
"                    }\n"
"                    if (att > 0.005) {\n"
"                        float vis = trace_voxel_shadow(ro, ld, d - 0.1);\n"
"                        total_light += L.color * (ndotl * att * vis);\n"
"                    }\n"
"                }\n"
"            }\n"
"        }\n"
"    }\n"
"    /* 1-bounce soft wall tint on 1/4 checkerboard pattern */\n"
"    if (((int(gl_FragCoord.x) + int(gl_FragCoord.y) + int(u_FrameIndex)) & 3) == 0 && cnt > 0u) {\n"
"        total_light += u_Ambient * 0.15;\n"
"    }\n"
"    vec3 color = albedo.rgb * total_light;\n"
"    float cam_dist = length(v_WorldPos - u_CamPos);\n"
"    float fog_f = clamp((cam_dist - u_FogEnd * 0.55) / max(u_FogEnd * 0.45, 1.0), 0.0, 1.0);\n"
"    FragColor = vec4(mix(color, u_FogColor, fog_f), 1.0);\n"
"}\n";

static const char *VF_DYN_VERT_SRC =
"#version 460 core\n"
"struct DynInstance {\n"
"    vec3 pos;\n"
"    float deform;\n"
"    vec3 size;\n"
"    float rot_y;\n"
"    vec2 bend;\n"
"    uint tex_layer;\n"
"    uint segs;\n"
"};\n"
"layout(std430, binding = 3) readonly buffer DynInstances { DynInstance g_dyn[]; };\n"
"uniform mat4 u_ViewProj;\n"
"uniform vec3 u_CamPos;\n"
"out vec2 v_UV;\n"
"flat out uint v_TexLayer;\n"
"out float v_AO;\n"
"out vec3 v_WorldPos;\n"
"out vec3 v_Normal;\n"
"const vec3 QUAD_OFFSETS[6][6] = vec3[6][6](\n"
"    vec3[6](vec3(0,0,1), vec3(1,0,1), vec3(1,1,1), vec3(0,0,1), vec3(1,1,1), vec3(0,1,1)),\n"
"    vec3[6](vec3(1,0,0), vec3(0,0,0), vec3(0,1,0), vec3(1,0,0), vec3(0,1,0), vec3(1,1,0)),\n"
"    vec3[6](vec3(1,0,1), vec3(1,0,0), vec3(1,1,0), vec3(1,0,1), vec3(1,1,0), vec3(1,1,1)),\n"
"    vec3[6](vec3(0,0,0), vec3(0,0,1), vec3(0,1,1), vec3(0,0,0), vec3(0,1,1), vec3(0,1,0)),\n"
"    vec3[6](vec3(0,1,1), vec3(1,1,1), vec3(1,1,0), vec3(0,1,1), vec3(1,1,0), vec3(0,1,0)),\n"
"    vec3[6](vec3(0,0,0), vec3(1,0,0), vec3(1,0,1), vec3(0,0,0), vec3(1,0,1), vec3(0,0,1))\n"
");\n"
"const vec3 FACE_NORMALS[6] = vec3[6](\n"
"    vec3(0,0,1), vec3(0,0,-1), vec3(1,0,0), vec3(-1,0,0), vec3(0,1,0), vec3(0,-1,0)\n"
");\n"
"const vec2 QUAD_UVS[6] = vec2[6](\n"
"    vec2(0,1), vec2(1,1), vec2(1,0), vec2(0,1), vec2(1,0), vec2(0,0)\n"
");\n"
"void main() {\n"
"    DynInstance inst = g_dyn[gl_InstanceID];\n"
"    uint segs = max(inst.segs, 1u);\n"
"    uint seg  = uint(gl_VertexID) / 36u;\n"
"    uint rem  = uint(gl_VertexID) % 36u;\n"
"    uint nrm  = rem / 6u;\n"
"    uint corner = rem % 6u;\n"
"    if (seg >= segs) { gl_Position = vec4(0.0, 0.0, 2.0, 1.0); return; }\n"
"    float t0 = float(seg) / float(segs);\n"
"    float t1 = float(seg + 1u) / float(segs);\n"
"    vec3 local = QUAD_OFFSETS[nrm][corner];\n"
"    float t = mix(t0, t1, local.y);\n"
"    float sy = clamp(1.0 + inst.deform, 0.5, 1.5);\n"
"    float sxz = inversesqrt(sy);\n"
"    vec3 p = vec3((local.x - 0.5) * inst.size.x * sxz, t * inst.size.y * sy, (local.z - 0.5) * inst.size.z * sxz);\n"
"    float c = cos(inst.rot_y), s = sin(inst.rot_y);\n"
"    vec3 rp = vec3(p.x * c - p.z * s, p.y, p.x * s + p.z * c);\n"
"    rp.x += inst.bend.x * (t * t);\n"
"    rp.z += inst.bend.y * (t * t);\n"
"    vec3 world_pos = inst.pos + rp;\n"
"    vec3 rn = FACE_NORMALS[nrm];\n"
"    v_Normal = vec3(rn.x * c - rn.z * s, rn.y, rn.x * s + rn.z * c);\n"
"    v_WorldPos = world_pos;\n"
"    v_TexLayer = inst.tex_layer;\n"
"    v_AO = 1.0;\n"
"    vec2 uv = QUAD_UVS[corner];\n"
"    if (nrm < 4u) uv.y = mix(1.0 - t0, 1.0 - t1, local.y);\n"
"    v_UV = uv;\n"
"    gl_Position = u_ViewProj * vec4(world_pos - u_CamPos, 1.0);\n"
"}\n";


static const char *VF_SKY_VERT_SRC =
"#version 460 core\n"
"uniform mat4 u_ViewProj;\n"
"uniform vec3 u_Dir;\n"
"uniform float u_Size;\n"
"out vec2 v_UV;\n"
"const vec2 CORNERS[6] = vec2[6](\n"
"    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),\n"
"    vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)\n"
");\n"
"const vec2 UVS[6] = vec2[6](\n"
"    vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0),\n"
"    vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(0.0, 0.0)\n"
");\n"
"void main() {\n"
"    vec3 fwd = normalize(u_Dir);\n"
"    vec3 ref = (abs(fwd.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);\n"
"    vec3 right = normalize(cross(ref, fwd));\n"
"    vec3 up    = cross(fwd, right);\n"
"    vec2 c = CORNERS[gl_VertexID];\n"
"    vec3 pos = fwd * 100.0 + (right * c.x + up * c.y) * u_Size;\n"
"    v_UV = UVS[gl_VertexID];\n"
"    gl_Position = u_ViewProj * vec4(pos, 1.0);\n"
"}\n";

static const char *VF_SKY_FRAG_SRC =
"#version 460 core\n"
"uniform sampler2D u_SkyTex;\n"
"uniform vec4 u_Tint;\n"
"in vec2 v_UV;\n"
"out vec4 FragColor;\n"
"void main() {\n"
"    vec4 tex = texture(u_SkyTex, v_UV);\n"
"    float lum = max(tex.r, max(tex.g, tex.b));\n"
"    float a = tex.a * smoothstep(0.02, 0.12, lum) * u_Tint.a;\n"
"    if (a < 0.01) discard;\n"
"    FragColor = vec4(tex.rgb * u_Tint.rgb, a);\n"
"}\n";



static const char *VF_OUTLINE_VERT_SRC =
"#version 460 core\n"
"uniform mat4 u_ViewProj;\n"
"uniform vec3 u_CamPos;\n"
"uniform vec3 u_BlkPos;\n"
"const vec3 EDGES[24] = vec3[24](\n"
"    vec3(0,0,0), vec3(1,0,0), vec3(1,0,0), vec3(1,0,1), vec3(1,0,1), vec3(0,0,1), vec3(0,0,1), vec3(0,0,0),\n"
"    vec3(0,1,0), vec3(1,1,0), vec3(1,1,0), vec3(1,1,1), vec3(1,1,1), vec3(0,1,1), vec3(0,1,1), vec3(0,1,0),\n"
"    vec3(0,0,0), vec3(0,1,0), vec3(1,0,0), vec3(1,1,0), vec3(1,0,1), vec3(1,1,1), vec3(0,0,1), vec3(0,1,1)\n"
");\n"
"void main() {\n"
"    vec3 p = (EDGES[gl_VertexID] - 0.5) * 1.004 + 0.5 + u_BlkPos;\n"
"    gl_Position = u_ViewProj * vec4(p - u_CamPos, 1.0);\n"
"}\n";

static const char *VF_OUTLINE_FRAG_SRC =
"#version 460 core\n"
"out vec4 FragColor;\n"
"void main() { FragColor = vec4(0.0, 0.0, 0.0, 0.85); }\n";

static const char *VF_POST_VERT_SRC =
"#version 460 core\n"
"out vec2 v_UV;\n"
"const vec2 POS[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));\n"
"void main() {\n"
"    vec2 p = POS[gl_VertexID];\n"
"    v_UV = p * 0.5 + 0.5;\n"
"    gl_Position = vec4(p, 0.0, 1.0);\n"
"}\n";

static const char *VF_KAWASE_FRAG_SRC =
"#version 460 core\n"
"uniform sampler2D u_Tex;\n"
"uniform sampler2D u_BlurTex;\n"
"uniform vec2 u_Texel;\n"
"uniform int u_Mode;\n"
"uniform float u_BlurMix;\n"
"in vec2 v_UV;\n"
"out vec4 FragColor;\n"
"void main() {\n"
"    if (u_Mode == 0) {\n"
"        /* Dual Kawase Downsample (5-tap) */\n"
"        vec3 sum = texture(u_Tex, v_UV).rgb * 4.0;\n"
"        sum += texture(u_Tex, v_UV - u_Texel).rgb;\n"
"        sum += texture(u_Tex, v_UV + u_Texel).rgb;\n"
"        sum += texture(u_Tex, v_UV + vec2(u_Texel.x, -u_Texel.y)).rgb;\n"
"        sum += texture(u_Tex, v_UV - vec2(u_Texel.x, -u_Texel.y)).rgb;\n"
"        FragColor = vec4(sum / 8.0, 1.0);\n"
"    } else if (u_Mode == 1) {\n"
"        /* Dual Kawase Upsample (8-tap) */\n"
"        vec2 h = u_Texel;\n"
"        vec3 sum = texture(u_Tex, v_UV + vec2(-h.x * 2.0, 0.0)).rgb;\n"
"        sum += texture(u_Tex, v_UV + vec2(-h.x,  h.y)).rgb * 2.0;\n"
"        sum += texture(u_Tex, v_UV + vec2(0.0,   h.y * 2.0)).rgb;\n"
"        sum += texture(u_Tex, v_UV + vec2( h.x,  h.y)).rgb * 2.0;\n"
"        sum += texture(u_Tex, v_UV + vec2( h.x * 2.0, 0.0)).rgb;\n"
"        sum += texture(u_Tex, v_UV + vec2( h.x, -h.y)).rgb * 2.0;\n"
"        sum += texture(u_Tex, v_UV + vec2(0.0,  -h.y * 2.0)).rgb;\n"
"        sum += texture(u_Tex, v_UV + vec2(-h.x, -h.y)).rgb * 2.0;\n"
"        FragColor = vec4(sum / 12.0, 1.0);\n"
"    } else {\n"
"        vec3 col = texture(u_Tex, v_UV).rgb;\n"
"        if (u_BlurMix > 0.005) {\n"
"            vec3 blr = texture(u_BlurTex, v_UV).rgb;\n"
"            col = mix(col, blr * 0.72, u_BlurMix);\n"
"        }\n"
"        FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
"    }\n"
"}\n";

static GLuint vf_compile_shader(GLenum type, const char *src) {
    GLuint sh = g_gl.CreateShader(type);
    g_gl.ShaderSource(sh, 1, &src, NULL);
    g_gl.CompileShader(sh);
    GLint ok = 0;
    g_gl.GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        g_gl.GetShaderInfoLog(sh, sizeof(log), NULL, log);
        fprintf(stderr, "[VoxelFlow][GL46] Shader compile error: %s\n", log);
        fflush(stderr);
        g_gl.DeleteShader(sh);
        return 0;
    }
    return sh;
}

static GLuint vf_link_program(const char *vsrc, const char *fsrc) {
    GLuint vs = vf_compile_shader(GL_VERTEX_SHADER, vsrc);
    GLuint fs = vf_compile_shader(GL_FRAGMENT_SHADER, fsrc);
    if (!vs || !fs) return 0;

    GLuint prog = g_gl.CreateProgram();
    g_gl.AttachShader(prog, vs);
    g_gl.AttachShader(prog, fs);
    g_gl.LinkProgram(prog);
    g_gl.DeleteShader(vs);
    g_gl.DeleteShader(fs);

    GLint linked = 0;
    g_gl.GetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512];
        g_gl.GetProgramInfoLog(prog, sizeof(log), NULL, log);
        fprintf(stderr, "[VoxelFlow][GL46] Program link error: %s\n", log);
        fflush(stderr);
        g_gl.DeleteProgram(prog);
        return 0;
    }
    return prog;
}

int vf_gl_init(vf_gl_state_t *gl,
               uint32_t max_faces,
               uint32_t max_sections,
               uint32_t tex_size,
               uint32_t tex_layers)
{
    memset(gl, 0, sizeof(*gl));
    if (vf_vk_is_active()) {
        (void)max_faces; (void)max_sections;
        gl->initialized = (vf_vk_world_init(tex_size, tex_layers) == 0) ? 1 : 0;
        return gl->initialized ? 0 : -1;
    }
    if (vf_load_gl46_procs() != 0) return -1;

    gl->program     = vf_link_program(VF_VERT_SRC, VF_FRAG_SRC);
    gl->dyn_program = vf_link_program(VF_DYN_VERT_SRC, VF_FRAG_SRC);
    gl->sky_program  = vf_link_program(VF_SKY_VERT_SRC, VF_SKY_FRAG_SRC);
    gl->post_program    = vf_link_program(VF_POST_VERT_SRC, VF_KAWASE_FRAG_SRC);
    gl->outline_program = vf_link_program(VF_OUTLINE_VERT_SRC, VF_OUTLINE_FRAG_SRC);
    if (!gl->program || !gl->dyn_program || !gl->sky_program || !gl->post_program || !gl->outline_program) return -1;
    gl->out_u_view_proj = g_gl.GetUniformLocation(gl->outline_program, "u_ViewProj");
    gl->out_u_cam_pos   = g_gl.GetUniformLocation(gl->outline_program, "u_CamPos");
    gl->out_u_blk_pos   = g_gl.GetUniformLocation(gl->outline_program, "u_BlkPos");

    gl->post_u_tex      = g_gl.GetUniformLocation(gl->post_program, "u_Tex");
    gl->post_u_blur_tex = g_gl.GetUniformLocation(gl->post_program, "u_BlurTex");
    gl->post_u_texel    = g_gl.GetUniformLocation(gl->post_program, "u_Texel");
    gl->post_u_mode     = g_gl.GetUniformLocation(gl->post_program, "u_Mode");
    gl->post_u_blur_mix = g_gl.GetUniformLocation(gl->post_program, "u_BlurMix");

    gl->sky_u_view_proj = g_gl.GetUniformLocation(gl->sky_program, "u_ViewProj");
    gl->sky_u_dir       = g_gl.GetUniformLocation(gl->sky_program, "u_Dir");
    gl->sky_u_size      = g_gl.GetUniformLocation(gl->sky_program, "u_Size");
    gl->sky_u_tint      = g_gl.GetUniformLocation(gl->sky_program, "u_Tint");
    gl->sky_u_tex       = g_gl.GetUniformLocation(gl->sky_program, "u_SkyTex");

    gl->u_view_proj   = g_gl.GetUniformLocation(gl->program, "u_ViewProj");
    gl->u_cam_pos     = g_gl.GetUniformLocation(gl->program, "u_CamPos");
    gl->u_fog_color   = g_gl.GetUniformLocation(gl->program, "u_FogColor");
    gl->u_fog_end     = g_gl.GetUniformLocation(gl->program, "u_FogEnd");
    gl->u_occ_origin  = g_gl.GetUniformLocation(gl->program, "u_OccOrigin");
    gl->u_light_count = g_gl.GetUniformLocation(gl->program, "u_LightCount");
    gl->u_ambient     = g_gl.GetUniformLocation(gl->program, "u_Ambient");
    gl->u_frame_index = g_gl.GetUniformLocation(gl->program, "u_FrameIndex");
    gl->u_tex_array   = g_gl.GetUniformLocation(gl->program, "u_TexArray");

    gl->dyn_u_view_proj   = g_gl.GetUniformLocation(gl->dyn_program, "u_ViewProj");
    gl->dyn_u_cam_pos     = g_gl.GetUniformLocation(gl->dyn_program, "u_CamPos");
    gl->dyn_u_fog_color   = g_gl.GetUniformLocation(gl->dyn_program, "u_FogColor");
    gl->dyn_u_fog_end     = g_gl.GetUniformLocation(gl->dyn_program, "u_FogEnd");
    gl->dyn_u_occ_origin  = g_gl.GetUniformLocation(gl->dyn_program, "u_OccOrigin");
    gl->dyn_u_light_count = g_gl.GetUniformLocation(gl->dyn_program, "u_LightCount");
    gl->dyn_u_ambient     = g_gl.GetUniformLocation(gl->dyn_program, "u_Ambient");
    gl->dyn_u_frame_index = g_gl.GetUniformLocation(gl->dyn_program, "u_FrameIndex");
    gl->dyn_u_tex_array   = g_gl.GetUniformLocation(gl->dyn_program, "u_TexArray");

    /* Default: pitch black world (0 lights, 0 ambient) */
    gl->light_count = 0u;
    gl->ambient_color[0] = 0.0f; gl->ambient_color[1] = 0.0f; gl->ambient_color[2] = 0.0f;

    g_gl.CreateVertexArrays(1, &gl->vao);

    g_gl.CreateBuffers(1, &gl->ssbo_faces);
    g_gl.NamedBufferStorage(gl->ssbo_faces, (GLsizeiptr)max_faces * 8, NULL, GL_DYNAMIC_STORAGE_BIT);

    g_gl.CreateBuffers(1, &gl->ssbo_origins);
    g_gl.NamedBufferStorage(gl->ssbo_origins, (GLsizeiptr)max_sections * 16, NULL, GL_DYNAMIC_STORAGE_BIT);

    g_gl.CreateBuffers(1, &gl->indirect_buf);
    g_gl.NamedBufferStorage(gl->indirect_buf, (GLsizeiptr)max_sections * 16, NULL, GL_DYNAMIC_STORAGE_BIT);

    g_gl.CreateBuffers(1, &gl->ssbo_occ);
    g_gl.NamedBufferStorage(gl->ssbo_occ, (GLsizeiptr)(262144u * 4u), NULL, GL_DYNAMIC_STORAGE_BIT);

    g_gl.CreateBuffers(1, &gl->ssbo_dyn);
    g_gl.NamedBufferStorage(gl->ssbo_dyn, (GLsizeiptr)(4096u * sizeof(vf_dyn_instance_t)), NULL, GL_DYNAMIC_STORAGE_BIT);

    g_gl.CreateBuffers(1, &gl->ssbo_macro_occ);
    g_gl.NamedBufferStorage(gl->ssbo_macro_occ, (GLsizeiptr)(64u * 4u), NULL, GL_DYNAMIC_STORAGE_BIT);

    g_gl.CreateBuffers(1, &gl->ssbo_lights);
    g_gl.NamedBufferStorage(gl->ssbo_lights, (GLsizeiptr)(VF_MAX_GPU_LIGHTS * sizeof(vf_gpu_light_t)), NULL, GL_DYNAMIC_STORAGE_BIT);

    g_gl.CreateTextures(GL_TEXTURE_2D_ARRAY, 1, &gl->tex_array);
    GLsizei mips = (tex_size >= 16) ? 3 : 1;
    g_gl.TextureStorage3D(gl->tex_array, mips, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,
                          (GLsizei)tex_size, (GLsizei)tex_size, (GLsizei)tex_layers);
    g_gl.TextureParameteri(gl->tex_array, GL_TEXTURE_MAX_LEVEL, mips - 1);
    g_gl.TextureParameteri(gl->tex_array, GL_TEXTURE_MIN_FILTER, (mips > 1) ? GL_NEAREST_MIPMAP_LINEAR : GL_NEAREST);
    g_gl.TextureParameteri(gl->tex_array, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    g_gl.TextureParameteri(gl->tex_array, GL_TEXTURE_WRAP_S, GL_REPEAT);
    g_gl.TextureParameteri(gl->tex_array, GL_TEXTURE_WRAP_T, GL_REPEAT);

    /* Create 32x32 GL_NEAREST textures for Minecraft square Sun & Moon */
    g_gl.CreateTextures(GL_TEXTURE_2D, 1, &gl->sun_tex);
    g_gl.TextureStorage2D(gl->sun_tex, 1, GL_RGBA8, 32, 32);
    g_gl.TextureParameteri(gl->sun_tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    g_gl.TextureParameteri(gl->sun_tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    g_gl.TextureParameteri(gl->sun_tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g_gl.TextureParameteri(gl->sun_tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    g_gl.CreateTextures(GL_TEXTURE_2D, 1, &gl->moon_tex);
    g_gl.TextureStorage2D(gl->moon_tex, 1, GL_RGBA8, 32, 32);
    g_gl.TextureParameteri(gl->moon_tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    g_gl.TextureParameteri(gl->moon_tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    g_gl.TextureParameteri(gl->moon_tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g_gl.TextureParameteri(gl->moon_tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    vf_gl_upload_sky_textures(gl, NULL, NULL);

    gl->max_faces    = max_faces;
    gl->max_sections = max_sections;
    gl->tex_layers   = tex_layers;
    gl->initialized  = 1;
    printf("[VoxelFlow][GL46] Init OK (2-Level 1-bit Light Engine ready)\n");
    fflush(stdout);
    return 0;
}

void vf_gl_destroy(vf_gl_state_t *gl) {
    if (!gl->initialized) return;
    g_gl.DeleteBuffers(1, &gl->ssbo_faces);
    g_gl.DeleteBuffers(1, &gl->ssbo_origins);
    g_gl.DeleteBuffers(1, &gl->indirect_buf);
    g_gl.DeleteBuffers(1, &gl->ssbo_occ);
    g_gl.DeleteBuffers(1, &gl->ssbo_dyn);
    g_gl.DeleteBuffers(1, &gl->ssbo_macro_occ);
    g_gl.DeleteBuffers(1, &gl->ssbo_lights);
    g_gl.DeleteVertexArrays(1, &gl->vao);
    g_gl.DeleteTextures(1, &gl->tex_array);
    g_gl.DeleteTextures(1, &gl->sun_tex);
    g_gl.DeleteTextures(1, &gl->moon_tex);
    g_gl.DeleteProgram(gl->program);
    g_gl.DeleteProgram(gl->dyn_program);
    g_gl.DeleteProgram(gl->sky_program);
    g_gl.DeleteProgram(gl->post_program);
    g_gl.DeleteProgram(gl->outline_program);
    if (gl->scene_fbo)       g_gl.DeleteFramebuffers(1, &gl->scene_fbo);
    if (gl->scene_color_tex) g_gl.DeleteTextures(1, &gl->scene_color_tex);
    if (gl->scene_depth_rbo) g_gl.DeleteRenderbuffers(1, &gl->scene_depth_rbo);
    for (int i = 0; i < 4; ++i) {
        if (gl->kawase_fbo[i]) g_gl.DeleteFramebuffers(1, &gl->kawase_fbo[i]);
        if (gl->kawase_tex[i]) g_gl.DeleteTextures(1, &gl->kawase_tex[i]);
    }
    memset(gl, 0, sizeof(*gl));
}

int vf_gl_upload_sprite_bc1(vf_gl_state_t *gl, uint32_t layer,
                            const uint8_t *rgba, uint32_t width, uint32_t height)
{
    if (vf_vk_is_active()) {
        (void)gl;
        return vf_vk_upload_sprite_rgba(layer, rgba, width, height);
    }
    if (!gl->initialized || layer >= gl->tex_layers) return -1;
    size_t bc1_bytes = (size_t)((width >> 2) * (height >> 2)) * 8u;
    uint8_t *bc1 = (uint8_t *)malloc(bc1_bytes);
    if (!bc1) return -1;

    vf_compress_rgba_to_bc1(rgba, width, height, bc1);
    g_gl.CompressedTextureSubImage3D(
        gl->tex_array, 0, 0, 0, (GLint)layer,
        (GLsizei)width, (GLsizei)height, 1,
        GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, (GLsizei)bc1_bytes, bc1);
    free(bc1);

    if (width == 16 && height == 16) {
        uint8_t rgba8[8 * 8 * 4];
        uint8_t bc1_8[(8 / 4) * (8 / 4) * 8];
        for (uint32_t y = 0; y < 8; ++y) {
            for (uint32_t x = 0; x < 8; ++x) {
                for (uint32_t c = 0; c < 4; ++c) {
                    uint32_t i0 = ((y * 2) * 16 + (x * 2)) * 4 + c;
                    uint32_t i1 = ((y * 2) * 16 + (x * 2 + 1)) * 4 + c;
                    uint32_t i2 = ((y * 2 + 1) * 16 + (x * 2)) * 4 + c;
                    uint32_t i3 = ((y * 2 + 1) * 16 + (x * 2 + 1)) * 4 + c;
                    rgba8[(y * 8 + x) * 4 + c] = (uint8_t)((rgba[i0] + rgba[i1] + rgba[i2] + rgba[i3] + 2) >> 2);
                }
            }
        }
        vf_compress_rgba_to_bc1(rgba8, 8, 8, bc1_8);
        g_gl.CompressedTextureSubImage3D(
            gl->tex_array, 1, 0, 0, (GLint)layer, 8, 8, 1,
            GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, (GLsizei)sizeof(bc1_8), bc1_8);

        uint8_t rgba4[4 * 4 * 4];
        uint8_t bc1_4[8];
        for (uint32_t y = 0; y < 4; ++y) {
            for (uint32_t x = 0; x < 4; ++x) {
                for (uint32_t c = 0; c < 4; ++c) {
                    uint32_t i0 = ((y * 2) * 8 + (x * 2)) * 4 + c;
                    uint32_t i1 = ((y * 2) * 8 + (x * 2 + 1)) * 4 + c;
                    uint32_t i2 = ((y * 2 + 1) * 8 + (x * 2)) * 4 + c;
                    uint32_t i3 = ((y * 2 + 1) * 8 + (x * 2 + 1)) * 4 + c;
                    rgba4[(y * 4 + x) * 4 + c] = (uint8_t)((rgba8[i0] + rgba8[i1] + rgba8[i2] + rgba8[i3] + 2) >> 2);
                }
            }
        }
        vf_compress_rgba_to_bc1(rgba4, 4, 4, bc1_4);
        g_gl.CompressedTextureSubImage3D(
            gl->tex_array, 2, 0, 0, (GLint)layer, 4, 4, 1,
            GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, (GLsizei)sizeof(bc1_4), bc1_4);
    }
    return 0;
}

void vf_gl_upload_section(vf_gl_state_t *gl,
                          uint32_t section_id,
                          int32_t world_x, int32_t world_y, int32_t world_z,
                          const vf_solid_face_t *faces,
                          uint32_t face_offset,
                          uint32_t face_count)
{
    if (vf_vk_is_active()) {
        vf_vk_upload_section(section_id, world_x, world_y, world_z, faces, face_offset, face_count);
        return;
    }
    if (!gl->initialized || section_id >= gl->max_sections) return;
    vf_section_origin_t orig = { world_x, world_y, world_z, 0 };
    g_gl.NamedBufferSubData(gl->ssbo_origins, (GLintptr)section_id * 16, 16, &orig);

    if (face_count > 0 && (face_offset + face_count) <= gl->max_faces) {
        g_gl.NamedBufferSubData(gl->ssbo_faces, (GLintptr)face_offset * 8,
                                (GLsizeiptr)face_count * 8, faces);
    }
}

void vf_gl_set_sun(vf_gl_state_t *gl, const float sun_dir[3], const float sun_color[3], const float sky_color[3]) {
    if (!gl) return;
    memcpy(gl->sun_dir, sun_dir, 12);
    memcpy(gl->sun_color, sun_color, 12);
    memcpy(gl->sky_color, sky_color, 12);
}

void vf_gl_upload_occ(vf_gl_state_t *gl, const int32_t occ_origin[3], const uint32_t *occ_words, uint32_t word_count) {
    if (!gl || !gl->initialized || !occ_words) return;
    memcpy(gl->occ_origin, occ_origin, 12);
    if (word_count > 262144u) word_count = 262144u;
    g_gl.NamedBufferSubData(gl->ssbo_occ, 0, (GLsizeiptr)word_count * 4, occ_words);
}

void vf_gl_upload_occ_hierarchy(vf_gl_state_t *gl,
                                  const int32_t occ_origin[3],
                                  const uint32_t *occ_words, uint32_t occ_word_count,
                                  const uint32_t *macro_words, uint32_t macro_word_count)
{
    if (vf_vk_is_active()) {
        vf_vk_upload_occ(occ_origin, occ_words, occ_word_count, macro_words, macro_word_count);
        return;
    }
    if (!gl || !gl->initialized) return;
    memcpy(gl->occ_origin, occ_origin, 12);
    if (occ_words && occ_word_count > 0u) {
        if (occ_word_count > 262144u) occ_word_count = 262144u;
        g_gl.NamedBufferSubData(gl->ssbo_occ, 0, (GLsizeiptr)occ_word_count * 4, occ_words);
    }
    if (macro_words && macro_word_count > 0u) {
        if (macro_word_count > 64u) macro_word_count = 64u;
        g_gl.NamedBufferSubData(gl->ssbo_macro_occ, 0, (GLsizeiptr)macro_word_count * 4, macro_words);
    }
}

void vf_gl_set_lights(vf_gl_state_t *gl, const vf_gpu_light_t *lights, uint32_t light_count, const float ambient_rgb[3]) {
    if (vf_vk_is_active()) {
        vf_vk_set_lights(lights, light_count, ambient_rgb);
        return;
    }
    if (!gl || !gl->initialized) return;
    if (light_count > VF_MAX_GPU_LIGHTS) light_count = VF_MAX_GPU_LIGHTS;
    gl->light_count = light_count;
    if (lights && light_count > 0u) {
        g_gl.NamedBufferSubData(gl->ssbo_lights, 0, (GLsizeiptr)(light_count * sizeof(vf_gpu_light_t)), lights);
    }
    if (ambient_rgb) {
        memcpy(gl->ambient_color, ambient_rgb, 12);
    }
}


void vf_gl_upload_sky_textures(vf_gl_state_t *gl, const uint8_t *sun_rgba32, const uint8_t *moon_rgba32) {
    if (vf_vk_is_active()) {
        vf_vk_upload_sky_textures(sun_rgba32, moon_rgba32);
        return;
    }
    if (!gl || !gl->sun_tex || !gl->moon_tex) return;
    uint8_t proc_sun[32 * 32 * 4];
    uint8_t proc_moon[32 * 32 * 4];
    if (!sun_rgba32) {
        memset(proc_sun, 0, sizeof(proc_sun));
        for (int y = 0; y < 32; ++y) {
            for (int x = 0; x < 32; ++x) {
                int i = (y * 32 + x) * 4;
                int in_core = (x >= 10 && x < 22 && y >= 10 && y < 22);
                int in_halo = (x >= 8 && x < 24 && y >= 8 && y < 24);
                if (in_core) {
                    proc_sun[i+0] = 255; proc_sun[i+1] = 250; proc_sun[i+2] = 210; proc_sun[i+3] = 255;
                } else if (in_halo) {
                    proc_sun[i+0] = 240; proc_sun[i+1] = 180; proc_sun[i+2] = 90;  proc_sun[i+3] = 255;
                }
            }
        }
        sun_rgba32 = proc_sun;
    }
    if (!moon_rgba32) {
        memset(proc_moon, 0, sizeof(proc_moon));
        for (int y = 0; y < 32; ++y) {
            for (int x = 0; x < 32; ++x) {
                int i = (y * 32 + x) * 4;
                if (x >= 11 && x < 21 && y >= 11 && y < 21) {
                    uint8_t c = (((x + y * 3) & 7) == 0) ? 185 : 230;
                    proc_moon[i+0] = c; proc_moon[i+1] = c; proc_moon[i+2] = (uint8_t)(c + 15 > 255 ? 255 : c + 15);
                    proc_moon[i+3] = 255;
                }
            }
        }
        moon_rgba32 = proc_moon;
    }
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    g_gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    g_gl.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    g_gl.PixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    g_gl.PixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    g_gl.TextureSubImage2D(gl->sun_tex,  0, 0, 0, 32, 32, GL_RGBA, GL_UNSIGNED_BYTE, sun_rgba32);
    g_gl.TextureSubImage2D(gl->moon_tex, 0, 0, 0, 32, 32, GL_RGBA, GL_UNSIGNED_BYTE, moon_rgba32);
}

void vf_gl_draw_sky(const vf_gl_state_t *gl,
                    const float view_proj_no_trans[16],
                    const float sun_dir[3], const float sun_tint[3], float sun_alpha,
                    const float moon_dir[3], const float moon_tint[3], float moon_alpha)
{
    if (vf_vk_is_active()) {
        vf_vk_draw_sky(view_proj_no_trans, sun_dir, sun_tint, sun_alpha, moon_dir, moon_tint, moon_alpha);
        return;
    }
    if (!gl || !gl->initialized || !gl->sky_program) return;
    g_gl.Disable(GL_DEPTH_TEST);
    g_gl.DepthMask(GL_FALSE);
    g_gl.Disable(GL_CULL_FACE);
    g_gl.Enable(GL_BLEND);
    g_gl.BlendFunc(GL_SRC_ALPHA, GL_ONE);

    g_gl.UseProgram(gl->sky_program);
    g_gl.BindVertexArray(gl->vao);
    g_gl.UniformMatrix4fv(gl->sky_u_view_proj, 1, GL_FALSE, view_proj_no_trans);
    g_gl.Uniform1i(gl->sky_u_tex, 0);

    if (sun_alpha > 0.01f && sun_dir[1] > -0.25f) {
        float t4[4] = { sun_tint[0], sun_tint[1], sun_tint[2], sun_alpha };
        g_gl.BindTextureUnit(0, gl->sun_tex);
        g_gl.Uniform3fv(gl->sky_u_dir, 1, sun_dir);
        g_gl.Uniform1f(gl->sky_u_size, 18.0f);
        g_gl.Uniform4fv(gl->sky_u_tint, 1, t4);
        g_gl.DrawArrays(GL_TRIANGLES, 0, 6);
    }

    if (moon_alpha > 0.01f && moon_dir[1] > -0.25f) {
        float t4[4] = { moon_tint[0], moon_tint[1], moon_tint[2], moon_alpha };
        g_gl.BindTextureUnit(0, gl->moon_tex);
        g_gl.Uniform3fv(gl->sky_u_dir, 1, moon_dir);
        g_gl.Uniform1f(gl->sky_u_size, 13.0f);
        g_gl.Uniform4fv(gl->sky_u_tint, 1, t4);
        g_gl.DrawArrays(GL_TRIANGLES, 0, 6);
    }

    g_gl.BindVertexArray(0);
    g_gl.UseProgram(0);
    g_gl.Disable(GL_BLEND);
    g_gl.Enable(GL_CULL_FACE);
    g_gl.DepthMask(GL_TRUE);
    g_gl.Enable(GL_DEPTH_TEST);
}

void vf_gl_draw_solid(const vf_gl_state_t *gl,
                      const vf_draw_indirect_cmd_t *cmds,
                      uint32_t cmd_count,
                      const float view_proj_4x4[16],
                      const float cam_pos[3],
                      const float flash_pos[3],
                      const float flash_dir[3],
                      const float fog_color[3],
                      float fog_end)
{
    (void)flash_pos; (void)flash_dir;
    if (vf_vk_is_active()) {
        vf_vk_draw_solid(cmds, cmd_count, view_proj_4x4, cam_pos, fog_color, fog_end);
        return;
    }
    if (!gl->initialized || cmd_count == 0) return;

    g_gl.NamedBufferSubData(gl->indirect_buf, 0, (GLsizeiptr)cmd_count * 16, cmds);

    g_gl.UseProgram(gl->program);
    g_gl.UniformMatrix4fv(gl->u_view_proj, 1, GL_FALSE, view_proj_4x4);
    g_gl.Uniform3fv(gl->u_cam_pos, 1, cam_pos);
    g_gl.Uniform3fv(gl->u_fog_color, 1, fog_color);
    g_gl.Uniform1f(gl->u_fog_end, fog_end);
    g_gl.Uniform3iv(gl->u_occ_origin, 1, gl->occ_origin);
    g_gl.Uniform1ui(gl->u_light_count, gl->light_count);
    g_gl.Uniform3fv(gl->u_ambient, 1, gl->ambient_color);
    g_gl.Uniform1ui(gl->u_frame_index, gl->frame_index);

    if (g_gl.BindSampler) g_gl.BindSampler(0, 0);
    g_gl.BindTextureUnit(0, gl->tex_array);
    g_gl.Uniform1i(gl->u_tex_array, 0);

    g_gl.BindVertexArray(gl->vao);
    g_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, gl->ssbo_faces);
    g_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, gl->ssbo_origins);
    g_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, gl->ssbo_occ);
    g_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, gl->ssbo_macro_occ);
    g_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, gl->ssbo_lights);
    g_gl.BindBuffer(GL_DRAW_INDIRECT_BUFFER, gl->indirect_buf);

    g_gl.MultiDrawArraysIndirect(GL_TRIANGLES, NULL, (GLsizei)cmd_count, 0);
    g_gl.BindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    g_gl.BindVertexArray(0);
    g_gl.UseProgram(0);
}

void vf_gl_draw_dynamic(const vf_gl_state_t *gl,
                        const vf_dyn_instance_t *instances,
                        uint32_t instance_count,
                        const float view_proj_4x4[16],
                        const float cam_pos[3],
                        const float fog_color[3],
                        float fog_end)
{
    if (vf_vk_is_active()) {
        vf_vk_draw_dynamic(instances, instance_count, view_proj_4x4, cam_pos, fog_color, fog_end);
        return;
    }
    if (!gl || !gl->initialized || !instances || instance_count == 0) return;
    if (instance_count > 4096u) instance_count = 4096u;

    g_gl.NamedBufferSubData(gl->ssbo_dyn, 0, (GLsizeiptr)(instance_count * sizeof(vf_dyn_instance_t)), instances);

    g_gl.UseProgram(gl->dyn_program);
    g_gl.UniformMatrix4fv(gl->dyn_u_view_proj, 1, GL_FALSE, view_proj_4x4);
    g_gl.Uniform3fv(gl->dyn_u_cam_pos, 1, cam_pos);
    g_gl.Uniform3fv(gl->dyn_u_fog_color, 1, fog_color);
    g_gl.Uniform1f(gl->dyn_u_fog_end, fog_end);
    g_gl.Uniform3iv(gl->dyn_u_occ_origin, 1, gl->occ_origin);
    g_gl.Uniform1ui(gl->dyn_u_light_count, gl->light_count);
    g_gl.Uniform3fv(gl->dyn_u_ambient, 1, gl->ambient_color);
    g_gl.Uniform1ui(gl->dyn_u_frame_index, gl->frame_index);

    g_gl.BindTextureUnit(0, gl->tex_array);
    g_gl.Uniform1i(gl->dyn_u_tex_array, 0);

    g_gl.BindVertexArray(gl->vao);
    g_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, gl->ssbo_occ);
    g_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, gl->ssbo_dyn);
    g_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, gl->ssbo_macro_occ);
    g_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, gl->ssbo_lights);

    g_gl.DrawArraysInstanced(GL_TRIANGLES, 0, 144, (GLsizei)instance_count);

    g_gl.BindVertexArray(0);
    g_gl.UseProgram(0);
}

static void ensure_scene_fbos(vf_gl_state_t *gl, int fb_w, int fb_h) {
    if (gl->scene_w == fb_w && gl->scene_h == fb_h && gl->scene_fbo != 0) return;

    if (gl->scene_fbo)       g_gl.DeleteFramebuffers(1, &gl->scene_fbo);
    if (gl->scene_color_tex) g_gl.DeleteTextures(1, &gl->scene_color_tex);
    if (gl->scene_depth_rbo) g_gl.DeleteRenderbuffers(1, &gl->scene_depth_rbo);
    for (int i = 0; i < 4; ++i) {
        if (gl->kawase_fbo[i]) g_gl.DeleteFramebuffers(1, &gl->kawase_fbo[i]);
        if (gl->kawase_tex[i]) g_gl.DeleteTextures(1, &gl->kawase_tex[i]);
        gl->kawase_fbo[i] = 0;
        gl->kawase_tex[i] = 0;
    }

    g_gl.CreateTextures(GL_TEXTURE_2D, 1, &gl->scene_color_tex);
    g_gl.TextureStorage2D(gl->scene_color_tex, 1, GL_R11F_G11F_B10F, fb_w, fb_h);
    g_gl.TextureParameteri(gl->scene_color_tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    g_gl.TextureParameteri(gl->scene_color_tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    g_gl.TextureParameteri(gl->scene_color_tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g_gl.TextureParameteri(gl->scene_color_tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    g_gl.CreateRenderbuffers(1, &gl->scene_depth_rbo);
    g_gl.NamedRenderbufferStorage(gl->scene_depth_rbo, GL_DEPTH24_STENCIL8, fb_w, fb_h);

    g_gl.CreateFramebuffers(1, &gl->scene_fbo);
    g_gl.NamedFramebufferTexture(gl->scene_fbo, GL_COLOR_ATTACHMENT0, gl->scene_color_tex, 0);
    g_gl.NamedFramebufferRenderbuffer(gl->scene_fbo, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gl->scene_depth_rbo);

    int mw = fb_w, mh = fb_h;
    for (int i = 0; i < 4; ++i) {
        mw = (mw > 2) ? (mw >> 1) : 1;
        mh = (mh > 2) ? (mh >> 1) : 1;
        g_gl.CreateTextures(GL_TEXTURE_2D, 1, &gl->kawase_tex[i]);
        g_gl.TextureStorage2D(gl->kawase_tex[i], 1, GL_R11F_G11F_B10F, mw, mh);
        g_gl.TextureParameteri(gl->kawase_tex[i], GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        g_gl.TextureParameteri(gl->kawase_tex[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        g_gl.TextureParameteri(gl->kawase_tex[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        g_gl.TextureParameteri(gl->kawase_tex[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        g_gl.CreateFramebuffers(1, &gl->kawase_fbo[i]);
        g_gl.NamedFramebufferTexture(gl->kawase_fbo[i], GL_COLOR_ATTACHMENT0, gl->kawase_tex[i], 0);
    }

    gl->scene_w = fb_w;
    gl->scene_h = fb_h;
}

void vf_gl_begin_scene(vf_gl_state_t *gl, int fb_w, int fb_h, const float clear_rgb[3]) {
    if (vf_vk_is_active()) {
        (void)gl;
        vf_vk_begin_world_frame(fb_w, fb_h, clear_rgb);
        return;
    }
    if (!gl || !gl->initialized || fb_w <= 0 || fb_h <= 0) return;
    ensure_scene_fbos(gl, fb_w, fb_h);
    if (g_gl.ClipControl) g_gl.ClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
    if (g_gl.DepthRange)  g_gl.DepthRange(0.0, 1.0);
    if (g_gl.ClearDepth)  g_gl.ClearDepth(1.0);
    if (g_gl.BindSampler) { g_gl.BindSampler(0, 0); g_gl.BindSampler(1, 0); }
    g_gl.Disable(GL_SCISSOR_TEST);
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, gl->scene_fbo);
    g_gl.Viewport(0, 0, fb_w, fb_h);
    g_gl.ClearColor(clear_rgb[0], clear_rgb[1], clear_rgb[2], 1.0f);
    g_gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void vf_gl_end_scene_and_present(vf_gl_state_t *gl, int fb_w, int fb_h, float blur_amount) {
    if (vf_vk_is_active()) {
        (void)gl; (void)fb_w; (void)fb_h; (void)blur_amount;
        return;
    }
    if (!gl || !gl->initialized || !gl->post_program || fb_w <= 0 || fb_h <= 0) return;

    g_gl.Disable(GL_DEPTH_TEST);
    g_gl.Disable(GL_CULL_FACE);
    g_gl.Disable(GL_BLEND);
    g_gl.UseProgram(gl->post_program);
    g_gl.BindVertexArray(gl->vao);

    if (blur_amount > 0.005f) {
        int widths[4], heights[4];
        int mw = fb_w, mh = fb_h;
        for (int i = 0; i < 4; ++i) {
            mw = (mw > 2) ? (mw >> 1) : 1;
            mh = (mh > 2) ? (mh >> 1) : 1;
            widths[i] = mw; heights[i] = mh;
        }

        /* Downsample: scene -> mip0 -> mip1 -> mip2 */
        g_gl.Uniform1i(gl->post_u_mode, 0);
        g_gl.Uniform1i(gl->post_u_tex, 0);
        uint32_t src_tex = gl->scene_color_tex;
        int src_w = fb_w, src_h = fb_h;
        for (int i = 0; i < 3; ++i) {
            g_gl.BindFramebuffer(GL_FRAMEBUFFER, gl->kawase_fbo[i]);
            g_gl.Viewport(0, 0, widths[i], heights[i]);
            g_gl.BindTextureUnit(0, src_tex);
            g_gl.Uniform2f(gl->post_u_texel, 1.0f / (float)src_w, 1.0f / (float)src_h);
            g_gl.DrawArrays(GL_TRIANGLES, 0, 3);
            src_tex = gl->kawase_tex[i];
            src_w = widths[i]; src_h = heights[i];
        }

        /* Upsample: mip2 -> mip1 -> mip0 */
        g_gl.Uniform1i(gl->post_u_mode, 1);
        for (int i = 2; i >= 1; --i) {
            g_gl.BindFramebuffer(GL_FRAMEBUFFER, gl->kawase_fbo[i - 1]);
            g_gl.Viewport(0, 0, widths[i - 1], heights[i - 1]);
            g_gl.BindTextureUnit(0, gl->kawase_tex[i]);
            g_gl.Uniform2f(gl->post_u_texel, 1.0f / (float)widths[i], 1.0f / (float)heights[i]);
            g_gl.DrawArrays(GL_TRIANGLES, 0, 3);
        }
    }

    /* Final composite to default backbuffer FBO 0 */
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    g_gl.Viewport(0, 0, fb_w, fb_h);
    g_gl.Uniform1i(gl->post_u_mode, 2);
    g_gl.Uniform1i(gl->post_u_tex, 0);
    g_gl.Uniform1i(gl->post_u_blur_tex, 1);
    g_gl.Uniform1f(gl->post_u_blur_mix, blur_amount);
    g_gl.BindTextureUnit(0, gl->scene_color_tex);
    g_gl.BindTextureUnit(1, gl->kawase_tex[0]);
    g_gl.DrawArrays(GL_TRIANGLES, 0, 3);

    g_gl.BindVertexArray(0);
    g_gl.UseProgram(0);
    g_gl.Enable(GL_DEPTH_TEST);
    g_gl.Enable(GL_CULL_FACE);
}

void vf_gl_draw_block_outline(const vf_gl_state_t *gl, const float vp[16], const float cam[3],
                              int32_t bx, int32_t by, int32_t bz)
{
    if (vf_vk_is_active()) {
        vf_vk_draw_outline(vp, cam, bx, by, bz);
        return;
    }
    if (!gl || !gl->initialized || !gl->outline_program) return;
    float bpos[3] = { (float)bx, (float)by, (float)bz };
    g_gl.Enable(GL_BLEND);
    g_gl.BlendFunc(GL_SRC_ALPHA, 0x0303); /* GL_ONE_MINUS_SRC_ALPHA */
    g_gl.UseProgram(gl->outline_program);
    g_gl.UniformMatrix4fv(gl->out_u_view_proj, 1, GL_FALSE, vp);
    g_gl.Uniform3fv(gl->out_u_cam_pos, 1, cam);
    g_gl.Uniform3fv(gl->out_u_blk_pos, 1, bpos);
    g_gl.BindVertexArray(gl->vao);
    g_gl.DrawArrays(GL_LINES, 0, 24);
    g_gl.BindVertexArray(0);
    g_gl.UseProgram(0);
    g_gl.Disable(GL_BLEND);
}

void vf_gl_upload_footprints(const uint16_t *rgba16f_64x64) {
    if (vf_vk_is_active()) {
        vf_vk_upload_footprints(rgba16f_64x64);
    }
}

void vf_gl_draw_flora(const vf_gl_state_t *gl,
                      const void *flora_insts,
                      uint32_t flora_count,
                      const float wind_time[4],
                      const float benders16[64],
                      const float view_proj_4x4[16],
                      const float cam_pos[3],
                      const float fog_color[3],
                      float fog_end)
{
    (void)gl;
    if (vf_vk_is_active()) {
        vf_vk_draw_flora(flora_insts, flora_count, wind_time, benders16,
                         view_proj_4x4, cam_pos, fog_color, fog_end);
    }
}
