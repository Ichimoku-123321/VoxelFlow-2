#define _POSIX_C_SOURCE 200809L
#include "vf_ui.h"
#include "vf_vk_backend.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(vf_ui_quad_t) == 48, "vf_ui_quad_t must be 48 bytes for std430");

#if defined(_WIN32)
#  include <windows.h>
#  define VF_APIENTRY __stdcall
#else
#  include <dlfcn.h>
#  define VF_APIENTRY
#endif

typedef unsigned int   GLenum;
typedef unsigned int   GLuint;
typedef int            GLint;
typedef int            GLsizei;
typedef ptrdiff_t      GLsizeiptr;
typedef ptrdiff_t      GLintptr;
typedef unsigned int   GLbitfield;
typedef char           GLchar;

#define GL_TRIANGLES             0x0004
#define GL_DEPTH_TEST            0x0B71
#define GL_CULL_FACE             0x0B44
#define GL_BLEND                 0x0BE2
#define GL_SRC_ALPHA             0x0302
#define GL_ONE_MINUS_SRC_ALPHA   0x0303
#define GL_SCISSOR_TEST          0x0C11
#define GL_VERTEX_SHADER         0x8B31
#define GL_FRAGMENT_SHADER       0x8B30
#define GL_COMPILE_STATUS        0x8B81
#define GL_LINK_STATUS           0x8B82
#define GL_DYNAMIC_STORAGE_BIT   0x0100
#define GL_SHADER_STORAGE_BUFFER 0x90D2
#define GL_UNIFORM_BUFFER        0x8A11
#define GL_TEXTURE_2D_ARRAY      0x8C1A
#define GL_RGBA8                 0x8058
#define GL_RGBA                  0x1908
#define GL_UNSIGNED_BYTE         0x1401
#define GL_TEXTURE_MIN_FILTER    0x2801
#define GL_TEXTURE_MAG_FILTER    0x2800
#define GL_TEXTURE_WRAP_S        0x2802
#define GL_TEXTURE_WRAP_T        0x2803
#define GL_NEAREST               0x2600
#define GL_FRAMEBUFFER           0x8D40
#define GL_LOWER_LEFT            0x8CA1
#define GL_NEGATIVE_ONE_TO_ONE   0x935E
#define GL_REPEAT                0x2901
#define GL_UNPACK_ALIGNMENT      0x0CF5
#define GL_UNPACK_ROW_LENGTH     0x0CF2
#define GL_UNPACK_SKIP_ROWS      0x0CF3
#define GL_UNPACK_SKIP_PIXELS    0x0CF4
#define GL_PIXEL_UNPACK_BUFFER   0x88EC

typedef void   (VF_APIENTRY *PFN_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void   (VF_APIENTRY *PFN_glDisable)(GLenum);
typedef void   (VF_APIENTRY *PFN_glEnable)(GLenum);
typedef void   (VF_APIENTRY *PFN_glBlendFunc)(GLenum, GLenum);
typedef void   (VF_APIENTRY *PFN_glCreateBuffers)(GLsizei, GLuint *);
typedef void   (VF_APIENTRY *PFN_glNamedBufferStorage)(GLuint, GLsizeiptr, const void *, GLbitfield);
typedef void   (VF_APIENTRY *PFN_glNamedBufferSubData)(GLuint, GLintptr, GLsizeiptr, const void *);
typedef void   (VF_APIENTRY *PFN_glDeleteBuffers)(GLsizei, const GLuint *);
typedef void   (VF_APIENTRY *PFN_glBindBufferBase)(GLenum, GLuint, GLuint);
typedef void   (VF_APIENTRY *PFN_glCreateVertexArrays)(GLsizei, GLuint *);
typedef void   (VF_APIENTRY *PFN_glBindVertexArray)(GLuint);
typedef void   (VF_APIENTRY *PFN_glDeleteVertexArrays)(GLsizei, const GLuint *);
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
typedef void   (VF_APIENTRY *PFN_glUniform2f)(GLint, float, float);
typedef void   (VF_APIENTRY *PFN_glDrawArrays)(GLenum, GLint, GLsizei);
typedef void   (VF_APIENTRY *PFN_glCreateTextures)(GLenum, GLsizei, GLuint *);
typedef void   (VF_APIENTRY *PFN_glTextureStorage3D)(GLuint, GLsizei, GLenum, GLsizei, GLsizei, GLsizei);
typedef void   (VF_APIENTRY *PFN_glTextureSubImage3D)(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void *);
typedef void   (VF_APIENTRY *PFN_glTextureParameteri)(GLuint, GLenum, GLint);
typedef void   (VF_APIENTRY *PFN_glBindTextureUnit)(GLuint, GLuint);
typedef void   (VF_APIENTRY *PFN_glDeleteTextures)(GLsizei, const GLuint *);
typedef void   (VF_APIENTRY *PFN_glPixelStorei)(GLenum, GLint);
typedef void   (VF_APIENTRY *PFN_glBindBuffer)(GLenum, GLuint);
typedef void   (VF_APIENTRY *PFN_glUniform1i)(GLint, GLint);
typedef void   (VF_APIENTRY *PFN_glBindSampler)(GLuint, GLuint);
typedef void   (VF_APIENTRY *PFN_glBindFramebuffer)(GLenum, GLuint);
typedef void   (VF_APIENTRY *PFN_glClipControl)(GLenum, GLenum);
typedef GLenum (VF_APIENTRY *PFN_glGetError)(void);

static struct {
    PFN_glViewport           Viewport;
    PFN_glDisable            Disable;
    PFN_glEnable             Enable;
    PFN_glBlendFunc          BlendFunc;
    PFN_glCreateBuffers      CreateBuffers;
    PFN_glNamedBufferStorage NamedBufferStorage;
    PFN_glNamedBufferSubData NamedBufferSubData;
    PFN_glDeleteBuffers      DeleteBuffers;
    PFN_glBindBufferBase     BindBufferBase;
    PFN_glCreateVertexArrays CreateVertexArrays;
    PFN_glBindVertexArray    BindVertexArray;
    PFN_glDeleteVertexArrays DeleteVertexArrays;
    PFN_glCreateShader       CreateShader;
    PFN_glShaderSource       ShaderSource;
    PFN_glCompileShader      CompileShader;
    PFN_glGetShaderiv        GetShaderiv;
    PFN_glGetShaderInfoLog   GetShaderInfoLog;
    PFN_glDeleteShader       DeleteShader;
    PFN_glCreateProgram      CreateProgram;
    PFN_glAttachShader       AttachShader;
    PFN_glLinkProgram        LinkProgram;
    PFN_glGetProgramiv       GetProgramiv;
    PFN_glGetProgramInfoLog  GetProgramInfoLog;
    PFN_glDeleteProgram      DeleteProgram;
    PFN_glUseProgram         UseProgram;
    PFN_glGetUniformLocation GetUniformLocation;
    PFN_glUniform2f          Uniform2f;
    PFN_glDrawArrays         DrawArrays;
    PFN_glCreateTextures     CreateTextures;
    PFN_glTextureStorage3D   TextureStorage3D;
    PFN_glTextureSubImage3D  TextureSubImage3D;
    PFN_glTextureParameteri  TextureParameteri;
    PFN_glBindTextureUnit    BindTextureUnit;
    PFN_glDeleteTextures     DeleteTextures;
    PFN_glPixelStorei        PixelStorei;
    PFN_glBindBuffer         BindBuffer;
    PFN_glUniform1i          Uniform1i;
    PFN_glBindSampler        BindSampler;
    PFN_glBindFramebuffer    BindFramebuffer;
    PFN_glClipControl        ClipControl;
    PFN_glGetError           GetError;
    int                      loaded;
} u_gl;

static void *ui_gl_proc(const char *name) {
#if defined(_WIN32)
    return (void *)wglGetProcAddress(name);
#else
    typedef void *(*PFN_glfwGetProcAddress)(const char *);
    static PFN_glfwGetProcAddress p_glfw = NULL;
    static void *s_libgl = NULL;
    if (!p_glfw) {
        void *h = dlopen(NULL, RTLD_LAZY);
        if (h) {
            void *sym = dlsym(h, "glfwGetProcAddress");
            memcpy(&p_glfw, &sym, sizeof(sym));
        }
    }
    if (p_glfw) {
        void *p = p_glfw(name);
        if (p) return p;
    }
    if (!s_libgl) s_libgl = dlopen("libGL.so.1", RTLD_LAZY);
    return s_libgl ? dlsym(s_libgl, name) : NULL;
#endif
}

#define U_LOAD(field, sym) do { \
    void *fp = ui_gl_proc(sym); \
    if (!fp) return -1; \
    memcpy(&u_gl.field, &fp, sizeof(fp)); \
} while (0)

