#define _POSIX_C_SOURCE 200809L
#include "vf_gl46_items.h"
#include "vf_inventory.h"
#include "vf_sdf_svo.h"
#include "vf_anim.h"
#include "vf_duelist.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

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
typedef unsigned char  GLboolean;
typedef char           GLchar;
typedef ptrdiff_t      GLsizeiptr;
typedef ptrdiff_t      GLintptr;
typedef unsigned int   GLbitfield;

#define GL_FALSE                0
#define GL_TRUE                 1
#define GL_LINES                0x0001
#define GL_TRIANGLES            0x0004
#define GL_UNSIGNED_BYTE        0x1401
#define GL_FLOAT                0x1406
#define GL_DEPTH_TEST           0x0B71
#define GL_CULL_FACE            0x0B44
#define GL_BLEND                0x0BE2
#define GL_SRC_ALPHA            0x0302
#define GL_ONE_MINUS_SRC_ALPHA  0x0303
#define GL_DEPTH_BUFFER_BIT     0x00000100
#define GL_DYNAMIC_STORAGE_BIT  0x0100
#define GL_FRAGMENT_SHADER      0x8B30
#define GL_VERTEX_SHADER        0x8B31
#define GL_CURRENT_PROGRAM      0x8B8D
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#define GL_VIEWPORT             0x0BA2

typedef void   (VF_APIENTRY *pfn_glCreateBuffers)(GLsizei, GLuint *);
typedef void   (VF_APIENTRY *pfn_glNamedBufferStorage)(GLuint, GLsizeiptr, const void *, GLbitfield);
typedef void   (VF_APIENTRY *pfn_glNamedBufferSubData)(GLuint, GLintptr, GLsizeiptr, const void *);
typedef void   (VF_APIENTRY *pfn_glDeleteBuffers)(GLsizei, const GLuint *);
typedef void   (VF_APIENTRY *pfn_glCreateVertexArrays)(GLsizei, GLuint *);
typedef void   (VF_APIENTRY *pfn_glDeleteVertexArrays)(GLsizei, const GLuint *);
typedef void   (VF_APIENTRY *pfn_glVertexArrayVertexBuffer)(GLuint, GLuint, GLuint, GLintptr, GLsizei);
typedef void   (VF_APIENTRY *pfn_glVertexArrayAttribFormat)(GLuint, GLuint, GLint, GLenum, GLboolean, GLuint);
typedef void   (VF_APIENTRY *pfn_glVertexArrayAttribBinding)(GLuint, GLuint, GLuint);
typedef void   (VF_APIENTRY *pfn_glEnableVertexArrayAttrib)(GLuint, GLuint);
typedef void   (VF_APIENTRY *pfn_glBindVertexArray)(GLuint);
typedef GLuint (VF_APIENTRY *pfn_glCreateShader)(GLenum);
typedef void   (VF_APIENTRY *pfn_glShaderSource)(GLuint, GLsizei, const GLchar * const *, const GLint *);
typedef void   (VF_APIENTRY *pfn_glCompileShader)(GLuint);
typedef void   (VF_APIENTRY *pfn_glDeleteShader)(GLuint);
typedef GLuint (VF_APIENTRY *pfn_glCreateProgram)(void);
typedef void   (VF_APIENTRY *pfn_glAttachShader)(GLuint, GLuint);
typedef void   (VF_APIENTRY *pfn_glLinkProgram)(GLuint);
typedef void   (VF_APIENTRY *pfn_glUseProgram)(GLuint);
typedef void   (VF_APIENTRY *pfn_glDeleteProgram)(GLuint);
typedef void   (VF_APIENTRY *pfn_glProgramUniformMatrix4fv)(GLuint, GLint, GLsizei, GLboolean, const float *);
typedef void   (VF_APIENTRY *pfn_glDrawArrays)(GLenum, GLint, GLsizei);
typedef void   (VF_APIENTRY *pfn_glEnable)(GLenum);
typedef void   (VF_APIENTRY *pfn_glDisable)(GLenum);
typedef void   (VF_APIENTRY *pfn_glBlendFunc)(GLenum, GLenum);
typedef void   (VF_APIENTRY *pfn_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void   (VF_APIENTRY *pfn_glClear)(GLbitfield);
typedef void   (VF_APIENTRY *pfn_glGetIntegerv)(GLenum, GLint *);

static pfn_glCreateBuffers            p_glCreateBuffers;
static pfn_glNamedBufferStorage       p_glNamedBufferStorage;
static pfn_glNamedBufferSubData       p_glNamedBufferSubData;
static pfn_glDeleteBuffers            p_glDeleteBuffers;
static pfn_glCreateVertexArrays       p_glCreateVertexArrays;
static pfn_glDeleteVertexArrays       p_glDeleteVertexArrays;
static pfn_glVertexArrayVertexBuffer  p_glVertexArrayVertexBuffer;
static pfn_glVertexArrayAttribFormat  p_glVertexArrayAttribFormat;
static pfn_glVertexArrayAttribBinding p_glVertexArrayAttribBinding;
static pfn_glEnableVertexArrayAttrib  p_glEnableVertexArrayAttrib;
static pfn_glBindVertexArray          p_glBindVertexArray;
static pfn_glCreateShader             p_glCreateShader;
static pfn_glShaderSource             p_glShaderSource;
static pfn_glCompileShader            p_glCompileShader;
static pfn_glDeleteShader             p_glDeleteShader;
static pfn_glCreateProgram            p_glCreateProgram;
static pfn_glAttachShader             p_glAttachShader;
static pfn_glLinkProgram              p_glLinkProgram;
static pfn_glUseProgram               p_glUseProgram;
static pfn_glDeleteProgram            p_glDeleteProgram;
static pfn_glProgramUniformMatrix4fv  p_glProgramUniformMatrix4fv;
static pfn_glDrawArrays               p_glDrawArrays;
static pfn_glEnable                   p_glEnable;
static pfn_glDisable                  p_glDisable;
static pfn_glBlendFunc                p_glBlendFunc;
static pfn_glViewport                 p_glViewport;
static pfn_glClear                    p_glClear;
static pfn_glGetIntegerv              p_glGetIntegerv;

static void *resolve_gl(const char *name) {
#if defined(_WIN32)
    static HMODULE ogl = NULL;
    if (!ogl) ogl = GetModuleHandleA("opengl32.dll");
    void *p = (void *)wglGetProcAddress(name);
    if (!p && ogl) p = (void *)GetProcAddress(ogl, name);
    return p;
#else
    typedef void *(*pfn_glXGetProcAddress)(const unsigned char *);
    static pfn_glXGetProcAddress glx_gpa = NULL;
    if (!glx_gpa) {
        void *lib = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!lib) lib = dlopen("libOpenGL.so.0", RTLD_LAZY | RTLD_LOCAL);
        if (lib) {
            void *sym = dlsym(lib, "glXGetProcAddressARB");
            if (!sym) sym = dlsym(lib, "glXGetProcAddress");
            memcpy(&glx_gpa, &sym, sizeof(glx_gpa));
        }
    }
    void *p = glx_gpa ? glx_gpa((const unsigned char *)name) : NULL;
    if (!p) p = dlsym(RTLD_DEFAULT, name);
    return p;
#endif
}