/* ============================================================================
 * GLSL 460 UI Shader (1-Draw-Call SDF Rounded Box + Border + clip_rects[64])
 * ============================================================================ */

static const char *UI_VS =
"#version 460 core\n"
"struct UiQuad {\n"
"    vec4 rect;\n"
"    uint col_rgba;\n"
"    uint border_rgba;\n"
"    float radius;\n"
"    float border_px;\n"
"    uint clip_id;\n"
"    uint flags;\n"
"    uint _pad0;\n"
"    uint _pad1;\n"
"};\n"
"layout(std430, binding = 0) readonly buffer UiQuads { UiQuad g_quads[]; };\n"
"uniform vec2 u_FbSize;\n"
"out vec2 v_LocalPx;\n"
"out vec2 v_SizePx;\n"
"out vec4 v_Col;\n"
"out vec4 v_BorderCol;\n"
"out float v_Radius;\n"
"out float v_BorderPx;\n"
"flat out uint v_ClipId;\n"
"flat out uint v_Flags;\n"
"const vec2 CORNERS[6] = vec2[6](\n"
"    vec2(0,0), vec2(1,0), vec2(1,1),\n"
"    vec2(0,0), vec2(1,1), vec2(0,1)\n"
");\n"
"vec4 unpack_rgba(uint c) {\n"
"    return vec4(float(c & 255u), float((c >> 8u) & 255u), float((c >> 16u) & 255u), float((c >> 24u) & 255u)) / 255.0;\n"
"}\n"
"void main() {\n"
"    uint qid = uint(gl_VertexID) / 6u;\n"
"    uint cid = uint(gl_VertexID) % 6u;\n"
"    UiQuad q = g_quads[qid];\n"
"    vec2 c = CORNERS[cid];\n"
"    vec2 px = q.rect.xy + c * q.rect.zw;\n"
"    vec2 ndc = (px / u_FbSize) * 2.0 - 1.0;\n"
"    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);\n"
"    v_LocalPx   = c * q.rect.zw;\n"
"    v_SizePx    = q.rect.zw;\n"
"    v_Col       = unpack_rgba(q.col_rgba);\n"
"    v_BorderCol = unpack_rgba(q.border_rgba);\n"
"    v_Radius    = q.radius;\n"
"    v_BorderPx  = q.border_px;\n"
"    v_ClipId    = q.clip_id;\n"
"    v_Flags     = q.flags;\n"
"}\n";

static const char *UI_FS =
"#version 460 core\n"
"layout(std140, binding = 1) uniform UiClips { vec4 u_Clips[64]; };\n"
"uniform sampler2DArray u_UiTexArray;\n"
"uniform sampler2D u_SceneTex;\n"
"uniform vec2 u_FbSizeFs;\n"
"uniform int u_HasSceneTex;\n"
"in vec2 v_LocalPx;\n"
"in vec2 v_SizePx;\n"
"in vec4 v_Col;\n"
"in vec4 v_BorderCol;\n"
"in float v_Radius;\n"
"in float v_BorderPx;\n"
"flat in uint v_ClipId;\n"
"flat in uint v_Flags;\n"
"out vec4 FragColor;\n"
"float sd_rounded_box(vec2 p, vec2 b, float r) {\n"
"    vec2 q = abs(p) - b + vec2(r);\n"
"    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;\n"
"}\n"
"vec3 hsv2rgb(vec3 c) {\n"
"    vec4 K = vec4(1.0, 2.0/3.0, 1.0/3.0, 3.0);\n"
"    vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);\n"
"    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);\n"
"}\n"
"void main() {\n"
"    if (v_ClipId > 0u) {\n"
"        vec4 cl = u_Clips[v_ClipId];\n"
"        if (gl_FragCoord.x < cl.x || gl_FragCoord.y < cl.y || gl_FragCoord.x > cl.z || gl_FragCoord.y > cl.w) discard;\n"
"    }\n"
"    if (v_Flags == 2u) {\n"
"        vec2 uv = (v_LocalPx / v_SizePx) * 2.0 - 1.0;\n"
"        uv.y = -uv.y;\n"
"        float r = length(uv);\n"
"        float hue_cur = v_Col.r;\n"
"        float sat_cur = v_Col.g;\n"
"        float val_cur = v_Col.b;\n"
"        if (r >= 0.65 && r <= 0.99) {\n"
"            float ang = atan(uv.y, uv.x);\n"
"            float h = fract(ang / 6.2831853);\n"
"            vec3 rgb = hsv2rgb(vec3(h, 1.0, 1.0));\n"
"            float aa_ring = smoothstep(0.65, 0.68, r) * (1.0 - smoothstep(0.96, 0.99, r));\n"
"            float ha = hue_cur * 6.2831853;\n"
"            vec2 hp = vec2(cos(ha), sin(ha)) * 0.82;\n"
"            float hd = length(uv - hp);\n"
"            if (hd < 0.09 && hd > 0.055) rgb = vec3(1.0);\n"
"            FragColor = vec4(rgb, aa_ring);\n"
"            return;\n"
"        }\n"
"        float dm = abs(uv.x) + abs(uv.y);\n"
"        if (dm <= 0.58) {\n"
"            float u = (uv.x + uv.y) / 1.12 + 0.5;\n"
"            float v = (uv.y - uv.x) / 1.12 + 0.5;\n"
"            float s = clamp(u, 0.0, 1.0);\n"
"            float val = clamp(v, 0.0, 1.0);\n"
"            vec3 rgb = hsv2rgb(vec3(hue_cur, s, val));\n"
"            float aa_d = 1.0 - smoothstep(0.54, 0.58, dm);\n"
"            vec2 mp = vec2((sat_cur - val_cur) * 0.56, (sat_cur + val_cur - 1.0) * 0.56);\n"
"            float md = length(uv - mp);\n"
"            if (md < 0.075 && md > 0.045) rgb = vec3(1.0);\n"
"            FragColor = vec4(rgb, aa_d);\n"
"            return;\n"
"        }\n"
"        discard;\n"
"    }\n"
"    if (v_Flags == 6u) {\n"
"        vec3 dcol = texture(u_UiTexArray, vec3(v_LocalPx / 64.0, 1.0)).rgb;\n"
"        FragColor = vec4(dcol * v_Col.rgb, v_Col.a);\n"
"        return;\n"
"    }\n"
"    if (v_Flags == 7u) {\n"
"        vec4 ic = texture(u_UiTexArray, vec3(v_LocalPx / v_SizePx, v_Radius));\n"
"        if (ic.a < 0.05) discard;\n"
"        FragColor = ic * v_Col;\n"
"        return;\n"
"    }\n"
"    if (v_Flags == 8u) {\n"
"        if (u_HasSceneTex != 0) {\n"
"            vec3 bg = clamp(texture(u_SceneTex, gl_FragCoord.xy / u_FbSizeFs).rgb, 0.0, 1.0);\n"
"            vec3 inv = vec3(1.0) - bg;\n"
"            float luma = dot(bg, vec3(0.299, 0.587, 0.114));\n"
"            vec3 res = (luma > 0.55) ? mix(inv, v_Col.rgb * 0.25, 0.25) : mix(v_Col.rgb, inv, 0.35);\n"
"            FragColor = vec4(res, v_Col.a);\n"
"        } else {\n"
"            FragColor = v_Col;\n"
"        }\n"
"        return;\n"
"    }\n"
"    if (v_Flags == 4u || v_Flags == 5u) {\n"
"        float dl = v_LocalPx.x, dt = v_LocalPx.y;\n"
"        float dr = v_SizePx.x - v_LocalPx.x, db = v_SizePx.y - v_LocalPx.y;\n"
"        float dmin = min(min(dl, dt), min(dr, db));\n"
"        bool tl = (dt <= dr && dt < db && dt <= dl) || (dl < dr && dl <= db && dl < dt);\n"
"        float bw = clamp(v_BorderPx, 1.5, 4.0);\n"
"        if (v_Flags == 4u) {\n"
"            if (dmin < 1.0) { FragColor = vec4(v_BorderCol.rgb * 0.35, 1.0); return; }\n"
"            if (dmin < 1.0 + bw) {\n"
"                vec3 c = tl ? v_BorderCol.rgb * 0.45 : mix(v_BorderCol.rgb, vec3(1.0), 0.35);\n"
"                FragColor = vec4(c, 1.0); return;\n"
"            }\n"
"            FragColor = v_Col; return;\n"
"        } else {\n"
"            float fw = bw + 2.0;\n"
"            if (dmin < 1.0) { FragColor = vec4(v_BorderCol.rgb * 0.25, 1.0); return; }\n"
"            if (dmin < 1.0 + fw) {\n"
"                vec3 c = tl ? mix(v_BorderCol.rgb, vec3(1.0), 0.45) : v_BorderCol.rgb * 0.60;\n"
"                FragColor = vec4(c, 1.0); return;\n"
"            }\n"
"            FragColor = v_Col; return;\n"
"        }\n"
"    }\n"
"    if (v_Radius <= 0.01 && v_BorderPx <= 0.01 && v_Flags != 3u) {\n"
"        FragColor = v_Col;\n"
"        return;\n"
"    }\n"
"    vec2 half_sz = v_SizePx * 0.5;\n"
"    float r = min(v_Radius, min(half_sz.x, half_sz.y));\n"
"    float d = sd_rounded_box(v_LocalPx - half_sz, half_sz, r);\n"
"    float aa = 1.0;\n"
"    float alpha_outer = 1.0 - smoothstep(-aa, aa, d);\n"
"    if (alpha_outer < 0.005) discard;\n"
"    vec4 out_col = v_Col;\n"
"    if (v_Flags == 3u) {\n"
"        float dl = v_LocalPx.x, dt = v_LocalPx.y;\n"
"        float dr = v_SizePx.x - v_LocalPx.x, db = v_SizePx.y - v_LocalPx.y;\n"
"        float in_d = d + v_BorderPx;\n"
"        if (in_d > -3.0 && in_d <= 0.0) {\n"
"            bool tl = (dt <= dr && dt < db && dt <= dl) || (dl < dr && dl <= db && dl < dt);\n"
"            out_col.rgb = tl ? mix(out_col.rgb, vec3(1.0), 0.28) : out_col.rgb * 0.62;\n"
"        }\n"
"    }\n"
"    if (v_BorderPx > 0.01) {\n"
"        float b_mask = smoothstep(-v_BorderPx - aa, -v_BorderPx + aa, d);\n"
"        out_col = mix(out_col, v_BorderCol, b_mask);\n"
"    }\n"
"    FragColor = vec4(out_col.rgb, out_col.a * alpha_outer);\n"
"}\n";