#define LOAD_GL(fn) do { \
    void *s_ = resolve_gl(#fn); \
    if (!s_) return -1; \
    memcpy(&p_##fn, &s_, sizeof(p_##fn)); \
} while (0)

typedef struct gl46_vtx {
    float    x, y, z;
    uint32_t rgba;
} gl46_vtx_t;

#define VF_GL_CACHE_MAX 64
typedef struct gl46_mesh_entry {
    uint8_t  valid;
    uint32_t hash;
    GLuint   vao;
    GLuint   vbo;
    GLsizei  vert_count;
} gl46_mesh_entry_t;

#define VF_UI_MAX_VERTS 4096

static int               g_gl_ready  = 0;
static GLuint            g_prog      = 0;
static GLuint            g_ui_vao    = 0;
static GLuint            g_ui_vbo    = 0;
static GLuint            g_cube_vao  = 0;
static GLuint            g_cube_vbo  = 0;
static gl46_mesh_entry_t g_cache[VF_GL_CACHE_MAX];

static const char *VS_SRC =
    "#version 460 core\n"
    "layout(location = 0) in vec3 aPos;\n"
    "layout(location = 1) in vec4 aCol;\n"
    "layout(location = 0) uniform mat4 uMVP;\n"
    "out vec4 vCol;\n"
    "void main() {\n"
    "    gl_Position = uMVP * vec4(aPos, 1.0);\n"
    "    vCol = aCol;\n"
    "}\n";

static const char *FS_SRC =
    "#version 460 core\n"
    "in vec4 vCol;\n"
    "out vec4 FragColor;\n"
    "void main() {\n"
    "    FragColor = vCol;\n"
    "}\n";

static uint32_t pack_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}