/* ============================================================================
 * Engine State: 3 Layer Buckets, Clip Stack, Open-Addressing Animation Table
 * ============================================================================ */

typedef struct ui_anim_slot {
    uint64_t id;
    float    hover_t;
    float    press_t;
    float    value_t;
    uint32_t last_frame;
    uint8_t  occupied;
} ui_anim_slot_t;

static struct {
    vf_ui_quad_t   buckets[VF_UI_LAYER_COUNT][VF_UI_BUCKET_CAP];
    uint32_t       bucket_cnt[VF_UI_LAYER_COUNT];
    float          clip_rects[VF_UI_MAX_CLIPS][4]; /* GL bottom-left: x0, y0, x1, y1 */
    uint16_t       clip_cnt;
    uint16_t       clip_stack[16];
    int            clip_sp;
    ui_anim_slot_t anims[VF_UI_STATE_CAP];
    uint64_t       active_drag_id;
    uint32_t       frame_id;
    int            fb_w, fb_h;
    float          mx, my;
    int            mouse_down;
    int            prev_down;
    int            clicked;
    float          scroll_dy;
    float          dt;

    GLuint         vao;
    GLuint         ssbo;
    GLuint         ubo_clips;
    GLuint         prog;
    GLuint         dirt_tex;
    GLuint         scene_tex;
    GLint          u_fb_size;
    GLint          u_fb_size_fs;
    GLint          u_dirt_tex;
    GLint          u_scene_tex;
    GLint          u_has_scene_tex;
    int            inited;
} g_ui;

static GLuint ui_compile(GLenum type, const char *src) {
    GLuint sh = u_gl.CreateShader(type);
    u_gl.ShaderSource(sh, 1, &src, NULL);
    u_gl.CompileShader(sh);
    GLint ok = 0;
    u_gl.GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        u_gl.GetShaderInfoLog(sh, sizeof(log), NULL, log);
        printf("[VoxelFlow][UI] Shader error: %s\n", log);
        u_gl.DeleteShader(sh);
        return 0;
    }
    return sh;
}

int vf_ui_init(void) {
    if (g_ui.inited) return 0;
    if (vf_vk_is_active()) {
        g_ui.inited = 1;
        return 0;
    }
    if (!u_gl.loaded) {
        U_LOAD(Viewport, "glViewport");
        U_LOAD(Disable, "glDisable");
        U_LOAD(Enable, "glEnable");
        U_LOAD(BlendFunc, "glBlendFunc");
        U_LOAD(CreateBuffers, "glCreateBuffers");
        U_LOAD(NamedBufferStorage, "glNamedBufferStorage");
        U_LOAD(NamedBufferSubData, "glNamedBufferSubData");
        U_LOAD(DeleteBuffers, "glDeleteBuffers");
        U_LOAD(BindBufferBase, "glBindBufferBase");
        U_LOAD(CreateVertexArrays, "glCreateVertexArrays");
        U_LOAD(BindVertexArray, "glBindVertexArray");
        U_LOAD(DeleteVertexArrays, "glDeleteVertexArrays");
        U_LOAD(CreateShader, "glCreateShader");
        U_LOAD(ShaderSource, "glShaderSource");
        U_LOAD(CompileShader, "glCompileShader");
        U_LOAD(GetShaderiv, "glGetShaderiv");
        U_LOAD(GetShaderInfoLog, "glGetShaderInfoLog");
        U_LOAD(DeleteShader, "glDeleteShader");
        U_LOAD(CreateProgram, "glCreateProgram");
        U_LOAD(AttachShader, "glAttachShader");
        U_LOAD(LinkProgram, "glLinkProgram");
        U_LOAD(GetProgramiv, "glGetProgramiv");
        U_LOAD(GetProgramInfoLog, "glGetProgramInfoLog");
        U_LOAD(DeleteProgram, "glDeleteProgram");
        U_LOAD(UseProgram, "glUseProgram");
        U_LOAD(GetUniformLocation, "glGetUniformLocation");
        U_LOAD(Uniform2f, "glUniform2f");
        U_LOAD(DrawArrays, "glDrawArrays");
        U_LOAD(CreateTextures, "glCreateTextures");
        U_LOAD(TextureStorage3D, "glTextureStorage3D");
        U_LOAD(TextureSubImage3D, "glTextureSubImage3D");
        U_LOAD(TextureParameteri, "glTextureParameteri");
        U_LOAD(BindTextureUnit, "glBindTextureUnit");
        U_LOAD(DeleteTextures, "glDeleteTextures");
        U_LOAD(PixelStorei, "glPixelStorei");
        U_LOAD(BindBuffer, "glBindBuffer");
        U_LOAD(Uniform1i, "glUniform1i");
        u_gl.BindSampler     = (PFN_glBindSampler)ui_gl_proc("glBindSampler");
        u_gl.BindFramebuffer = (PFN_glBindFramebuffer)ui_gl_proc("glBindFramebuffer");
        u_gl.ClipControl     = (PFN_glClipControl)ui_gl_proc("glClipControl");
        u_gl.GetError        = (PFN_glGetError)ui_gl_proc("glGetError");
        u_gl.loaded = 1;
    }

    GLuint vs = ui_compile(GL_VERTEX_SHADER, UI_VS);
    GLuint fs = ui_compile(GL_FRAGMENT_SHADER, UI_FS);
    if (!vs || !fs) return -1;

    g_ui.prog = u_gl.CreateProgram();
    u_gl.AttachShader(g_ui.prog, vs);
    u_gl.AttachShader(g_ui.prog, fs);
    u_gl.LinkProgram(g_ui.prog);
    u_gl.DeleteShader(vs);
    u_gl.DeleteShader(fs);

    GLint linked = 0;
    u_gl.GetProgramiv(g_ui.prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        u_gl.DeleteProgram(g_ui.prog);
        g_ui.prog = 0;
        return -1;
    }
    g_ui.u_fb_size       = u_gl.GetUniformLocation(g_ui.prog, "u_FbSize");
    g_ui.u_dirt_tex      = u_gl.GetUniformLocation(g_ui.prog, "u_UiTexArray");
    g_ui.u_scene_tex     = u_gl.GetUniformLocation(g_ui.prog, "u_SceneTex");
    g_ui.u_fb_size_fs    = u_gl.GetUniformLocation(g_ui.prog, "u_FbSizeFs");
    g_ui.u_has_scene_tex = u_gl.GetUniformLocation(g_ui.prog, "u_HasSceneTex");

    u_gl.CreateTextures(GL_TEXTURE_2D_ARRAY, 1, &g_ui.dirt_tex);
    u_gl.TextureStorage3D(g_ui.dirt_tex, 1, GL_RGBA8, 16, 16, 16);
    u_gl.TextureParameteri(g_ui.dirt_tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    u_gl.TextureParameteri(g_ui.dirt_tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    u_gl.TextureParameteri(g_ui.dirt_tex, GL_TEXTURE_WRAP_S, GL_REPEAT);
    u_gl.TextureParameteri(g_ui.dirt_tex, GL_TEXTURE_WRAP_T, GL_REPEAT);
    g_ui.inited = 1;
    vf_ui_upload_dirt_tex(NULL);

    u_gl.CreateVertexArrays(1, &g_ui.vao);
    u_gl.CreateBuffers(1, &g_ui.ssbo);
    u_gl.NamedBufferStorage(g_ui.ssbo,
                            (GLsizeiptr)(VF_UI_LAYER_COUNT * VF_UI_BUCKET_CAP * sizeof(vf_ui_quad_t)),
                            NULL, GL_DYNAMIC_STORAGE_BIT);
    u_gl.CreateBuffers(1, &g_ui.ubo_clips);
    u_gl.NamedBufferStorage(g_ui.ubo_clips, (GLsizeiptr)(VF_UI_MAX_CLIPS * 16u), NULL, GL_DYNAMIC_STORAGE_BIT);

    return 0;
}

void vf_ui_upload_icon_tex(uint32_t layer, const uint8_t *rgba16) {
    if (vf_vk_is_active()) {
        if (rgba16 && layer < 2048u) vf_vk_upload_ui_tex(layer, rgba16);
        return;
    }
    if (!g_ui.inited && vf_ui_init() != 0) return;
    if (!g_ui.dirt_tex || layer >= 16u) return;
    uint8_t proc[16 * 16 * 4];
    if (!rgba16) {
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + layer * 1442695041u;
                h = (h ^ (h >> 13)) * 1274126177u;
                int d = (int)((h >> 16) % 33u) - 16;
                int r = (layer == 1u ? 134 : 124) + d;
                int g = (layer == 1u ? 96  : 124) + d;
                int b = (layer == 1u ? 67  : 128) + d;
                int i = (y * 16 + x) * 4;
                proc[i+0] = (uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
                proc[i+1] = (uint8_t)(g < 0 ? 0 : (g > 255 ? 255 : g));
                proc[i+2] = (uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b));
                proc[i+3] = 255;
            }
        }
        rgba16 = proc;
    }
    u_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    u_gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    u_gl.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    u_gl.PixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    u_gl.PixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    u_gl.TextureSubImage3D(g_ui.dirt_tex, 0, 0, 0, (GLint)layer, 16, 16, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba16);
}

void vf_ui_set_scene_tex(uint32_t tex_id) { g_ui.scene_tex = tex_id; }

void vf_ui_upload_dirt_tex(const uint8_t *rgba16) {
    vf_ui_upload_icon_tex(1u, rgba16);
}

void vf_ui_destroy(void) {
    if (!g_ui.inited) return;
    if (!vf_vk_is_active() && u_gl.loaded) {
        if (g_ui.dirt_tex)  u_gl.DeleteTextures(1, &g_ui.dirt_tex);
        if (g_ui.ssbo)      u_gl.DeleteBuffers(1, &g_ui.ssbo);
        if (g_ui.ubo_clips) u_gl.DeleteBuffers(1, &g_ui.ubo_clips);
        if (g_ui.vao)       u_gl.DeleteVertexArrays(1, &g_ui.vao);
        if (g_ui.prog)      u_gl.DeleteProgram(g_ui.prog);
    }
    memset(&g_ui, 0, sizeof(g_ui));
}

uint64_t vf_ui_id(const char *label) {
    uint64_t h = 14695981039346656037ULL;
    if (!label) return h;
    for (const unsigned char *p = (const unsigned char *)label; *p; ++p) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h ? h : 1ULL;
}

static ui_anim_slot_t *ui_get_anim(uint64_t id) {
    uint32_t mask = VF_UI_STATE_CAP - 1u;
    uint32_t idx = (uint32_t)((id ^ (id >> 32)) & mask);
    int32_t stale_idx = -1;

    for (uint32_t probe = 0; probe < VF_UI_STATE_CAP; ++probe) {
        uint32_t s = (idx + probe) & mask;
        ui_anim_slot_t *slot = &g_ui.anims[s];
        if (!slot->occupied) {
            uint32_t target = (stale_idx >= 0) ? (uint32_t)stale_idx : s;
            ui_anim_slot_t *dst = &g_ui.anims[target];
            memset(dst, 0, sizeof(*dst));
            dst->id = id;
            dst->last_frame = g_ui.frame_id;
            dst->occupied = 1;
            return dst;
        }
        if (slot->id == id) {
            if ((g_ui.frame_id - slot->last_frame) > 1u) {
                slot->hover_t = 0.0f;
                slot->press_t = 0.0f;
                slot->value_t = 0.0f;
            }
            slot->last_frame = g_ui.frame_id;
            return slot;
        }
        if (stale_idx < 0 && (g_ui.frame_id - slot->last_frame) > 1u) {
            stale_idx = (int32_t)s;
        }
    }
    uint32_t fb = (stale_idx >= 0) ? (uint32_t)stale_idx : idx;
    ui_anim_slot_t *dst = &g_ui.anims[fb];
    memset(dst, 0, sizeof(*dst));
    dst->id = id;
    dst->last_frame = g_ui.frame_id;
    dst->occupied = 1;
    return dst;
}

void vf_ui_begin(int fb_w, int fb_h, float mx, float my, int mouse_down, float scroll_dy, float dt) {
    if (!g_ui.inited && vf_ui_init() != 0) return;
    g_ui.frame_id++;
    g_ui.fb_w = fb_w > 0 ? fb_w : 1;
    g_ui.fb_h = fb_h > 0 ? fb_h : 1;
    g_ui.mx = mx;
    g_ui.my = my;
    g_ui.clicked = (mouse_down && !g_ui.prev_down);
    g_ui.prev_down = mouse_down;
    g_ui.mouse_down = mouse_down;
    if (!mouse_down) g_ui.active_drag_id = 0;
    g_ui.scroll_dy = scroll_dy;
    g_ui.dt = (dt > 0.0f && dt < 0.1f) ? dt : (1.0f / 60.0f);

    for (int l = 0; l < VF_UI_LAYER_COUNT; ++l) g_ui.bucket_cnt[l] = 0;

    g_ui.clip_rects[0][0] = 0.0f;
    g_ui.clip_rects[0][1] = 0.0f;
    g_ui.clip_rects[0][2] = (float)g_ui.fb_w;
    g_ui.clip_rects[0][3] = (float)g_ui.fb_h;
    g_ui.clip_cnt = 1u;
    g_ui.clip_stack[0] = 0u;
    g_ui.clip_sp = 0;
}

vf_rect_t vf_ui_screen_rect(void) {
    return (vf_rect_t){ 0.0f, 0.0f, (float)g_ui.fb_w, (float)g_ui.fb_h };
}

float vf_ui_vw(float frac) { return (float)g_ui.fb_w * frac; }
float vf_ui_vh(float frac) { return (float)g_ui.fb_h * frac; }

vf_rect_t vf_ui_rect_center(float w, float h) {
    return (vf_rect_t){ ((float)g_ui.fb_w - w) * 0.5f, ((float)g_ui.fb_h - h) * 0.5f, w, h };
}

vf_rect_t vf_ui_rect_pad(vf_rect_t r, float pad_px) {
    float p2 = pad_px * 2.0f;
    r.x += pad_px; r.y += pad_px;
    r.w = (r.w > p2) ? (r.w - p2) : 0.0f;
    r.h = (r.h > p2) ? (r.h - p2) : 0.0f;
    return r;
}

vf_rect_t vf_ui_cut_left(vf_rect_t *r, float w) {
    float cut = (w < r->w) ? w : r->w;
    if (cut < 0.0f) cut = 0.0f;
    vf_rect_t out = { r->x, r->y, cut, r->h };
    r->x += cut; r->w -= cut;
    return out;
}

vf_rect_t vf_ui_cut_right(vf_rect_t *r, float w) {
    float cut = (w < r->w) ? w : r->w;
    if (cut < 0.0f) cut = 0.0f;
    vf_rect_t out = { r->x + r->w - cut, r->y, cut, r->h };
    r->w -= cut;
    return out;
}

vf_rect_t vf_ui_cut_top(vf_rect_t *r, float h) {
    float cut = (h < r->h) ? h : r->h;
    if (cut < 0.0f) cut = 0.0f;
    vf_rect_t out = { r->x, r->y, r->w, cut };
    r->y += cut; r->h -= cut;
    return out;
}

vf_rect_t vf_ui_cut_bottom(vf_rect_t *r, float h) {
    float cut = (h < r->h) ? h : r->h;
    if (cut < 0.0f) cut = 0.0f;
    vf_rect_t out = { r->x, r->y + r->h - cut, r->w, cut };
    r->h -= cut;
    return out;
}