static void init_unit_cube_vao(void) {
    /* Unit cube [-1..+1]^3 with per-face directional shading encoded in white/gray vertex colors */
    static const float F[6][18] = {
        { 1,-1,-1,  1, 1,-1,  1, 1, 1,   1,-1,-1,  1, 1, 1,  1,-1, 1 }, /* +X */
        {-1,-1, 1, -1, 1, 1, -1, 1,-1,  -1,-1, 1, -1, 1,-1, -1,-1,-1 }, /* -X */
        {-1, 1, 1,  1, 1, 1,  1, 1,-1,  -1, 1, 1,  1, 1,-1, -1, 1,-1 }, /* +Y */
        {-1,-1,-1,  1,-1,-1,  1,-1, 1,  -1,-1,-1,  1,-1, 1, -1,-1, 1 }, /* -Y */
        {-1,-1, 1,  1,-1, 1,  1, 1, 1,  -1,-1, 1,  1, 1, 1, -1, 1, 1 }, /* +Z */
        { 1,-1,-1, -1,-1,-1, -1, 1,-1,   1,-1,-1, -1, 1,-1,  1, 1,-1 }  /* -Z */
    };
    static const uint8_t SHADE[6] = { 210, 200, 255, 170, 240, 220 };
    gl46_vtx_t verts[36];
    for (int f = 0; f < 6; ++f) {
        uint32_t c = pack_rgba(SHADE[f], SHADE[f], SHADE[f], 255);
        for (int v = 0; v < 6; ++v) {
            verts[f * 6 + v] = (gl46_vtx_t){ F[f][v*3], F[f][v*3+1], F[f][v*3+2], c };
        }
    }
    p_glCreateBuffers(1, &g_cube_vbo);
    p_glNamedBufferStorage(g_cube_vbo, sizeof(verts), verts, 0);
    p_glCreateVertexArrays(1, &g_cube_vao);
    p_glVertexArrayVertexBuffer(g_cube_vao, 0, g_cube_vbo, 0, sizeof(gl46_vtx_t));
    p_glVertexArrayAttribFormat(g_cube_vao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    p_glVertexArrayAttribBinding(g_cube_vao, 0, 0);
    p_glEnableVertexArrayAttrib(g_cube_vao, 0);
    p_glVertexArrayAttribFormat(g_cube_vao, 1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 12);
    p_glVertexArrayAttribBinding(g_cube_vao, 1, 0);
    p_glEnableVertexArrayAttrib(g_cube_vao, 1);
}

int vf_gl46_items_init(void) {
    if (g_gl_ready) return 0;

    LOAD_GL(glCreateBuffers);
    LOAD_GL(glNamedBufferStorage);
    LOAD_GL(glNamedBufferSubData);
    LOAD_GL(glDeleteBuffers);
    LOAD_GL(glCreateVertexArrays);
    LOAD_GL(glDeleteVertexArrays);
    LOAD_GL(glVertexArrayVertexBuffer);
    LOAD_GL(glVertexArrayAttribFormat);
    LOAD_GL(glVertexArrayAttribBinding);
    LOAD_GL(glEnableVertexArrayAttrib);
    LOAD_GL(glBindVertexArray);
    LOAD_GL(glCreateShader);
    LOAD_GL(glShaderSource);
    LOAD_GL(glCompileShader);
    LOAD_GL(glDeleteShader);
    LOAD_GL(glCreateProgram);
    LOAD_GL(glAttachShader);
    LOAD_GL(glLinkProgram);
    LOAD_GL(glUseProgram);
    LOAD_GL(glDeleteProgram);
    LOAD_GL(glProgramUniformMatrix4fv);
    LOAD_GL(glDrawArrays);
    LOAD_GL(glEnable);
    LOAD_GL(glDisable);
    LOAD_GL(glBlendFunc);
    LOAD_GL(glViewport);
    LOAD_GL(glClear);
    LOAD_GL(glGetIntegerv);

    GLuint vs = p_glCreateShader(GL_VERTEX_SHADER);
    p_glShaderSource(vs, 1, &VS_SRC, NULL);
    p_glCompileShader(vs);

    GLuint fs = p_glCreateShader(GL_FRAGMENT_SHADER);
    p_glShaderSource(fs, 1, &FS_SRC, NULL);
    p_glCompileShader(fs);

    g_prog = p_glCreateProgram();
    p_glAttachShader(g_prog, vs);
    p_glAttachShader(g_prog, fs);
    p_glLinkProgram(g_prog);
    p_glDeleteShader(vs);
    p_glDeleteShader(fs);

    /* Dynamic UI / Dynamic lines VAO */
    p_glCreateBuffers(1, &g_ui_vbo);
    p_glNamedBufferStorage(g_ui_vbo, VF_UI_MAX_VERTS * (GLsizeiptr)sizeof(gl46_vtx_t), NULL, GL_DYNAMIC_STORAGE_BIT);
    p_glCreateVertexArrays(1, &g_ui_vao);
    p_glVertexArrayVertexBuffer(g_ui_vao, 0, g_ui_vbo, 0, sizeof(gl46_vtx_t));
    p_glVertexArrayAttribFormat(g_ui_vao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    p_glVertexArrayAttribBinding(g_ui_vao, 0, 0);
    p_glEnableVertexArrayAttrib(g_ui_vao, 0);
    p_glVertexArrayAttribFormat(g_ui_vao, 1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 12);
    p_glVertexArrayAttribBinding(g_ui_vao, 1, 0);
    p_glEnableVertexArrayAttrib(g_ui_vao, 1);

    init_unit_cube_vao();

    memset(g_cache, 0, sizeof(g_cache));
    g_gl_ready = 1;
    return 0;
}

void vf_gl46_items_shutdown(void) {
    if (!g_gl_ready) return;
    for (int i = 0; i < VF_GL_CACHE_MAX; ++i) {
        if (g_cache[i].valid) {
            p_glDeleteVertexArrays(1, &g_cache[i].vao);
            p_glDeleteBuffers(1, &g_cache[i].vbo);
        }
    }
    if (g_ui_vao)   p_glDeleteVertexArrays(1, &g_ui_vao);
    if (g_ui_vbo)   p_glDeleteBuffers(1, &g_ui_vbo);
    if (g_cube_vao) p_glDeleteVertexArrays(1, &g_cube_vao);
    if (g_cube_vbo) p_glDeleteBuffers(1, &g_cube_vbo);
    if (g_prog)     p_glDeleteProgram(g_prog);
    g_prog = 0;
    g_gl_ready = 0;
}

static const gl46_mesh_entry_t *get_or_bake_mesh(const vf_c_weapon_item_t *item) {
    for (int i = 0; i < VF_GL_CACHE_MAX; ++i) {
        if (g_cache[i].valid && g_cache[i].hash == item->content_hash) {
            return &g_cache[i];
        }
    }

    int slot = -1;
    for (int i = 0; i < VF_GL_CACHE_MAX; ++i) {
        if (!g_cache[i].valid) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        p_glDeleteVertexArrays(1, &g_cache[0].vao);
        p_glDeleteBuffers(1, &g_cache[0].vbo);
    }

    vf_sdf_sword_params_t p;
    memset(&p, 0, sizeof(p));
    for (int i = 0; i < 7; ++i) p.ores[i] = item->ores[i];
    p.length_scale = (item->weapon_class == 2) ? 1.25f : 1.0f;
    p.width_scale  = (item->weapon_class == 3 || item->weapon_class == 5) ? 1.2f : 1.0f;
    p.guard_scale  = (item->weapon_class == 1) ? 1.4f : 1.0f;
    p.curve        = (item->weapon_class == 4) ? 0.22f : 0.0f;
    p.fuller_depth = 0.8f;
    p.seed         = 101u;

    enum { MAX_Q = 16384 };
    vf_svo_quad_t *quads = (vf_svo_quad_t *)malloc(sizeof(vf_svo_quad_t) * MAX_Q);
    if (!quads) return NULL;
    uint32_t qcnt = vf_sdf_bake_weapon_surface(item->weapon_class, &p, quads, MAX_Q, NULL);
    if (qcnt == 0) { free(quads); return NULL; }

    gl46_vtx_t *verts = (gl46_vtx_t *)malloc(sizeof(gl46_vtx_t) * qcnt * 6u);
    if (!verts) { free(quads); return NULL; }

    float zc = (item->weapon_class == 5) ? 15.5f : 7.5f;
    uint32_t vc = 0;
    for (uint32_t i = 0; i < qcnt; ++i) {
        float x0 = (float)quads[i].x - 31.5f, x1 = x0 + 1.0f;
        float y0 = (float)quads[i].y,         y1 = y0 + 1.0f;
        float z0 = (float)quads[i].z - zc,    z1 = z0 + 1.0f;
        uint8_t f = quads[i].face;
        uint32_t face_dim = (f == 0 || f == 1) ? 205u : ((f == 2 || f == 3) ? 245u : 230u);
        uint32_t rgba = vf_ore_palette_rgba(quads[i].material, (uint8_t)((quads[i].shade * face_dim) >> 8));

        gl46_vtx_t v0, v1, v2, v3;
        switch (f) {
            case 0: v0=(gl46_vtx_t){x1,y0,z0,rgba}; v1=(gl46_vtx_t){x1,y1,z0,rgba}; v2=(gl46_vtx_t){x1,y1,z1,rgba}; v3=(gl46_vtx_t){x1,y0,z1,rgba}; break;
            case 1: v0=(gl46_vtx_t){x0,y0,z1,rgba}; v1=(gl46_vtx_t){x0,y1,z1,rgba}; v2=(gl46_vtx_t){x0,y1,z0,rgba}; v3=(gl46_vtx_t){x0,y0,z0,rgba}; break;
            case 2: v0=(gl46_vtx_t){x0,y1,z1,rgba}; v1=(gl46_vtx_t){x1,y1,z1,rgba}; v2=(gl46_vtx_t){x1,y1,z0,rgba}; v3=(gl46_vtx_t){x0,y1,z0,rgba}; break;
            case 3: v0=(gl46_vtx_t){x0,y0,z0,rgba}; v1=(gl46_vtx_t){x1,y0,z0,rgba}; v2=(gl46_vtx_t){x1,y0,z1,rgba}; v3=(gl46_vtx_t){x0,y0,z1,rgba}; break;
            case 4: v0=(gl46_vtx_t){x0,y0,z1,rgba}; v1=(gl46_vtx_t){x1,y0,z1,rgba}; v2=(gl46_vtx_t){x1,y1,z1,rgba}; v3=(gl46_vtx_t){x0,y1,z1,rgba}; break;
            default:v0=(gl46_vtx_t){x1,y0,z0,rgba}; v1=(gl46_vtx_t){x0,y0,z0,rgba}; v2=(gl46_vtx_t){x0,y1,z0,rgba}; v3=(gl46_vtx_t){x1,y1,z0,rgba}; break;
        }
        verts[vc++] = v0; verts[vc++] = v1; verts[vc++] = v2;
        verts[vc++] = v0; verts[vc++] = v2; verts[vc++] = v3;
    }

    GLuint vao = 0, vbo = 0;
    p_glCreateBuffers(1, &vbo);
    p_glNamedBufferStorage(vbo, (GLsizeiptr)(vc * sizeof(gl46_vtx_t)), verts, 0);

    p_glCreateVertexArrays(1, &vao);
    p_glVertexArrayVertexBuffer(vao, 0, vbo, 0, sizeof(gl46_vtx_t));
    p_glVertexArrayAttribFormat(vao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    p_glVertexArrayAttribBinding(vao, 0, 0);
    p_glEnableVertexArrayAttrib(vao, 0);

    p_glVertexArrayAttribFormat(vao, 1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 12);
    p_glVertexArrayAttribBinding(vao, 1, 0);
    p_glEnableVertexArrayAttrib(vao, 1);

    free(verts);
    free(quads);

    g_cache[slot].valid      = 1;
    g_cache[slot].hash       = item->content_hash;
    g_cache[slot].vao        = vao;
    g_cache[slot].vbo        = vbo;
    g_cache[slot].vert_count = (GLsizei)vc;
    return &g_cache[slot];
}

static void mat4_identity(float m[16]) {
    memset(m, 0, sizeof(float) * 16);
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void mat4_mul(const float a[16], const float b[16], float out[16]) {
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            out[col * 4 + row] =
                a[0 * 4 + row] * b[col * 4 + 0] +
                a[1 * 4 + row] * b[col * 4 + 1] +
                a[2 * 4 + row] * b[col * 4 + 2] +
                a[3 * 4 + row] * b[col * 4 + 3];
        }
    }
}

static void mat4_persp(float fov_deg, float aspect, float zn, float zf, float m[16]) {
    memset(m, 0, sizeof(float) * 16);
    float f = 1.0f / tanf(fov_deg * 0.0174532925f * 0.5f);
    m[0]  = f / aspect;
    m[5]  = f;
    m[10] = (zf + zn) / (zn - zf);
    m[11] = -1.0f;
    m[14] = (2.0f * zf * zn) / (zn - zf);
}

static void mat4_trs_quat(float tx, float ty, float tz,
                          float qx, float qy, float qz, float qw,
                          float sx, float sy, float sz, float m[16])
{
    float xx = qx*qx, yy = qy*qy, zz = qz*qz;
    float xy = qx*qy, xz = qx*qz, yz = qy*qz;
    float wx = qw*qx, wy = qw*qy, wz = qw*qz;

    m[0] = (1.0f - 2.0f*(yy + zz)) * sx; m[1] = (2.0f*(xy + wz)) * sx;        m[2]  = (2.0f*(xz - wy)) * sx;        m[3]  = 0.0f;
    m[4] = (2.0f*(xy - wz)) * sy;        m[5] = (1.0f - 2.0f*(xx + zz)) * sy; m[6]  = (2.0f*(yz + wx)) * sy;        m[7]  = 0.0f;
    m[8] = (2.0f*(xz + wy)) * sz;        m[9] = (2.0f*(yz - wx)) * sz;        m[10] = (1.0f - 2.0f*(xx + yy)) * sz; m[11] = 0.0f;
    m[12]= tx;                           m[13]= ty;                           m[14] = tz;                           m[15] = 1.0f;
}

static void mat4_rot_yxz(float rx_deg, float ry_deg, float rz_deg, float m[16]) {
    float hx = rx_deg * 0.0174532925f * 0.5f;
    float hy = ry_deg * 0.0174532925f * 0.5f;
    float hz = rz_deg * 0.0174532925f * 0.5f;
    float cx = cosf(hx), sx = sinf(hx), cy = cosf(hy), sy = sinf(hy), cz = cosf(hz), sz = sinf(hz);
    float qw = cy*cx*cz + sy*sx*sz, qx = cy*sx*cz + sy*cx*sz, qy = sy*cx*cz - cy*sx*sz, qz = cy*cx*sz - sy*sx*cz;
    mat4_trs_quat(0, 0, 0, qx, qy, qz, qw, 1, 1, 1, m);
}

static void build_ground_model_mat(float tx, float ty, float tz, float yaw_deg, float s, float m[16]) {
    float r = yaw_deg * 0.0174532925f;
    float c = cosf(r), sn = sinf(r);
    memset(m, 0, sizeof(float) * 16);
    m[0]  =  c * s; m[1]  = 0.0f; m[2]  = -sn * s;
    m[4]  = sn * s; m[5]  = 0.0f; m[6]  =   c * s;
    m[8]  =   0.0f; m[9]  =   -s; m[10] =    0.0f;
    m[12] =     tx; m[13] =   ty; m[14] =      tz;
    m[15] = 1.0f;
}

void vf_gl46_render_ground_items(const float *view_proj_16, float cam_x, float cam_y, float cam_z) {
    if (!view_proj_16) return;
    if (!g_gl_ready && vf_gl46_items_init() != 0) return;

    int cap = 0;
    const vf_ground_item_t *pool = vf_inv_get_ground_pool(&cap);
    if (!pool || vf_inv_get_ground_count() == 0) return;

    GLint prev_prog = 0, prev_vao = 0;
    p_glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    p_glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);

    p_glEnable(GL_DEPTH_TEST);
    p_glDisable(GL_CULL_FACE);
    p_glUseProgram(g_prog);

    for (int i = 0; i < cap; ++i) {
        if (!pool[i].active) continue;
        const gl46_mesh_entry_t *mesh = get_or_bake_mesh(&pool[i].item);
        if (!mesh || mesh->vert_count <= 0) continue;

        float scale = (pool[i].item.weapon_class == 2) ? 0.018f : (1.0f / 64.0f);
        float model[16], mvp[16];
        build_ground_model_mat(pool[i].x - cam_x, pool[i].y - cam_y, pool[i].z - cam_z,
                               pool[i].yaw_deg, scale, model);
        mat4_mul(view_proj_16, model, mvp);

        p_glProgramUniformMatrix4fv(g_prog, 0, 1, GL_FALSE, mvp);
        p_glBindVertexArray(mesh->vao);
        p_glDrawArrays(GL_TRIANGLES, 0, mesh->vert_count);
    }

    p_glEnable(GL_CULL_FACE);
    p_glBindVertexArray((GLuint)prev_vao);
    p_glUseProgram((GLuint)prev_prog);
}

/* ======================== Combat Inventory UI (GL 4.6 DSA) ======================== */

typedef struct ui_batch {
    gl46_vtx_t v[VF_UI_MAX_VERTS];
    int        cnt;
} ui_batch_t;

static void ui_quad_grad(ui_batch_t *b, float x0, float y0, float x1, float y1,
                         uint32_t c_top, uint32_t c_bot)
{
    if (b->cnt + 6 > VF_UI_MAX_VERTS) return;
    /* NDC: x in [-1..1], y in [-1..1] (y1 > y0 top) */
    b->v[b->cnt++] = (gl46_vtx_t){x0, y0, 0, c_bot};
    b->v[b->cnt++] = (gl46_vtx_t){x1, y0, 0, c_bot};
    b->v[b->cnt++] = (gl46_vtx_t){x1, y1, 0, c_top};
    b->v[b->cnt++] = (gl46_vtx_t){x0, y0, 0, c_bot};
    b->v[b->cnt++] = (gl46_vtx_t){x1, y1, 0, c_top};
    b->v[b->cnt++] = (gl46_vtx_t){x0, y1, 0, c_top};
}

static void ui_border(ui_batch_t *b, float x0, float y0, float x1, float y1,
                      float tx, float ty, uint32_t col)
{
    ui_quad_grad(b, x0,      y1 - ty, x1,      y1,      col, col); /* Top */
    ui_quad_grad(b, x0,      y0,      x1,      y0 + ty, col, col); /* Bottom */
    ui_quad_grad(b, x0,      y0,      x0 + tx, y1,      col, col); /* Left */
    ui_quad_grad(b, x1 - tx, y0,      x1,      y1,      col, col); /* Right */
}

static void ui_corner_brackets(ui_batch_t *b, float x0, float y0, float x1, float y1,
                               float len_x, float len_y, float tx, float ty, uint32_t col)
{
    ui_quad_grad(b, x0, y1 - ty, x0 + len_x, y1, col, col);
    ui_quad_grad(b, x0, y1 - len_y, x0 + tx, y1, col, col);
    ui_quad_grad(b, x1 - len_x, y1 - ty, x1, y1, col, col);
    ui_quad_grad(b, x1 - tx, y1 - len_y, x1, y1, col, col);
    ui_quad_grad(b, x0, y0, x0 + len_x, y0 + ty, col, col);
    ui_quad_grad(b, x0, y0, x0 + tx, y0 + len_y, col, col);
    ui_quad_grad(b, x1 - len_x, y0, x1, y0 + ty, col, col);
    ui_quad_grad(b, x1 - tx, y0, x1, y0 + len_y, col, col);
}

void vf_gl46_render_combat_inventory(int fb_w, int fb_h, float norm_mx, float norm_my,
                                     float time_sec, int hovered_slot)
{
    if (fb_w <= 0 || fb_h <= 0) return;
    if (!g_gl_ready && vf_gl46_items_init() != 0) return;

    GLint prev_prog = 0, prev_vao = 0, prev_vp[4] = {0};
    p_glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    p_glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    p_glGetIntegerv(GL_VIEWPORT, prev_vp);

    p_glViewport(0, 0, fb_w, fb_h);
    p_glDisable(GL_DEPTH_TEST);
    p_glDisable(GL_CULL_FACE);
    p_glEnable(GL_BLEND);
    p_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    p_glUseProgram(g_prog);

    float px_x = 2.0f / (float)fb_w;
    float px_y = 2.0f / (float)fb_h;

    static ui_batch_t batch;
    batch.cnt = 0;

    /* 1. Architectural backdrop: deep obsidian-wine gradient */
    ui_quad_grad(&batch, -1.0f, -1.0f, 1.0f, 1.0f,
                 pack_rgba(12, 13, 18, 224), pack_rgba(18, 10, 14, 232));

    /* 40% reserve zone cleanly to the left of the character (x: -0.50 .. +0.24, y: -0.92 .. +0.86) */
    ui_quad_grad(&batch, -0.50f, -0.92f, 0.24f, 0.86f,
                 pack_rgba(18, 19, 26, 195), pack_rgba(14, 15, 20, 210));
    ui_border(&batch, -0.50f, -0.92f, 0.24f, 0.86f, px_x, px_y, pack_rgba(62, 66, 78, 160));
    ui_corner_brackets(&batch, -0.50f, -0.92f, 0.24f, 0.86f,
                       0.040f, 0.060f, px_x * 2.0f, px_y * 2.0f, pack_rgba(212, 175, 55, 220));

    /* 2. Left 3 weapon slots (x: -0.96 .. -0.54) */
    int active_slot = vf_inv_get_active_slot();
    for (int s = 0; s < 3; ++s) {
        float y1 = 0.86f - (float)s * 0.60f;
        float y0 = y1 - 0.54f;
        float x0 = -0.96f, x1 = -0.54f;
        int is_act = (s == active_slot);
        int is_hov = (s == hovered_slot);

        uint32_t bg_top = is_act ? pack_rgba(68, 16, 24, 230) : (is_hov ? pack_rgba(36, 28, 34, 225) : pack_rgba(20, 22, 29, 215));
        uint32_t bg_bot = is_act ? pack_rgba(32, 10, 16, 235) : pack_rgba(14, 15, 20, 225);
        ui_quad_grad(&batch, x0, y0, x1, y1, bg_top, bg_bot);

        uint32_t brd = (is_act || is_hov) ? pack_rgba(212, 175, 55, 255) : pack_rgba(74, 78, 92, 200);
        ui_border(&batch, x0, y0, x1, y1, px_x * (is_act ? 2.0f : 1.0f), px_y * (is_act ? 2.0f : 1.0f), brd);
        /* Accent left bar */
        ui_quad_grad(&batch, x0, y0, x0 + px_x * 5.0f, y1,
                     is_act ? pack_rgba(212, 175, 55, 255) : pack_rgba(88, 17, 26, 255),
                     is_act ? pack_rgba(212, 175, 55, 255) : pack_rgba(88, 17, 26, 255));
    }

    float id[16];
    mat4_identity(id);
    p_glNamedBufferSubData(g_ui_vbo, 0, (GLsizeiptr)(batch.cnt * (int)sizeof(gl46_vtx_t)), batch.v);
    p_glProgramUniformMatrix4fv(g_prog, 0, 1, GL_FALSE, id);
    p_glBindVertexArray(g_ui_vao);
    p_glDrawArrays(GL_TRIANGLES, 0, batch.cnt);

    /* 3. Render real 3D weapon VBO inside each occupied left slot via dedicated glViewport */
    p_glEnable(GL_DEPTH_TEST);
    for (int s = 0; s < 3; ++s) {
        if (s == hovered_slot) continue; /* Hovered cell shows inline stats & ores instead of mini 3D mesh */
        const vf_c_weapon_item_t *it = vf_inv_get_slot(s);
        if (!it || !it->occupied) continue;
        const gl46_mesh_entry_t *mesh = get_or_bake_mesh(it);
        if (!mesh || mesh->vert_count <= 0) continue;

        float y1 = 0.86f - (float)s * 0.60f;
        float y0 = y1 - 0.54f;
        float x0 = -0.96f, x1 = -0.54f;

        int vx = (int)((x0 * 0.5f + 0.5f) * fb_w);
        int vy = (int)((y0 * 0.5f + 0.5f) * fb_h);
        int vw = (int)(((x1 - x0) * 0.5f) * fb_w);
        int vh = (int)(((y1 - y0) * 0.5f) * fb_h);
        if (vw <= 4 || vh <= 4) continue;

        p_glViewport(vx, vy, vw, vh);
        p_glClear(GL_DEPTH_BUFFER_BIT);

        float proj[16], view[16], rot[16], tmp[16], mvp[16];
        mat4_persp(34.0f, (float)vw / (float)vh, 0.1f, 20.0f, proj);

        /* Auto-fit weapon size: Spear (256 tall) vs 128-tall weapons */
        float w_scale = (it->weapon_class == 2) ? (1.0f / 256.0f) * 1.45f : (1.0f / 128.0f) * 1.55f;
        float y_mid   = (it->weapon_class == 2) ? 128.0f : 64.0f;

        float hov_yaw = (s == hovered_slot) ? (norm_mx * 35.0f) : 0.0f;
        float hov_pit = (s == hovered_slot) ? (norm_my * 16.0f) : 0.0f;
        float idle_yaw = 32.0f + sinf(time_sec * 1.2f + (float)s * 1.7f) * 10.0f + hov_yaw;
        float tilt_z   = (it->weapon_class == 1) ? 0.0f : 38.0f; /* Showcase diagonal angle */

        mat4_rot_yxz(12.0f + hov_pit, idle_yaw, tilt_z, rot);
        /* View translation: place centered weapon cleanly in viewport */
        float center_shift[16];
        mat4_trs_quat(0.0f, -y_mid * w_scale, 0.0f, 0, 0, 0, 1, w_scale, w_scale, w_scale, center_shift);
        mat4_trs_quat(0.0f, 0.0f, -2.55f, 0, 0, 0, 1, 1, 1, 1, view);

        mat4_mul(rot, center_shift, tmp);
        mat4_mul(view, tmp, mvp);
        mat4_mul(proj, mvp, tmp);

        p_glProgramUniformMatrix4fv(g_prog, 0, 1, GL_FALSE, tmp);
        p_glBindVertexArray(mesh->vao);
        p_glDrawArrays(GL_TRIANGLES, 0, mesh->vert_count);
    }

    /* 4. Right side: Hovered weapon 3D showcase OR white albino 3D character */
    int char_vx = (int)(fb_w * 0.63f);
    int char_vy = (int)(fb_h * 0.04f);
    int char_vw = (int)(fb_w * 0.36f);
    int char_vh = (int)(fb_h * 0.92f);
    if (char_vw > 8 && char_vh > 8) {
        p_glViewport(char_vx, char_vy, char_vw, char_vh);
        p_glClear(GL_DEPTH_BUFFER_BIT);

        const vf_c_weapon_item_t *hov_it = (hovered_slot >= 0 && hovered_slot < 3) ? vf_inv_get_slot(hovered_slot) : NULL;
        if (hov_it && hov_it->occupied) {
            const gl46_mesh_entry_t *mesh = get_or_bake_mesh(hov_it);
            if (mesh && mesh->vert_count > 0) {
                float proj[16], view[16], rot[16], center_shift[16], tmp[16], mvp[16];
                mat4_persp(34.0f, (float)char_vw / (float)char_vh, 0.1f, 30.0f, proj);

                /* Golden 8-ray showcase pedestal under the inspected weapon */
                static gl46_vtx_t pod_w[16];
                uint32_t gold = pack_rgba(212, 175, 55, 210);
                for (int r = 0; r < 8; ++r) {
                    float ang = (float)r * (3.14159265f * 0.25f);
                    pod_w[r * 2 + 0] = (gl46_vtx_t){ 0.0f, -0.95f, 0.0f, gold };
                    pod_w[r * 2 + 1] = (gl46_vtx_t){ sinf(ang) * 0.72f, -0.95f, cosf(ang) * 0.72f, gold };
                }
                mat4_trs_quat(0.0f, 0.0f, -3.55f, 0, 0, 0, 1, 1, 1, 1, view);
                mat4_mul(proj, view, tmp);
                p_glNamedBufferSubData(g_ui_vbo, 0, sizeof(pod_w), pod_w);
                p_glProgramUniformMatrix4fv(g_prog, 0, 1, GL_FALSE, tmp);
                p_glBindVertexArray(g_ui_vao);
                p_glDrawArrays(GL_LINES, 0, 16);

                /* Large crisp 3D inspection of the weapon (auto-fitted, interactive with mouse) */
                float w_scale = (hov_it->weapon_class == 2) ? (1.0f / 256.0f) * 2.15f : (1.0f / 128.0f) * 2.15f;
                float y_mid   = (hov_it->weapon_class == 2) ? 128.0f : 64.0f;
                float spin_y  = time_sec * 36.0f + norm_mx * 55.0f;
                float tilt_x  = 14.0f + norm_my * 22.0f;
                float tilt_z  = (hov_it->weapon_class == 1) ? 0.0f : 18.0f;

                mat4_rot_yxz(tilt_x, spin_y, tilt_z, rot);
                mat4_trs_quat(0.0f, -y_mid * w_scale, 0.0f, 0, 0, 0, 1, w_scale, w_scale, w_scale, center_shift);
                mat4_mul(rot, center_shift, tmp);
                mat4_mul(view, tmp, mvp);
                mat4_mul(proj, mvp, tmp);

                p_glProgramUniformMatrix4fv(g_prog, 0, 1, GL_FALSE, tmp);
                p_glBindVertexArray(mesh->vao);
                p_glDrawArrays(GL_TRIANGLES, 0, mesh->vert_count);
            }
        } else {

        static float prev_t = -1.0f;
        float real_dt = (prev_t < 0.0f || time_sec < prev_t) ? 0.016f : (time_sec - prev_t);
        prev_t = time_sec;
        if (real_dt < 0.0005f) real_dt = 0.0005f;
        if (real_dt > 0.05f)   real_dt = 0.05f;

        /* Step smooth calm demo animations (idle/look -> walk -> crouch -> idle) */
        int phase_idx = ((int)(time_sec / 4.5f)) % 4;
        vf_anim_live_input_t demo_in;
        memset(&demo_in, 0, sizeof(demo_in));
        demo_in.dt        = real_dt;
        demo_in.on_ground = 1;
        demo_in.yaw_deg   = sinf(time_sec * 0.9f) * 16.0f;
        demo_in.pitch_deg = cosf(time_sec * 0.7f) * 10.0f;
        if (phase_idx == 1) { demo_in.vel_z = 2.6f; }
        else if (phase_idx == 2) { demo_in.vel_z = 5.2f; demo_in.sprinting = 1; }
        else if (phase_idx == 3) { demo_in.crouching = 1; }

        int prev_mode = vf_anim_get_mode();
        vf_anim_set_mode(VF_ANIM_MODE_LIVE);
        vf_anim_step_live(&demo_in);
        vf_anim_pose_out_t pose;
        vf_anim_eval_pose(&pose);
        vf_anim_set_mode(prev_mode);

        float proj[16], view[16], vp[16];
        mat4_persp(36.0f, (float)char_vw / (float)char_vh, 0.1f, 30.0f, proj);
        /* Turned slightly left-side (-28 deg around Y) facing forward toward player */
        float cam_rot[16], cam_tr[16];
        mat4_rot_yxz(-10.0f, 152.0f, 0.0f, cam_rot); /* 180 - 28 = 152 deg so +Z front faces camera slightly left-side */
        mat4_trs_quat(0.0f, -0.95f, -3.95f, 0, 0, 0, 1, 1, 1, 1, cam_tr);
        mat4_mul(cam_tr, cam_rot, view);
        mat4_mul(proj, view, vp);

        /* Golden 8-ray pedestal under the character */
        static gl46_vtx_t pod[16];
        uint32_t gold = pack_rgba(212, 175, 55, 210);
        for (int r = 0; r < 8; ++r) {
            float ang = (float)r * (3.14159265f * 0.25f);
            pod[r * 2 + 0] = (gl46_vtx_t){ 0.0f, 0.005f, 0.0f, gold };
            pod[r * 2 + 1] = (gl46_vtx_t){ sinf(ang) * 0.72f, 0.005f, cosf(ang) * 0.72f, gold };
        }
        p_glNamedBufferSubData(g_ui_vbo, 0, sizeof(pod), pod);
        p_glProgramUniformMatrix4fv(g_prog, 0, 1, GL_FALSE, vp);
        p_glBindVertexArray(g_ui_vao);
        p_glDrawArrays(GL_LINES, 0, 16);

        /* Render the 6 straight cuboids via unit cube VAO */
        static const float HX[6] = { 0.250f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };
        static const float HY[6] = { 0.375f, 0.250f, 0.375f, 0.375f, 0.375f, 0.375f };
        static const float HZ[6] = { 0.125f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };

        p_glBindVertexArray(g_cube_vao);
        for (int b = 0; b < 6; ++b) {
            const vf_bone_xform_t *bf = &pose.bones[b];
            float model[16], mvp[16];
            mat4_trs_quat(bf->pos_x, bf->pos_y, bf->pos_z,
                          bf->qx, bf->qy, bf->qz, bf->qw,
                          HX[b] * bf->scale_x, HY[b] * bf->scale_y, HZ[b] * bf->scale_z, model);
            mat4_mul(vp, model, mvp);
            p_glProgramUniformMatrix4fv(g_prog, 0, 1, GL_FALSE, mvp);
            p_glDrawArrays(GL_TRIANGLES, 0, 36);
        }
        }
    }

    p_glEnable(GL_CULL_FACE);
    p_glDisable(GL_BLEND);
    p_glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    p_glBindVertexArray((GLuint)prev_vao);
    p_glUseProgram((GLuint)prev_prog);
}

void vf_gl46_render_duelists(const float *view_proj_16, float cam_x, float cam_y, float cam_z) {
    if (!view_proj_16) return;
    if (!g_gl_ready && vf_gl46_items_init() != 0) return;

    int cap = 0;
    const vf_duelist_t *pool = vf_duelist_get_pool(&cap);
    if (!pool) return;

    int any = 0;
    for (int i = 0; i < cap; ++i) { if (pool[i].active) { any = 1; break; } }
    if (!any) return;

    GLint prev_prog = 0, prev_vao = 0;
    p_glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    p_glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);

    p_glEnable(GL_DEPTH_TEST);
    p_glDisable(GL_CULL_FACE);
    p_glUseProgram(g_prog);

    /* Base human half-extents & local offsets (straight albino body) */
    static const float HX[6] = { 0.250f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };
    static const float HY[6] = { 0.375f, 0.250f, 0.375f, 0.375f, 0.375f, 0.375f };
    static const float HZ[6] = { 0.125f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };

    /* Sector windup arm poses (blunt, unmistakable 8-directional telegraph!) */
    static const float WINDUP_RX[8] = { -160.0f, -135.0f, -90.0f, -45.0f, -20.0f, -45.0f, -90.0f, -135.0f };
    static const float WINDUP_RZ[8] = {    0.0f,   45.0f,  70.0f,  45.0f,   0.0f, -45.0f, -70.0f,  -45.0f };

    for (int i = 0; i < cap; ++i) {
        const vf_duelist_t *d = &pool[i];
        if (!d->active) continue;

        float body_rot[16], body_tr[16], body_mat[16];
        mat4_rot_yxz(0.0f, d->yaw_deg, 0.0f, body_rot);
        mat4_trs_quat(d->x - cam_x, d->y - cam_y, d->z - cam_z, 0, 0, 0, 1, 1, 1, 1, body_tr);
        mat4_mul(body_tr, body_rot, body_mat);

        /* Compute blunt right-arm attack rotation */
        float arm_rx = -15.0f, arm_rz = -10.0f;
        uint8_t sec = d->atk_sector & 7u;
        if (d->phase == VF_DUEL_WINDUP) {
            arm_rx = WINDUP_RX[sec];
            arm_rz = WINDUP_RZ[sec];
        } else if (d->phase == VF_DUEL_ACTIVE) {
            arm_rx = -85.0f;
            arm_rz = -WINDUP_RZ[sec] * 0.35f;
        } else if (d->phase == VF_DUEL_RECOVERY) {
            arm_rx = -45.0f;
            arm_rz = -10.0f;
        }

        /* Draw 6 albino body cuboids */
        p_glBindVertexArray(g_cube_vao);
        float arm_r_world[16];
        for (int b = 0; b < 6; ++b) {
            float lmat[16], scl[16], loc[16], wmat[16], mvp[16];
            float px = 0.0f, py = 1.125f, pz = 0.0f;
            float rx = 0.0f, rz = 0.0f;
            if (b == 1)      { py = 1.75f; }
            else if (b == 2) { px = -0.375f; py = 1.125f; rx = arm_rx; rz = arm_rz; }
            else if (b == 3) { px =  0.375f; py = 1.125f; rz = 10.0f; }
            else if (b == 4) { px = -0.125f; py = 0.375f; }
            else if (b == 5) { px =  0.125f; py = 0.375f; }

            if (b == 2) {
                /* Rotate ArmR around shoulder pivot (py = 1.42m) */
                float sh_tr[16], sh_rot[16], drop[16];
                mat4_trs_quat(-0.375f, 1.42f, 0.0f, 0, 0, 0, 1, 1, 1, 1, sh_tr);
                mat4_rot_yxz(rx, 0.0f, rz, sh_rot);
                mat4_trs_quat(0.0f, -0.30f, 0.0f, 0, 0, 0, 1, 1, 1, 1, drop);
                mat4_mul(sh_rot, drop, lmat);
                mat4_mul(sh_tr, lmat, loc);
                mat4_mul(body_mat, loc, arm_r_world);
                mat4_trs_quat(0, 0, 0, 0, 0, 0, 1, HX[b], HY[b], HZ[b], scl);
                mat4_mul(arm_r_world, scl, wmat);
            } else {
                /* simple TRS */
                mat4_rot_yxz(rx, 0.0f, rz, lmat);
                mat4_trs_quat(px, py, pz, 0, 0, 0, 1, HX[b], HY[b], HZ[b], scl);
                mat4_mul(scl, lmat, loc);
                mat4_mul(body_mat, loc, wmat);
            }
            mat4_mul(view_proj_16, wmat, mvp);
            p_glProgramUniformMatrix4fv(g_prog, 0, 1, GL_FALSE, mvp);
            p_glDrawArrays(GL_TRIANGLES, 0, 36);
        }

        /* Draw duelist's 2x7-ore Sword attached to ArmR hand! */
        vf_c_weapon_item_t sword;
        memset(&sword, 0, sizeof(sword));
        sword.occupied = 1;
        sword.weapon_class = 0;
        for (int k = 0; k < 7; ++k) sword.ores[k] = d->ores[k];
        sword.content_hash = 0xD0E12222u;
        const gl46_mesh_entry_t *mesh = get_or_bake_mesh(&sword);
        if (mesh && mesh->vert_count > 0) {
            float hand_tr[16], sword_rot[16], sword_scl[16], tmp[16], mvp[16];
            mat4_trs_quat(0.0f, -0.34f, 0.06f, 0, 0, 0, 1, 1, 1, 1, hand_tr);
            mat4_rot_yxz(90.0f, 0.0f, 0.0f, sword_rot);
            mat4_trs_quat(0, 0, 0, 0, 0, 0, 1, 1.0f/64.0f, 1.0f/64.0f, 1.0f/64.0f, sword_scl);
            mat4_mul(sword_rot, sword_scl, tmp);
            mat4_mul(hand_tr, tmp, mvp);
            mat4_mul(arm_r_world, mvp, tmp);
            mat4_mul(view_proj_16, tmp, mvp);

            p_glProgramUniformMatrix4fv(g_prog, 0, 1, GL_FALSE, mvp);
            p_glBindVertexArray(mesh->vao);
            p_glDrawArrays(GL_TRIANGLES, 0, mesh->vert_count);
        }
    }

    p_glEnable(GL_CULL_FACE);
    p_glBindVertexArray((GLuint)prev_vao);
    p_glUseProgram((GLuint)prev_prog);
}