uint16_t vf_ui_push_clip_rect(vf_rect_t r) {
    return vf_ui_push_clip(r.x, r.y, r.w, r.h);
}

uint16_t vf_ui_push_clip(float x, float y, float w, float h) {
    if (g_ui.clip_cnt >= VF_UI_MAX_CLIPS || g_ui.clip_sp >= 15) {
        return g_ui.clip_stack[g_ui.clip_sp];
    }
    float x0 = x, x1 = x + w;
    float y0 = (float)g_ui.fb_h - (y + h);
    float y1 = (float)g_ui.fb_h - y;
    uint16_t parent = g_ui.clip_stack[g_ui.clip_sp];
    if (parent > 0u) {
        if (x0 < g_ui.clip_rects[parent][0]) x0 = g_ui.clip_rects[parent][0];
        if (y0 < g_ui.clip_rects[parent][1]) y0 = g_ui.clip_rects[parent][1];
        if (x1 > g_ui.clip_rects[parent][2]) x1 = g_ui.clip_rects[parent][2];
        if (y1 > g_ui.clip_rects[parent][3]) y1 = g_ui.clip_rects[parent][3];
    }
    uint16_t id = g_ui.clip_cnt++;
    g_ui.clip_rects[id][0] = x0;
    g_ui.clip_rects[id][1] = y0;
    g_ui.clip_rects[id][2] = x1;
    g_ui.clip_rects[id][3] = y1;
    g_ui.clip_stack[++g_ui.clip_sp] = id;
    return id;
}

void vf_ui_pop_clip(void) {
    if (g_ui.clip_sp > 0) g_ui.clip_sp--;
}

void vf_ui_scroll_visible_range(float scroll_y, float view_h, float item_h,
                                uint32_t total_count, uint32_t *out_first, uint32_t *out_last)
{
    if (!out_first || !out_last) return;
    if (total_count == 0u || item_h <= 0.0f) {
        *out_first = 0u;
        *out_last  = 0u;
        return;
    }
    int32_t f = (int32_t)floorf(scroll_y / item_h);
    int32_t l = (int32_t)ceilf((scroll_y + view_h) / item_h) + 1;
    if (f < 0) f = 0;
    if (l < f) l = f;
    if ((uint32_t)f > total_count) f = (int32_t)total_count;
    if ((uint32_t)l > total_count) l = (int32_t)total_count;
    *out_first = (uint32_t)f;
    *out_last  = (uint32_t)l;
}

void vf_ui_rect_ex(vf_ui_layer_t layer, float x, float y, float w, float h,
                   uint32_t col_rgba, uint32_t border_rgba, float radius, float border_px, uint32_t flags)
{
    if ((uint32_t)layer >= VF_UI_LAYER_COUNT) return;
    uint32_t cnt = g_ui.bucket_cnt[layer];
    if (cnt >= VF_UI_BUCKET_CAP) return;
    g_ui.buckets[layer][cnt] = (vf_ui_quad_t){
        .rect        = { x, y, w, h },
        .col_rgba    = col_rgba,
        .border_rgba = border_rgba,
        .radius      = radius,
        .border_px   = border_px,
        .clip_id     = (uint32_t)g_ui.clip_stack[g_ui.clip_sp],
        .flags       = flags
    };
    g_ui.bucket_cnt[layer] = cnt + 1u;
}

void vf_ui_rect(vf_ui_layer_t layer, float x, float y, float w, float h,
                uint32_t col_rgba, uint32_t border_rgba, float radius, float border_px)
{
    vf_ui_rect_ex(layer, x, y, w, h, col_rgba, border_rgba, radius, border_px, VF_UI_BOX_FLAT);
}

/* ============================================================================
 * O(1) Direct 5x7 Glyph LUTs (Full ASCII 0x20..0x7E + Cyrillic А..Я + Ё)
 *  + 2D Greedy Rect Merging (~3.5-4x fewer UI quads & vertices, zero overdraw)
 * ============================================================================ */

static const uint8_t UI_ASCII_GLYPHS[95][7] = {
    [' ' - 0x20] = {0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    ['!' - 0x20] = {0x04,0x04,0x04,0x04,0x04,0x00,0x04},
    ['"' - 0x20] = {0x0A,0x0A,0x00,0x00,0x00,0x00,0x00},
    ['#' - 0x20] = {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A},
    ['$' - 0x20] = {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04},
    ['%' - 0x20] = {0x18,0x19,0x02,0x04,0x08,0x13,0x03},
    ['&' - 0x20] = {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D},
    ['\''- 0x20] = {0x04,0x04,0x00,0x00,0x00,0x00,0x00},
    ['(' - 0x20] = {0x02,0x04,0x08,0x08,0x08,0x04,0x02},
    [')' - 0x20] = {0x08,0x04,0x02,0x02,0x02,0x04,0x08},
    ['*' - 0x20] = {0x00,0x04,0x15,0x0E,0x15,0x04,0x00},
    ['+' - 0x20] = {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
    [',' - 0x20] = {0x00,0x00,0x00,0x00,0x00,0x04,0x08},
    ['-' - 0x20] = {0x00,0x00,0x00,0x1F,0x00,0x00,0x00},
    ['.' - 0x20] = {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},
    ['/' - 0x20] = {0x01,0x02,0x02,0x04,0x08,0x08,0x10},
    ['0' - 0x20] = {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},
    ['1' - 0x20] = {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    ['2' - 0x20] = {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F},
    ['3' - 0x20] = {0x1F,0x02,0x04,0x06,0x01,0x11,0x0E},
    ['4' - 0x20] = {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},
    ['5' - 0x20] = {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    ['6' - 0x20] = {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},
    ['7' - 0x20] = {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    ['8' - 0x20] = {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    ['9' - 0x20] = {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    [':' - 0x20] = {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00},
    [';' - 0x20] = {0x00,0x04,0x04,0x00,0x04,0x04,0x08},
    ['<' - 0x20] = {0x02,0x04,0x08,0x10,0x08,0x04,0x02},
    ['=' - 0x20] = {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00},
    ['>' - 0x20] = {0x08,0x04,0x02,0x01,0x02,0x04,0x08},
    ['?' - 0x20] = {0x0E,0x11,0x01,0x06,0x04,0x00,0x04},
    ['@' - 0x20] = {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E},
    ['A' - 0x20] = {0x04,0x0A,0x11,0x11,0x1F,0x11,0x11},
    ['B' - 0x20] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
    ['C' - 0x20] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    ['D' - 0x20] = {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E},
    ['E' - 0x20] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
    ['F' - 0x20] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    ['G' - 0x20] = {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
    ['H' - 0x20] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
    ['I' - 0x20] = {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    ['J' - 0x20] = {0x01,0x01,0x01,0x01,0x11,0x11,0x0E},
    ['K' - 0x20] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    ['L' - 0x20] = {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    ['M' - 0x20] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
    ['N' - 0x20] = {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
    ['O' - 0x20] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    ['P' - 0x20] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
    ['Q' - 0x20] = {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
    ['R' - 0x20] = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    ['S' - 0x20] = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
    ['T' - 0x20] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
    ['U' - 0x20] = {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    ['V' - 0x20] = {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
    ['W' - 0x20] = {0x11,0x11,0x11,0x15,0x15,0x1B,0x11},
    ['X' - 0x20] = {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    ['Y' - 0x20] = {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
    ['Z' - 0x20] = {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
    ['[' - 0x20] = {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E},
    ['\\'- 0x20] = {0x10,0x08,0x08,0x04,0x02,0x02,0x01},
    [']' - 0x20] = {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E},
    ['^' - 0x20] = {0x04,0x0A,0x11,0x00,0x00,0x00,0x00},
    ['_' - 0x20] = {0x00,0x00,0x00,0x00,0x00,0x00,0x1F},
    ['`' - 0x20] = {0x08,0x04,0x00,0x00,0x00,0x00,0x00},
    ['{' - 0x20] = {0x02,0x04,0x04,0x08,0x04,0x04,0x02},
    ['|' - 0x20] = {0x04,0x04,0x04,0x04,0x04,0x04,0x04},
    ['}' - 0x20] = {0x08,0x04,0x04,0x02,0x04,0x04,0x08},
    ['~' - 0x20] = {0x00,0x08,0x15,0x02,0x00,0x00,0x00}
};

static const uint8_t UI_CYR_GLYPHS[32][7] = {
    [0x0410 - 0x0410] = {0x04,0x0A,0x11,0x11,0x1F,0x11,0x11}, /* А */
    [0x0411 - 0x0410] = {0x1F,0x10,0x10,0x1E,0x11,0x11,0x1E}, /* Б */
    [0x0412 - 0x0410] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* В */
    [0x0413 - 0x0410] = {0x1F,0x10,0x10,0x10,0x10,0x10,0x10}, /* Г */
    [0x0414 - 0x0410] = {0x06,0x0A,0x0A,0x0A,0x0A,0x1F,0x11}, /* Д */
    [0x0415 - 0x0410] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* Е */
    [0x0416 - 0x0410] = {0x15,0x15,0x0E,0x04,0x0E,0x15,0x15}, /* Ж */
    [0x0417 - 0x0410] = {0x0E,0x11,0x01,0x06,0x01,0x11,0x0E}, /* З */
    [0x0418 - 0x0410] = {0x11,0x11,0x13,0x15,0x19,0x11,0x11}, /* И */
    [0x0419 - 0x0410] = {0x0A,0x04,0x11,0x13,0x15,0x19,0x11}, /* Й */
    [0x041A - 0x0410] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* К */
    [0x041B - 0x0410] = {0x07,0x09,0x09,0x09,0x09,0x09,0x11}, /* Л */
    [0x041C - 0x0410] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* М */
    [0x041D - 0x0410] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* Н */
    [0x041E - 0x0410] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* О */
    [0x041F - 0x0410] = {0x1F,0x11,0x11,0x11,0x11,0x11,0x11}, /* П */
    [0x0420 - 0x0410] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* Р */
    [0x0421 - 0x0410] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* С */
    [0x0422 - 0x0410] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* Т */
    [0x0423 - 0x0410] = {0x11,0x11,0x11,0x0F,0x01,0x11,0x0E}, /* У */
    [0x0424 - 0x0410] = {0x04,0x0E,0x15,0x15,0x15,0x0E,0x04}, /* Ф */
    [0x0425 - 0x0410] = {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* Х */
    [0x0426 - 0x0410] = {0x11,0x11,0x11,0x11,0x11,0x1F,0x01}, /* Ц */
    [0x0427 - 0x0410] = {0x11,0x11,0x11,0x0F,0x01,0x01,0x01}, /* Ч */
    [0x0428 - 0x0410] = {0x15,0x15,0x15,0x15,0x15,0x15,0x1F}, /* Ш */
    [0x0429 - 0x0410] = {0x15,0x15,0x15,0x15,0x15,0x1F,0x01}, /* Щ */
    [0x042A - 0x0410] = {0x18,0x08,0x08,0x0E,0x09,0x09,0x0E}, /* Ъ */
    [0x042B - 0x0410] = {0x11,0x11,0x11,0x19,0x15,0x15,0x19}, /* Ы */
    [0x042C - 0x0410] = {0x10,0x10,0x10,0x1E,0x11,0x11,0x1E}, /* Ь */
    [0x042D - 0x0410] = {0x0E,0x11,0x01,0x07,0x01,0x11,0x0E}, /* Э */
    [0x042E - 0x0410] = {0x12,0x15,0x15,0x1D,0x15,0x15,0x12}, /* Ю */
    [0x042F - 0x0410] = {0x0F,0x11,0x11,0x0F,0x05,0x09,0x11}  /* Я */
};

static const uint8_t UI_GLYPH_YO[7] = {0x0A,0x00,0x1F,0x10,0x1E,0x10,0x1F}; /* Ё */

static uint16_t utf8_next(const char **p) {
    const unsigned char *s = (const unsigned char *)(*p);
    if (!*s) return 0u;
    if (*s < 0x80u) {
        (*p)++;
        uint16_t c = *s;
        if (c >= 'a' && c <= 'z') c = (uint16_t)(c - 'a' + 'A');
        return c;
    }
    if ((s[0] & 0xE0u) == 0xC0u && (s[1] & 0xC0u) == 0x80u) {
        uint16_t cp = (uint16_t)(((s[0] & 0x1Fu) << 6u) | (s[1] & 0x3Fu));
        (*p) += 2;
        if (cp >= 0x0430u && cp <= 0x044Fu) cp -= 0x20u;
        else if (cp == 0x0451u) cp = 0x0401u; /* ё -> Ё */
        return cp;
    }
    (*p)++;
    while ((*(const unsigned char *)(*p) & 0xC0u) == 0x80u) (*p)++;
    return '?';
}

static int utf8_glyph_count(const char *utf8_text) {
    if (!utf8_text) return 0;
    const char *p = utf8_text;
    int cnt = 0;
    while (utf8_next(&p) != 0u) cnt++;
    return cnt;
}

static inline const uint8_t *ui_find_glyph(uint16_t code) {
    if ((uint32_t)code - 0x20u < 95u)   return UI_ASCII_GLYPHS[code - 0x20u];
    if ((uint32_t)code - 0x0410u < 32u) return UI_CYR_GLYPHS[code - 0x0410u];
    if (code == 0x0401u)                return UI_GLYPH_YO;
    return NULL;
}

/* 2D greedy rectangle merge over 5x7 glyph bitmap: ~3.5-4x fewer quads, zero overdraw */
static void ui_emit_glyph_greedy(vf_ui_layer_t layer, float cx, float y, float px_sz,
                                 uint32_t col_rgba, const uint8_t rows[7])
{
    uint8_t rem[7];
    memcpy(rem, rows, 7u);
    for (int r = 0; r < 7; ++r) {
        while (rem[r] != 0u) {
            int b0  = __builtin_ctz((unsigned int)rem[r]);
            int run = 1;
            while (b0 + run < 5 && ((rem[r] >> (b0 + run)) & 1u)) run++;
            uint8_t mask = (uint8_t)(((1u << run) - 1u) << b0);
            int h = 1;
            while (r + h < 7 && (rem[r + h] & mask) == mask) h++;
            for (int dy = 0; dy < h; ++dy) rem[r + dy] &= (uint8_t)~mask;
            int col_start = 5 - (b0 + run);
            vf_ui_rect(layer,
                       cx + (float)col_start * px_sz,
                       y  + (float)r * px_sz,
                       (float)run * px_sz,
                       (float)h * px_sz,
                       col_rgba, 0u, 0.0f, 0.0f);
        }
    }
}

void vf_ui_text(vf_ui_layer_t layer, float x, float y, float px_sz,
                uint32_t col_rgba, const char *utf8_text)
{
    if (!utf8_text) return;
    const char *p = utf8_text;
    float cx = x;
    uint16_t cp;
    while ((cp = utf8_next(&p)) != 0u) {
        const uint8_t *rows = ui_find_glyph(cp);
        if (rows) ui_emit_glyph_greedy(layer, cx, y, px_sz, col_rgba, rows);
        cx += 6.0f * px_sz;
    }
}

static vf_ui_theme_t g_theme;
static int g_theme_inited = 0;

static uint8_t f2u8(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return (uint8_t)(v * 255.0f + 0.5f);
}

static uint32_t theme_col_rgb(float r, float g, float b, float a) {
    return vf_ui_rgba(f2u8(r), f2u8(g), f2u8(b), f2u8(a));
}

void vf_ui_apply_preset(int preset_id) {
    g_theme_inited = 1;
    if (preset_id == VF_UI_THEME_VANILLA) {
        g_theme = (vf_ui_theme_t){
            .bg_r = 0.776f, .bg_g = 0.776f, .bg_b = 0.776f, .bg_a = 0.94f,
            .slot_r = 0.545f, .slot_g = 0.545f, .slot_b = 0.545f, .slot_a = 0.92f,
            .accent_r = 0.35f, .accent_g = 0.45f, .accent_b = 0.65f,
            .border_r = 0.22f, .border_g = 0.22f, .border_b = 0.22f,
            .text_r = 0.14f, .text_g = 0.14f, .text_b = 0.14f,
            .crosshair_r = 1.0f, .crosshair_g = 1.0f, .crosshair_b = 1.0f, .crosshair_a = 0.90f,
            .radius = 0.0f, .border_px = 2.0f, .hud_scale = 1.0f, .crosshair_px = 10.0f,
            .blur_enabled = 0, .vsync = 1, .fps_limit = 0
        };
    } else {
        g_theme = (vf_ui_theme_t){
            .bg_r = 0.055f, .bg_g = 0.062f, .bg_b = 0.088f, .bg_a = 0.92f,
            .slot_r = 0.102f, .slot_g = 0.118f, .slot_b = 0.157f, .slot_a = 0.92f,
            .accent_r = 0.345f, .accent_g = 0.067f, .accent_b = 0.102f,
            .border_r = 0.831f, .border_g = 0.686f, .border_b = 0.216f,
            .text_r = 0.976f, .text_g = 0.976f, .text_b = 0.965f,
            .crosshair_r = 0.98f, .crosshair_g = 0.95f, .crosshair_b = 0.85f, .crosshair_a = 0.92f,
            .radius = 6.0f, .border_px = 1.5f, .hud_scale = 1.0f, .crosshair_px = 10.0f,
            .blur_enabled = 1, .vsync = 1, .fps_limit = 0
        };
    }
}

vf_ui_theme_t *vf_ui_get_theme(void) {
    if (!g_theme_inited) vf_ui_apply_preset(VF_UI_THEME_VOXELFLOW);
    return &g_theme;
}

int vf_ui_save_theme(const char *path) {
    if (!path || !path[0]) return -1;
    vf_ui_theme_t *t = vf_ui_get_theme();
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "bg=%.4f %.4f %.4f %.4f\n", t->bg_r, t->bg_g, t->bg_b, t->bg_a);
    fprintf(f, "slot=%.4f %.4f %.4f %.4f\n", t->slot_r, t->slot_g, t->slot_b, t->slot_a);
    fprintf(f, "accent=%.4f %.4f %.4f\n", t->accent_r, t->accent_g, t->accent_b);
    fprintf(f, "border=%.4f %.4f %.4f\n", t->border_r, t->border_g, t->border_b);
    fprintf(f, "text=%.4f %.4f %.4f\n", t->text_r, t->text_g, t->text_b);
    fprintf(f, "crosshair=%.4f %.4f %.4f %.4f %.2f\n", t->crosshair_r, t->crosshair_g, t->crosshair_b, t->crosshair_a, t->crosshair_px);
    fprintf(f, "style=%.2f %.2f %.2f %d\n", t->radius, t->border_px, t->hud_scale, t->blur_enabled);
    fprintf(f, "video=%d %d\n", t->vsync, t->fps_limit);
    fclose(f);
    return 0;
}

int vf_ui_load_theme(const char *path) {
    if (!path || !path[0]) return -1;
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    vf_ui_theme_t *t = vf_ui_get_theme();
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "bg=%f %f %f %f", &t->bg_r, &t->bg_g, &t->bg_b, &t->bg_a) == 4) continue;
        if (sscanf(line, "slot=%f %f %f %f", &t->slot_r, &t->slot_g, &t->slot_b, &t->slot_a) == 4) continue;
        if (sscanf(line, "accent=%f %f %f", &t->accent_r, &t->accent_g, &t->accent_b) == 3) continue;
        if (sscanf(line, "border=%f %f %f", &t->border_r, &t->border_g, &t->border_b) == 3) continue;
        if (sscanf(line, "text=%f %f %f", &t->text_r, &t->text_g, &t->text_b) == 3) continue;
        if (sscanf(line, "crosshair=%f %f %f %f %f", &t->crosshair_r, &t->crosshair_g, &t->crosshair_b, &t->crosshair_a, &t->crosshair_px) == 5) continue;
        if (sscanf(line, "style=%f %f %f %d", &t->radius, &t->border_px, &t->hud_scale, &t->blur_enabled) == 4) continue;
        if (sscanf(line, "video=%d %d", &t->vsync, &t->fps_limit) == 2) continue;
    }
    fclose(f);
    return 0;
}

float vf_ui_get_scroll_dy(void) { return g_ui.scroll_dy; }

static uint32_t lerp_rgba(uint32_t a, uint32_t b, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    uint8_t ar = (uint8_t)(a & 255u), ag = (uint8_t)((a >> 8u) & 255u),
            ab = (uint8_t)((a >> 16u) & 255u), aa = (uint8_t)((a >> 24u) & 255u);
    uint8_t br = (uint8_t)(b & 255u), bg = (uint8_t)((b >> 8u) & 255u),
            bb = (uint8_t)((b >> 16u) & 255u), ba = (uint8_t)((b >> 24u) & 255u);
    return vf_ui_rgba(
        (uint8_t)((float)ar + ((float)br - (float)ar) * t),
        (uint8_t)((float)ag + ((float)bg - (float)ag) * t),
        (uint8_t)((float)ab + ((float)bb - (float)ab) * t),
        (uint8_t)((float)aa + ((float)ba - (float)aa) * t)
    );
}

int vf_ui_button_ex(vf_ui_layer_t layer, uint64_t id, float x, float y, float w, float h,
                    const char *utf8_label, int selected, int locked)
{
    vf_ui_theme_t *th = vf_ui_get_theme();
    ui_anim_slot_t *st = ui_get_anim(id);
    int hov = (!locked && g_ui.mx >= x && g_ui.mx <= x + w && g_ui.my >= y && g_ui.my <= y + h);
    float target = selected ? 1.0f : (hov ? 0.85f : 0.0f);
    float k = g_ui.dt * 14.0f;
    if (k > 1.0f) k = 1.0f;
    st->hover_t += (target - st->hover_t) * k;
    st->press_t += (((hov && g_ui.mouse_down) ? 1.0f : 0.0f) - st->press_t) * k;

    uint32_t slot_c = locked ? vf_ui_rgba(20, 22, 26, 220) : theme_col_rgb(th->slot_r, th->slot_g, th->slot_b, th->slot_a);
    uint32_t acc_c  = theme_col_rgb(th->accent_r, th->accent_g, th->accent_b, 0.98f);
    uint32_t brd_c  = locked ? vf_ui_rgba(64, 64, 72, 230) : theme_col_rgb(th->border_r, th->border_g, th->border_b, 1.0f);
    uint32_t brd_dim = lerp_rgba(slot_c, brd_c, 0.45f);
    uint32_t bg = locked ? slot_c : lerp_rgba(slot_c, acc_c, st->hover_t);
    uint32_t br = locked ? brd_c : lerp_rgba(brd_dim, brd_c, st->hover_t);
    uint32_t tx = locked ? vf_ui_rgba(120, 122, 130, 235) : theme_col_rgb(th->text_r, th->text_g, th->text_b, 1.0f);

    vf_ui_rect_ex(layer, x, y + st->press_t * 1.5f, w, h, bg, br, th->radius, th->border_px + st->hover_t * 0.5f, VF_UI_BOX_BEVEL_BTN);
    if (utf8_label) {
        int glyph_cnt = utf8_glyph_count(utf8_label);
        float tw = (float)glyph_cnt * 12.0f - 2.0f;
        float tx_x = x + (w - tw) * 0.5f;
        if (tx_x < x + 4.0f) tx_x = x + 4.0f;
        vf_ui_text(layer, tx_x, y + h * 0.5f - 7.0f + st->press_t * 1.5f, 2.0f, tx, utf8_label);
    }
    return (hov && g_ui.clicked) ? 1 : 0;
}

int vf_ui_button(vf_ui_layer_t layer, uint64_t id, float x, float y, float w, float h,
                 const char *utf8_label)
{
    return vf_ui_button_ex(layer, id, x, y, w, h, utf8_label, 0, 0);
}

int vf_ui_slider(vf_ui_layer_t layer, uint64_t id, float x, float y, float w, float h,
                 float *io_val, float min_v, float max_v, const char *utf8_label)
{
    if (!io_val || max_v <= min_v) return 0;
    ui_anim_slot_t *st = ui_get_anim(id);
    int hov = (g_ui.mx >= x && g_ui.mx <= x + w && g_ui.my >= y && g_ui.my <= y + h);
    if (hov && g_ui.clicked) g_ui.active_drag_id = id;

    int changed = 0;
    if (g_ui.active_drag_id == id && g_ui.mouse_down) {
        float t = (g_ui.mx - x) / w;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        *io_val = min_v + (max_v - min_v) * t;
        changed = 1;
    }

    float norm = (*io_val - min_v) / (max_v - min_v);
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    float k = g_ui.dt * 14.0f;
    if (k > 1.0f) k = 1.0f;
    st->hover_t += ((hov ? 1.0f : 0.0f) - st->hover_t) * k;

    vf_ui_theme_t *th = vf_ui_get_theme();
    uint32_t slot_c = theme_col_rgb(th->slot_r, th->slot_g, th->slot_b, th->slot_a);
    uint32_t acc_c  = theme_col_rgb(th->accent_r, th->accent_g, th->accent_b, 0.94f);
    uint32_t brd_c  = theme_col_rgb(th->border_r, th->border_g, th->border_b, 1.0f);
    uint32_t tx_c   = theme_col_rgb(th->text_r, th->text_g, th->text_b, 1.0f);

    vf_ui_rect(layer, x, y, w, h, slot_c, lerp_rgba(slot_c, brd_c, 0.55f + 0.45f * st->hover_t),
               th->radius, th->border_px);
    vf_ui_rect(layer, x + 2.0f, y + 2.0f, (w - 4.0f) * norm, h - 4.0f, acc_c, 0u,
               th->radius * 0.6f, 0.0f);
    vf_ui_rect(layer, x + norm * (w - 10.0f), y - 2.0f, 10.0f, h + 4.0f, brd_c, 0u,
               th->radius * 0.5f, 0.0f);
    if (utf8_label) {
        vf_ui_text(layer, x + 10.0f, y + h * 0.5f - 7.0f, 2.0f, tx_c, utf8_label);
    }
    return changed;
}

static void rgb2hsv(float r, float g, float b, float *h, float *s, float *v) {
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = mx - mn;
    *v = mx;
    *s = (mx > 1e-5f) ? (d / mx) : 0.0f;
    if (d < 1e-5f) { *h = 0.0f; return; }
    float hh;
    if (mx == r)      hh = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (mx == g) hh = (b - r) / d + 2.0f;
    else              hh = (r - g) / d + 4.0f;
    *h = hh / 6.0f;
}

static void hsv2rgb_cpu(float h, float s, float v, float *r, float *g, float *b) {
    h = h - floorf(h);
    float i = floorf(h * 6.0f);
    float f = h * 6.0f - i;
    float p = v * (1.0f - s);
    float q = v * (1.0f - f * s);
    float t = v * (1.0f - (1.0f - f) * s);
    switch ((int)i % 6) {
        case 0: *r = v; *g = t; *b = p; break;
        case 1: *r = q; *g = v; *b = p; break;
        case 2: *r = p; *g = v; *b = t; break;
        case 3: *r = p; *g = q; *b = v; break;
        case 4: *r = t; *g = p; *b = v; break;
        default:*r = v; *g = p; *b = q; break;
    }
}

int vf_ui_color_wheel(vf_ui_layer_t layer, uint64_t id, float x, float y, float size,
                      float *io_r, float *io_g, float *io_b)
{
    if (!io_r || !io_g || !io_b || size <= 10.0f) return 0;
    ui_anim_slot_t *st = ui_get_anim(id);
    float h, s, v;
    rgb2hsv(*io_r, *io_g, *io_b, &h, &s, &v);
    if (s < 1e-4f && st->value_t > 0.0f) h = st->value_t;
    st->value_t = h;

    float ux = ((g_ui.mx - x) / size) * 2.0f - 1.0f;
    float uy = -(((g_ui.my - y) / size) * 2.0f - 1.0f);
    float r_dist = sqrtf(ux * ux + uy * uy);
    float dm = fabsf(ux) + fabsf(uy);

    uint64_t id_ring = id ^ 0x1111ULL;
    uint64_t id_diam = id ^ 0x2222ULL;
    if (g_ui.clicked) {
        if (r_dist >= 0.62f && r_dist <= 1.02f) g_ui.active_drag_id = id_ring;
        else if (dm <= 0.60f)                   g_ui.active_drag_id = id_diam;
    }

    int changed = 0;
    if (g_ui.mouse_down && g_ui.active_drag_id == id_ring) {
        float ang = atan2f(uy, ux);
        h = ang / 6.28318530718f;
        if (h < 0.0f) h += 1.0f;
        st->value_t = h;
        changed = 1;
    } else if (g_ui.mouse_down && g_ui.active_drag_id == id_diam) {
        s = (ux + uy) / 1.12f + 0.5f;
        v = (uy - ux) / 1.12f + 0.5f;
        if (s < 0.0f) s = 0.0f;
        if (s > 1.0f) s = 1.0f;
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        changed = 1;
    }
    if (changed) {
        hsv2rgb_cpu(h, s, v, io_r, io_g, io_b);
    }

    if ((uint32_t)layer < VF_UI_LAYER_COUNT && g_ui.bucket_cnt[layer] < VF_UI_BUCKET_CAP) {
        uint32_t cnt = g_ui.bucket_cnt[layer];
        g_ui.buckets[layer][cnt] = (vf_ui_quad_t){
            .rect        = { x, y, size, size },
            .col_rgba    = vf_ui_rgba(f2u8(h), f2u8(s), f2u8(v), 255),
            .border_rgba = 0u,
            .radius      = 0.0f,
            .border_px   = 0.0f,
            .clip_id     = (uint32_t)g_ui.clip_stack[g_ui.clip_sp],
            .flags       = 2u
        };
        g_ui.bucket_cnt[layer] = cnt + 1u;
    }
    return changed;
}

void vf_ui_tooltip(float x, float y, const char *utf8_text) {
    if (!utf8_text) return;
    int len = utf8_glyph_count(utf8_text);
    float w = (float)len * 12.0f + 24.0f;
    float h = 30.0f;
    vf_ui_rect(VF_UI_LAYER_POPUP, x, y, w, h,
               vf_ui_rgba(14, 16, 24, 245), vf_ui_rgba(212, 175, 55, 255), 5.0f, 1.5f);
    vf_ui_text(VF_UI_LAYER_POPUP, x + 12.0f, y + 8.0f, 2.0f,
               vf_ui_rgba(248, 248, 245, 255), utf8_text);
}

void vf_ui_end(void) {
    if (!g_ui.inited) return;
    uint32_t total = g_ui.bucket_cnt[0] + g_ui.bucket_cnt[1] + g_ui.bucket_cnt[2];
    if (vf_vk_is_active()) {
        static vf_ui_quad_t s_vk_packed[VF_UI_LAYER_COUNT * VF_UI_BUCKET_CAP];
        uint32_t off = 0u;
        for (int l = 0; l < VF_UI_LAYER_COUNT; ++l) {
            uint32_t cnt = g_ui.bucket_cnt[l];
            if (cnt > 0u) {
                memcpy(&s_vk_packed[off], g_ui.buckets[l], (size_t)cnt * sizeof(vf_ui_quad_t));
                off += cnt;
            }
        }
        const vf_ui_theme_t *th = vf_ui_get_theme();
        float clr[3] = { th->bg_r * 0.65f, th->bg_g * 0.65f, th->bg_b * 0.65f };
        vf_vk_render_ui(g_ui.fb_w, g_ui.fb_h, clr, s_vk_packed, total, g_ui.clip_rects, g_ui.clip_cnt);
        return;
    }
    if (total == 0u) return;

    uint32_t offset = 0u;
    for (int l = 0; l < VF_UI_LAYER_COUNT; ++l) {
        uint32_t cnt = g_ui.bucket_cnt[l];
        if (cnt > 0u) {
            u_gl.NamedBufferSubData(g_ui.ssbo,
                                    (GLintptr)(offset * sizeof(vf_ui_quad_t)),
                                    (GLsizeiptr)(cnt * sizeof(vf_ui_quad_t)),
                                    g_ui.buckets[l]);
            offset += cnt;
        }
    }
    u_gl.NamedBufferSubData(g_ui.ubo_clips, 0, (GLsizeiptr)(g_ui.clip_cnt * 16u), g_ui.clip_rects);

    if (u_gl.BindFramebuffer) u_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    if (u_gl.ClipControl) u_gl.ClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
    u_gl.Disable(GL_SCISSOR_TEST);
    u_gl.Disable(GL_DEPTH_TEST);
    u_gl.Disable(GL_CULL_FACE);
    if (u_gl.BindSampler) {
        u_gl.BindSampler(0, 0);
        u_gl.BindSampler(1, 0);
    }
    u_gl.Viewport(0, 0, g_ui.fb_w, g_ui.fb_h);
    u_gl.Enable(GL_BLEND);
    u_gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    u_gl.UseProgram(g_ui.prog);
    u_gl.Uniform2f(g_ui.u_fb_size, (float)g_ui.fb_w, (float)g_ui.fb_h);
    u_gl.Uniform2f(g_ui.u_fb_size_fs, (float)g_ui.fb_w, (float)g_ui.fb_h);
    u_gl.BindTextureUnit(0, g_ui.dirt_tex);
    u_gl.Uniform1i(g_ui.u_dirt_tex, 0);
    u_gl.Uniform1i(g_ui.u_has_scene_tex, g_ui.scene_tex ? 1 : 0);
    u_gl.Uniform1i(g_ui.u_scene_tex, 1);
    u_gl.BindTextureUnit(1, g_ui.scene_tex);
    u_gl.BindVertexArray(g_ui.vao);
    u_gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, g_ui.ssbo);
    u_gl.BindBufferBase(GL_UNIFORM_BUFFER, 1, g_ui.ubo_clips);
    static int s_ui_diag = 0;
    if (!s_ui_diag && u_gl.GetError) {
        while (u_gl.GetError() != 0u) {}
    }
    u_gl.DrawArrays(GL_TRIANGLES, 0, (GLsizei)(total * 6u));
    if (!s_ui_diag) {
        s_ui_diag = 1;
        GLenum err = u_gl.GetError ? u_gl.GetError() : 0u;
        printf("[VoxelFlow][UI] first draw: fb=%dx%d total_quads=%u u_fb=%d prog=%u gl_err=0x%x\n",
                g_ui.fb_w, g_ui.fb_h, total, g_ui.u_fb_size, g_ui.prog, (unsigned)err);
        fflush(stdout);
    }
    u_gl.BindVertexArray(0);
    u_gl.UseProgram(0);
}
