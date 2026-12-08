#if !defined(_WIN32)
#  define _GNU_SOURCE
#endif
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include "vf_vk_backend.h"
#include "vf_vk_spv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
static void *vk_dlopen_lib(const char *name) { return (void *)LoadLibraryA(name); }
static void *vk_dlsym_fn(void *lib, const char *sym) { return (void *)GetProcAddress((HMODULE)lib, sym); }
#else
#  include <dlfcn.h>
#  include <link.h>
static void *vk_dlopen_lib(const char *name) { return dlopen(name, RTLD_NOW | RTLD_LOCAL); }
static void *vk_dlsym_fn(void *lib, const char *sym) { return dlsym(lib, sym); }
#endif

typedef const char *const *(*PFN_SDL_Vulkan_GetInstanceExtensions)(uint32_t *count);
typedef int (*PFN_SDL_Vulkan_CreateSurface)(void *window, VkInstance instance,
                                            const VkAllocationCallbacks *allocator,
                                            VkSurfaceKHR *surface);

#define VF_VK_FRAMES_IN_FLIGHT   2u
#define VF_VK_MAX_SWAP_IMAGES    8u
#define VF_VK_UI_SSBO_BYTES      (3u * 16384u * 48u)
#define VF_VK_UI_UBO_BYTES       (64u * 16u)

#define VF_VK_MAX_FACES          4194304u
#define VF_VK_MAX_SECTIONS       8192u
#define VF_VK_MAX_CMDS           8192u
#define VF_VK_MAX_DYN            4096u
#define VF_VK_MAX_FLORA          65536u
#define VF_VK_FP_BYTES           (64u * 64u * 8u)
#define VF_VK_MAX_LIGHTS         4096u
#define VF_VK_OCC_BYTES          (262144u * 4u)
#define VF_VK_MACRO_BYTES        (64u * 4u)
#define VF_VK_MAX_TEX_LAYERS     2048u
#define VF_VK_UI_TEX_LAYERS      2048u
#define VF_VK_PENDING_TEX_MAX    32u

typedef struct vf_vk_pending_tex {
    uint8_t  is_ui;
    uint8_t  _pad;
    uint16_t layer;
    uint16_t w;
    uint16_t h;
    uint8_t  rgba[16u * 16u * 4u];
} vf_vk_pending_tex_t;
#define VF_VK_TEX_MIPS           5u
#define VF_VK_BLOOM_MIPS         4u

typedef struct vf_vk_push_ui {
    float    fb_size[2];
    uint32_t has_scene_tex;
    uint32_t _pad;
} vf_vk_push_ui_t;

typedef struct vf_vk_world_ubo {
    float   view_proj[16];
    float   cam_pos[4];
    float   fog_color_end[4];
    int32_t occ_origin_count[4]; /* xyz = origin, w = light_count */
    float   ambient_frame[4];    /* xyz = ambient, w = uintBitsToFloat(frame_idx) */
} vf_vk_world_ubo_t;

typedef struct vf_vk_sky_push {
    float dir_size[4];
    float tint[4];
} vf_vk_sky_push_t;

typedef struct vf_vk_out_push {
    float blk_pos[4];
} vf_vk_out_push_t;

typedef struct vf_vk_state {
    int   initialized;
    int   world_ready;
    int   world_frame_open;
    int   gbuf_pass_open;
    void *vk_lib;
    void *sdl_win;

    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr   vkGetDeviceProcAddr;

    /* Instance procs */
    PFN_vkCreateInstance                          vkCreateInstance;
    PFN_vkDestroyInstance                         vkDestroyInstance;
    PFN_vkEnumeratePhysicalDevices                vkEnumeratePhysicalDevices;
    PFN_vkGetPhysicalDeviceProperties             vkGetPhysicalDeviceProperties;
    PFN_vkGetPhysicalDeviceMemoryProperties       vkGetPhysicalDeviceMemoryProperties;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties  vkGetPhysicalDeviceQueueFamilyProperties;
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR      vkGetPhysicalDeviceSurfaceSupportKHR;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR vkGetPhysicalDeviceSurfaceCapabilitiesKHR;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR      vkGetPhysicalDeviceSurfaceFormatsKHR;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR vkGetPhysicalDeviceSurfacePresentModesKHR;
    PFN_vkDestroySurfaceKHR                       vkDestroySurfaceKHR;
    PFN_vkCreateDevice                            vkCreateDevice;

    /* Device procs */
    PFN_vkDestroyDevice              vkDestroyDevice;
    PFN_vkGetDeviceQueue             vkGetDeviceQueue;
    PFN_vkDeviceWaitIdle             vkDeviceWaitIdle;
    PFN_vkCreateSwapchainKHR         vkCreateSwapchainKHR;
    PFN_vkDestroySwapchainKHR        vkDestroySwapchainKHR;
    PFN_vkGetSwapchainImagesKHR      vkGetSwapchainImagesKHR;
    PFN_vkAcquireNextImageKHR        vkAcquireNextImageKHR;
    PFN_vkQueuePresentKHR            vkQueuePresentKHR;
    PFN_vkCreateImageView            vkCreateImageView;
    PFN_vkDestroyImageView           vkDestroyImageView;
    PFN_vkCreateCommandPool          vkCreateCommandPool;
    PFN_vkDestroyCommandPool         vkDestroyCommandPool;
    PFN_vkAllocateCommandBuffers     vkAllocateCommandBuffers;
    PFN_vkResetCommandBuffer         vkResetCommandBuffer;
    PFN_vkBeginCommandBuffer         vkBeginCommandBuffer;
    PFN_vkEndCommandBuffer           vkEndCommandBuffer;
    PFN_vkCreateSemaphore            vkCreateSemaphore;
    PFN_vkDestroySemaphore           vkDestroySemaphore;
    PFN_vkCreateFence                vkCreateFence;
    PFN_vkDestroyFence               vkDestroyFence;
    PFN_vkWaitForFences              vkWaitForFences;
    PFN_vkResetFences                vkResetFences;
    PFN_vkQueueSubmit                vkQueueSubmit;
    PFN_vkCreateBuffer               vkCreateBuffer;
    PFN_vkDestroyBuffer              vkDestroyBuffer;
    PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements;
    PFN_vkAllocateMemory             vkAllocateMemory;
    PFN_vkFreeMemory                 vkFreeMemory;
    PFN_vkBindBufferMemory           vkBindBufferMemory;
    PFN_vkMapMemory                  vkMapMemory;
    PFN_vkUnmapMemory                vkUnmapMemory;
    PFN_vkCreateImage                vkCreateImage;
    PFN_vkDestroyImage               vkDestroyImage;
    PFN_vkGetImageMemoryRequirements vkGetImageMemoryRequirements;
    PFN_vkBindImageMemory            vkBindImageMemory;
    PFN_vkCreateSampler              vkCreateSampler;
    PFN_vkDestroySampler             vkDestroySampler;
    PFN_vkCreateDescriptorSetLayout  vkCreateDescriptorSetLayout;
    PFN_vkDestroyDescriptorSetLayout vkDestroyDescriptorSetLayout;
    PFN_vkCreateDescriptorPool       vkCreateDescriptorPool;
    PFN_vkDestroyDescriptorPool      vkDestroyDescriptorPool;
    PFN_vkAllocateDescriptorSets     vkAllocateDescriptorSets;
    PFN_vkUpdateDescriptorSets       vkUpdateDescriptorSets;
    PFN_vkCreatePipelineLayout       vkCreatePipelineLayout;
    PFN_vkDestroyPipelineLayout      vkDestroyPipelineLayout;
    PFN_vkCreateShaderModule         vkCreateShaderModule;
    PFN_vkDestroyShaderModule        vkDestroyShaderModule;
    PFN_vkCreateGraphicsPipelines    vkCreateGraphicsPipelines;
    PFN_vkCreateComputePipelines     vkCreateComputePipelines;
    PFN_vkCmdDispatch                vkCmdDispatch;
    PFN_vkDestroyPipeline            vkDestroyPipeline;
    PFN_vkCmdBeginRendering          vkCmdBeginRendering;
    PFN_vkCmdEndRendering            vkCmdEndRendering;
    PFN_vkCmdPipelineBarrier         vkCmdPipelineBarrier;
    PFN_vkCmdSetViewport             vkCmdSetViewport;
    PFN_vkCmdSetScissor              vkCmdSetScissor;
    PFN_vkCmdBindPipeline            vkCmdBindPipeline;
    PFN_vkCmdBindDescriptorSets      vkCmdBindDescriptorSets;
    PFN_vkCmdPushConstants           vkCmdPushConstants;
    PFN_vkCmdDraw                    vkCmdDraw;
    PFN_vkCmdDrawIndirect            vkCmdDrawIndirect;
    PFN_vkCmdCopyBufferToImage       vkCmdCopyBufferToImage;

    VkInstance       instance;
    VkSurfaceKHR     surface;
    VkPhysicalDevice phys_dev;
    VkDevice         device;
    uint32_t         gfx_family;
    VkQueue          gfx_queue;
    VkPhysicalDeviceMemoryProperties mem_props;

    VkSwapchainKHR   swapchain;
    VkFormat         swap_format;
    VkExtent2D       swap_extent;
    uint32_t         swap_count;
    VkImage          swap_images[VF_VK_MAX_SWAP_IMAGES];
    VkImageView      swap_views[VF_VK_MAX_SWAP_IMAGES];

    VkImage          depth_image;
    VkDeviceMemory   depth_mem;
    VkImageView      depth_view;

    /* Deferred G-Buffer + Compute Light + Bloom Pyramid (sized to swap_extent) */
    VkImage          g_albedo, g_normal, g_relpos, g_light;
    VkDeviceMemory   g_albedo_mem, g_normal_mem, g_relpos_mem, g_light_mem;
    VkImageView      g_albedo_view, g_normal_view, g_relpos_view, g_light_view;
    VkImage          g_bloom[VF_VK_BLOOM_MIPS];
    VkDeviceMemory   g_bloom_mem[VF_VK_BLOOM_MIPS];
    VkImageView      g_bloom_view[VF_VK_BLOOM_MIPS];
    VkExtent2D       bloom_ext[VF_VK_BLOOM_MIPS];

    VkCommandPool    cmd_pool;
    VkCommandBuffer  cmd_bufs[VF_VK_FRAMES_IN_FLIGHT];
    VkCommandBuffer  upload_cmd;
    vf_vk_pending_tex_t pending_tex[VF_VK_PENDING_TEX_MAX];
    uint32_t            pending_tex_count;
    VkSemaphore      img_avail_sem[VF_VK_FRAMES_IN_FLIGHT];
    VkSemaphore      render_done_sem[VF_VK_MAX_SWAP_IMAGES];
    VkFence          in_flight_fence[VF_VK_FRAMES_IN_FLIGHT];
    uint32_t         frame_idx;
    uint32_t         cur_img_idx;
    uint32_t         global_frame;
    uint32_t         ui_ssbo_cursor;
    int              need_recreate;
    int              vsync_enabled;

    /* UI Resources */
    VkDescriptorSetLayout ui_dsl;
    VkDescriptorPool      ui_dpool;
    VkDescriptorSet       ui_dsets[VF_VK_FRAMES_IN_FLIGHT];
    VkPipelineLayout      ui_pipe_layout;
    VkPipeline            ui_pipe;

    VkBuffer       ui_ssbo[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ui_ssbo_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ui_ssbo_mapped[VF_VK_FRAMES_IN_FLIGHT];
    VkBuffer       ui_ubo[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ui_ubo_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ui_ubo_mapped[VF_VK_FRAMES_IN_FLIGHT];

    VkImage        ui_tex_array;
    VkDeviceMemory ui_tex_mem;
    VkImageView    ui_tex_view;
    VkSampler      ui_sampler;

    VkBuffer       staging_buf;
    VkDeviceMemory staging_mem;
    void          *staging_mapped;

    /* 3D World Resources */
    VkDescriptorSetLayout w_dsl;
    VkDescriptorPool      w_dpool;
    VkDescriptorSet       w_dsets[VF_VK_FRAMES_IN_FLIGHT];
    VkPipelineLayout      w_pipe_layout;
    VkPipeline            w_pipe_solid;
    VkPipeline            w_pipe_dyn;
    VkPipeline            w_pipe_flora;
    VkPipeline            w_pipe_sky;
    VkPipeline            w_pipe_outline;

    VkDescriptorSetLayout light_dsl;
    VkDescriptorSetLayout comp_dsl;
    VkDescriptorPool      lc_dpool;
    VkDescriptorSet       light_dset;
    VkDescriptorSet       comp_dset;
    VkPipelineLayout      light_pipe_layout;
    VkPipelineLayout      comp_pipe_layout;
    VkPipeline            w_pipe_light;
    VkPipeline            w_pipe_comp;
    VkSampler             gbuf_sampler;
    VkSampler             bloom_sampler;

    /* HDR Bloom + GPU Auto-Exposure Resources */
    VkDescriptorSetLayout bloom_dsl;
    VkDescriptorSetLayout exp_dsl;
    VkDescriptorPool      bloom_dpool;
    VkDescriptorSet       bloom_down_dset[VF_VK_BLOOM_MIPS];
    VkDescriptorSet       bloom_up_dset[VF_VK_BLOOM_MIPS - 1u];
    VkDescriptorSet       exp_dset;
    VkPipelineLayout      bloom_pipe_layout;
    VkPipelineLayout      exp_pipe_layout;
    VkPipeline            w_pipe_bloom_down;
    VkPipeline            w_pipe_bloom_up;
    VkPipeline            w_pipe_exposure;
    VkBuffer              ssbo_exposure;
    VkDeviceMemory        ssbo_exposure_mem;
    void                 *ssbo_exposure_mapped;

    float    world_clear_rgb[3];
    float    sky_vp[16];
    float    sky_sun_dir[3], sky_sun_tint[3], sky_sun_alpha;
    float    sky_moon_dir[3], sky_moon_tint[3], sky_moon_alpha;
    int      sky_has_data;
    int      out_has;
    float    out_vp[16], out_cam[3];
    int32_t  out_hx, out_hy, out_hz;

    VkBuffer       ssbo_faces;
    VkDeviceMemory ssbo_faces_mem;
    void          *ssbo_faces_mapped;

    VkBuffer       ssbo_origins;
    VkDeviceMemory ssbo_origins_mem;
    void          *ssbo_origins_mapped;

    VkBuffer       ssbo_occ[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_occ_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_occ_mapped[VF_VK_FRAMES_IN_FLIGHT];

    VkBuffer       ssbo_macro[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_macro_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_macro_mapped[VF_VK_FRAMES_IN_FLIGHT];

    VkBuffer       ssbo_dyn[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_dyn_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_dyn_mapped[VF_VK_FRAMES_IN_FLIGHT];
    VkBuffer       ssbo_flora[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_flora_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_flora_mapped[VF_VK_FRAMES_IN_FLIGHT];
    VkBuffer       ssbo_flora_field[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_flora_field_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_flora_field_mapped[VF_VK_FRAMES_IN_FLIGHT];
    VkImage        fp_tex;
    VkDeviceMemory fp_mem;
    VkImageView    fp_view;
    VkSampler      fp_sampler;
    VkBuffer       fp_stage[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory fp_stage_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *fp_stage_mapped[VF_VK_FRAMES_IN_FLIGHT];
    uint16_t       fp_cpu[64u * 64u * 4u];
    uint32_t       fp_dirty_mask;

    VkBuffer       ssbo_lights[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_lights_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_lights_mapped[VF_VK_FRAMES_IN_FLIGHT];

    VkBuffer       indirect_buf[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory indirect_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *indirect_mapped[VF_VK_FRAMES_IN_FLIGHT];

    VkBuffer       world_ubo[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory world_ubo_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *world_ubo_mapped[VF_VK_FRAMES_IN_FLIGHT];

    VkImage        tex_array;
    VkDeviceMemory tex_array_mem;
    VkImageView    tex_array_view;
    VkSampler      tex_sampler;

    VkImage        sun_tex;
    VkDeviceMemory sun_mem;
    VkImageView    sun_view;
    VkImage        moon_tex;
    VkDeviceMemory moon_mem;
    VkImageView    moon_view;
    VkSampler      sky_sampler;

    uint32_t       tex_size;
    uint32_t       tex_layers;
    int32_t        occ_origin[VF_VK_FRAMES_IN_FLIGHT][3];
    int32_t        occ_cpu_origin[3];
    uint32_t      *occ_cpu_words;
    uint32_t       occ_cpu_macro[64];
    uint32_t       occ_dirty_mask;
    uint32_t       light_count;
    float          ambient[3];
} vf_vk_state_t;

static vf_vk_state_t g_vk;

#if !defined(_WIN32)
typedef struct sdl_find_ctx {
    PFN_SDL_Vulkan_GetInstanceExtensions get_exts;
    PFN_SDL_Vulkan_CreateSurface         create_surf;
} sdl_find_ctx_t;

static int sdl_phdr_cb(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    sdl_find_ctx_t *ctx = (sdl_find_ctx_t *)data;
    if (!info->dlpi_name || !info->dlpi_name[0]) return 0;
    if (!strstr(info->dlpi_name, "SDL") && !strstr(info->dlpi_name, "sdl")) return 0;
    void *h = dlopen(info->dlpi_name, RTLD_LAZY | RTLD_NOLOAD);
    if (!h) return 0;
    void *e_sym = dlsym(h, "SDL_Vulkan_GetInstanceExtensions");
    void *s_sym = dlsym(h, "SDL_Vulkan_CreateSurface");
    if (e_sym && s_sym) {
        memcpy(&ctx->get_exts, &e_sym, sizeof(e_sym));
        memcpy(&ctx->create_surf, &s_sym, sizeof(s_sym));
        return 1;
    }
    return 0;
}
#endif

#define VK_LOAD_INST(fn) do { \
    void *p_ = (void *)g_vk.vkGetInstanceProcAddr(g_vk.instance, #fn); \
    if (!p_) { fprintf(stderr, "[VoxelFlow][VK] Missing instance proc: %s\n", #fn); return -1; } \
    memcpy(&g_vk.fn, &p_, sizeof(p_)); \
} while (0)

#define VK_LOAD_DEV(fn) do { \
    void *p_ = (void *)g_vk.vkGetDeviceProcAddr(g_vk.device, #fn); \
    if (!p_) { fprintf(stderr, "[VoxelFlow][VK] Missing device proc: %s\n", #fn); return -1; } \
    memcpy(&g_vk.fn, &p_, sizeof(p_)); \
} while (0)

static uint32_t vk_find_mem_type(uint32_t type_filter, VkMemoryPropertyFlags props) {
    for (uint32_t i = 0; i < g_vk.mem_props.memoryTypeCount; ++i) {
        if ((type_filter & (1u << i)) &&
            (g_vk.mem_props.memoryTypes[i].propertyFlags & props) == props) {
            return i;
        }
    }
    return UINT32_MAX;
}

static int vk_create_buffer(VkDeviceSize size, VkBufferUsageFlags usage,
                            VkMemoryPropertyFlags props, VkBuffer *out_buf,
                            VkDeviceMemory *out_mem, void **out_mapped) {
    VkBufferCreateInfo bci = {0};
    bci.sType       = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size        = size;
    bci.usage       = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (g_vk.vkCreateBuffer(g_vk.device, &bci, NULL, out_buf) != VK_SUCCESS) return -1;

    VkMemoryRequirements req = {0};
    g_vk.vkGetBufferMemoryRequirements(g_vk.device, *out_buf, &req);
    uint32_t mt = vk_find_mem_type(req.memoryTypeBits, props);
    if (mt == UINT32_MAX) return -1;

    VkMemoryAllocateInfo mai = {0};
    mai.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize  = req.size;
    mai.memoryTypeIndex = mt;
    if (g_vk.vkAllocateMemory(g_vk.device, &mai, NULL, out_mem) != VK_SUCCESS) return -1;
    if (g_vk.vkBindBufferMemory(g_vk.device, *out_buf, *out_mem, 0) != VK_SUCCESS) return -1;

    if (out_mapped) {
        if (g_vk.vkMapMemory(g_vk.device, *out_mem, 0, size, 0, out_mapped) != VK_SUCCESS) return -1;
    }
    return 0;
}

static int vk_create_image_2d_mips(uint32_t w, uint32_t h, uint32_t layers, uint32_t mip_levels,
                                   VkFormat fmt, VkImageUsageFlags usage, VkImageAspectFlags aspect,
                                   VkImageViewType view_type,
                                   VkImage *out_img, VkDeviceMemory *out_mem, VkImageView *out_view) {
    VkImageCreateInfo ici = {0};
    ici.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType     = VK_IMAGE_TYPE_2D;
    ici.format        = fmt;
    ici.extent        = (VkExtent3D){ w, h, 1 };
    ici.mipLevels     = mip_levels;
    ici.arrayLayers   = layers;
    ici.samples       = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling        = VK_IMAGE_TILING_OPTIMAL;
    ici.usage         = usage;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (g_vk.vkCreateImage(g_vk.device, &ici, NULL, out_img) != VK_SUCCESS) return -1;

    VkMemoryRequirements req = {0};
    g_vk.vkGetImageMemoryRequirements(g_vk.device, *out_img, &req);
    uint32_t mt = vk_find_mem_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mt == UINT32_MAX) return -1;

    VkMemoryAllocateInfo mai = {0};
    mai.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize  = req.size;
    mai.memoryTypeIndex = mt;
    if (g_vk.vkAllocateMemory(g_vk.device, &mai, NULL, out_mem) != VK_SUCCESS) return -1;
    g_vk.vkBindImageMemory(g_vk.device, *out_img, *out_mem, 0);

    VkImageViewCreateInfo iv = {0};
    iv.sType    = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    iv.image    = *out_img;
    iv.viewType = view_type;
    iv.format   = fmt;
    iv.subresourceRange = (VkImageSubresourceRange){ aspect, 0, mip_levels, 0, layers };
    if (g_vk.vkCreateImageView(g_vk.device, &iv, NULL, out_view) != VK_SUCCESS) return -1;
    return 0;
}

static int vk_create_image_2d(uint32_t w, uint32_t h, uint32_t layers, VkFormat fmt,
                              VkImageUsageFlags usage, VkImageAspectFlags aspect,
                              VkImageViewType view_type,
                              VkImage *out_img, VkDeviceMemory *out_mem, VkImageView *out_view) {
    return vk_create_image_2d_mips(w, h, layers, 1u, fmt, usage, aspect, view_type, out_img, out_mem, out_view);
}

static void vk_upload_image_layer(VkImage img, uint32_t w, uint32_t h,
                                  uint32_t layer, uint32_t total_layers,
                                  const void *rgba) {
    if (!g_vk.device || !img || !rgba) return;
    size_t bytes = (size_t)w * (size_t)h * 4u;
    if (bytes > 65536u) return;

    g_vk.vkDeviceWaitIdle(g_vk.device);
    memcpy(g_vk.staging_mapped, rgba, bytes);

    VkCommandBuffer cmd = g_vk.upload_cmd;
    g_vk.vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };
    g_vk.vkBeginCommandBuffer(cmd, &bi);

    VkImageMemoryBarrier to_dst = {0};
    to_dst.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_dst.oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
    to_dst.newLayout           = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_dst.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_dst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_dst.image               = img;
    (void)total_layers;
    to_dst.subresourceRange    = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, layer, 1 };
    to_dst.dstAccessMask       = VK_ACCESS_TRANSFER_WRITE_BIT;
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                              0, 0, NULL, 0, NULL, 1, &to_dst);

    VkBufferImageCopy reg = {0};
    reg.imageSubresource = (VkImageSubresourceLayers){ VK_IMAGE_ASPECT_COLOR_BIT, 0, layer, 1 };
    reg.imageExtent      = (VkExtent3D){ w, h, 1 };
    g_vk.vkCmdCopyBufferToImage(cmd, g_vk.staging_buf, img,
                                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);

    VkImageMemoryBarrier to_read = to_dst;
    to_read.oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_read.newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    to_read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_read.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                              0, 0, NULL, 0, NULL, 1, &to_read);

    g_vk.vkEndCommandBuffer(cmd);
    VkSubmitInfo si = {
        .sType              = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers    = &cmd
    };
    g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, VK_NULL_HANDLE);
    g_vk.vkDeviceWaitIdle(g_vk.device);
}

static float srgb_u8_to_lin(uint8_t v) {
    float f = (float)v * (1.0f / 255.0f);
    return f * f; /* fast gamma 2.0 -> 2.2 approx, zero powf overhead */
}
static uint8_t lin_to_srgb_u8(float f) {
    if (f <= 0.0f) return 0u;
    if (f >= 1.0f) return 255u;
    int iv = (int)(sqrtf(f) * 255.0f + 0.5f);
    return (uint8_t)(iv < 0 ? 0 : (iv > 255 ? 255 : iv));
}

/* Upload block sprite with linear-light CPU box-filtered mip chain (16->8->4->2->1) */
static void vk_upload_image_layer_mips(VkImage img, uint32_t w, uint32_t h,
                                       uint32_t layer, uint32_t mip_levels,
                                       const void *rgba) {
    if (!g_vk.device || !img || !rgba || w == 0 || h == 0) return;
    if (mip_levels > 6u) mip_levels = 6u;
    g_vk.vkDeviceWaitIdle(g_vk.device);

    uint8_t *stg = (uint8_t *)g_vk.staging_mapped;
    VkBufferImageCopy regs[6];
    uint32_t off = 0u;
    uint32_t cw = w, ch = h;
    uint32_t prev_off = 0u, prev_w = w, prev_h = h;
    uint32_t used_mips = 0u;

    for (uint32_t m = 0u; m < mip_levels; ++m) {
        uint32_t bytes = cw * ch * 4u;
        if (off + bytes > 65536u) break;
        if (m == 0u) {
            memcpy(stg + off, rgba, bytes);
        } else {
            const uint8_t *src = stg + prev_off;
            uint8_t *dst = stg + off;
            for (uint32_t y = 0u; y < ch; ++y) {
                uint32_t sy0 = y * 2u;
                uint32_t sy1 = (sy0 + 1u < prev_h) ? (sy0 + 1u) : sy0;
                for (uint32_t x = 0u; x < cw; ++x) {
                    uint32_t sx0 = x * 2u;
                    uint32_t sx1 = (sx0 + 1u < prev_w) ? (sx0 + 1u) : sx0;
                    const uint8_t *p00 = src + (sy0 * prev_w + sx0) * 4u;
                    const uint8_t *p10 = src + (sy0 * prev_w + sx1) * 4u;
                    const uint8_t *p01 = src + (sy1 * prev_w + sx0) * 4u;
                    const uint8_t *p11 = src + (sy1 * prev_w + sx1) * 4u;
                    float r = 0.25f * (srgb_u8_to_lin(p00[0]) + srgb_u8_to_lin(p10[0]) + srgb_u8_to_lin(p01[0]) + srgb_u8_to_lin(p11[0]));
                    float g = 0.25f * (srgb_u8_to_lin(p00[1]) + srgb_u8_to_lin(p10[1]) + srgb_u8_to_lin(p01[1]) + srgb_u8_to_lin(p11[1]));
                    float b = 0.25f * (srgb_u8_to_lin(p00[2]) + srgb_u8_to_lin(p10[2]) + srgb_u8_to_lin(p01[2]) + srgb_u8_to_lin(p11[2]));
                    uint32_t a = ((uint32_t)p00[3] + p10[3] + p01[3] + p11[3] + 2u) >> 2u;
                    uint8_t *d = dst + (y * cw + x) * 4u;
                    d[0] = lin_to_srgb_u8(r);
                    d[1] = lin_to_srgb_u8(g);
                    d[2] = lin_to_srgb_u8(b);
                    d[3] = (uint8_t)a;
                }
            }
        }
        memset(&regs[m], 0, sizeof(regs[m]));
        regs[m].bufferOffset     = off;
        regs[m].imageSubresource = (VkImageSubresourceLayers){ VK_IMAGE_ASPECT_COLOR_BIT, m, layer, 1u };
        regs[m].imageExtent      = (VkExtent3D){ cw, ch, 1u };
        prev_off = off; prev_w = cw; prev_h = ch;
        off += bytes;
        cw = (cw > 1u) ? (cw >> 1u) : 1u;
        ch = (ch > 1u) ? (ch >> 1u) : 1u;
        used_mips++;
    }

    VkCommandBuffer cmd = g_vk.upload_cmd;
    g_vk.vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    g_vk.vkBeginCommandBuffer(cmd, &bi);

    VkImageMemoryBarrier to_dst = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = img,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0u, used_mips, layer, 1u },
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT
    };
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                              0, 0, NULL, 0, NULL, 1, &to_dst);
    g_vk.vkCmdCopyBufferToImage(cmd, g_vk.staging_buf, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, used_mips, regs);
    VkImageMemoryBarrier to_read = to_dst;
    to_read.oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_read.newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    to_read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_read.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                              0, 0, NULL, 0, NULL, 1, &to_read);
    g_vk.vkEndCommandBuffer(cmd);
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, VK_NULL_HANDLE);
    g_vk.vkDeviceWaitIdle(g_vk.device);
}

static void vk_update_deferred_dsets(void) {
    if (!g_vk.world_ready || !g_vk.light_dset || !g_vk.comp_dset) return;
    VkDescriptorImageInfo ii_a  = { g_vk.gbuf_sampler,  g_vk.g_albedo_view,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo ii_n  = { g_vk.gbuf_sampler,  g_vk.g_normal_view,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo ii_r  = { g_vk.gbuf_sampler,  g_vk.g_relpos_view,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo ii_ls = { VK_NULL_HANDLE,     g_vk.g_light_view,    VK_IMAGE_LAYOUT_GENERAL };
    VkDescriptorImageInfo ii_lt = { g_vk.gbuf_sampler,  g_vk.g_light_view,    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo ii_b0 = { g_vk.bloom_sampler, g_vk.g_bloom_view[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorBufferInfo bi_e = { g_vk.ssbo_exposure, 0, 16u };

    VkWriteDescriptorSet wr[10] = {0};
    wr[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.light_dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_a };
    wr[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.light_dset, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_n };
    wr[2] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.light_dset, .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_r };
    wr[3] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.light_dset, .dstBinding = 3, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          .pImageInfo = &ii_ls };
    wr[4] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_a };
    wr[5] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_n };
    wr[6] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_r };
    wr[7] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 3, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_lt };
    wr[8] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 4, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_b0 };
    wr[9] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 5, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         .pBufferInfo = &bi_e };
    g_vk.vkUpdateDescriptorSets(g_vk.device, 10, wr, 0, NULL);

    if (g_vk.exp_dset) {
        VkWriteDescriptorSet ew[2] = {0};
        ew[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.exp_dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_lt };
        ew[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.exp_dset, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         .pBufferInfo = &bi_e };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 2, ew, 0, NULL);
    }
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS; ++i) {
        if (!g_vk.bloom_down_dset[i]) continue;
        VkDescriptorImageInfo s_ii = { g_vk.bloom_sampler, (i == 0u) ? g_vk.g_light_view : g_vk.g_bloom_view[i - 1u], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo d_ii = { VK_NULL_HANDLE,     g_vk.g_bloom_view[i], VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet bw[2] = {0};
        bw[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.bloom_down_dset[i], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &s_ii };
        bw[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.bloom_down_dset[i], .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          .pImageInfo = &d_ii };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 2, bw, 0, NULL);
    }
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS - 1u; ++i) {
        if (!g_vk.bloom_up_dset[i]) continue;
        /* i=0: bloom[3]->bloom[2], i=1: bloom[2]->bloom[1], i=2: bloom[1]->bloom[0] */
        uint32_t src_i = (VF_VK_BLOOM_MIPS - 1u) - i;
        uint32_t dst_i = src_i - 1u;
        VkDescriptorImageInfo s_ii = { g_vk.bloom_sampler, g_vk.g_bloom_view[src_i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo d_ii = { VK_NULL_HANDLE,     g_vk.g_bloom_view[dst_i], VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet bw[2] = {0};
        bw[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.bloom_up_dset[i], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &s_ii };
        bw[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.bloom_up_dset[i], .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          .pImageInfo = &d_ii };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 2, bw, 0, NULL);
    }
}

static void vk_destroy_swapchain(void) {
    if (g_vk.depth_view)  { g_vk.vkDestroyImageView(g_vk.device, g_vk.depth_view, NULL); g_vk.depth_view = VK_NULL_HANDLE; }
    if (g_vk.depth_image) { g_vk.vkDestroyImage(g_vk.device, g_vk.depth_image, NULL); g_vk.depth_image = VK_NULL_HANDLE; }
    if (g_vk.depth_mem)   { g_vk.vkFreeMemory(g_vk.device, g_vk.depth_mem, NULL); g_vk.depth_mem = VK_NULL_HANDLE; }
    #define VF_DESTROY_IMG(v, i, m) do { \
        if (g_vk.v) { g_vk.vkDestroyImageView(g_vk.device, g_vk.v, NULL); g_vk.v = VK_NULL_HANDLE; } \
        if (g_vk.i) { g_vk.vkDestroyImage(g_vk.device, g_vk.i, NULL); g_vk.i = VK_NULL_HANDLE; } \
        if (g_vk.m) { g_vk.vkFreeMemory(g_vk.device, g_vk.m, NULL); g_vk.m = VK_NULL_HANDLE; } \
    } while (0)
    VF_DESTROY_IMG(g_albedo_view, g_albedo, g_albedo_mem);
    VF_DESTROY_IMG(g_normal_view, g_normal, g_normal_mem);
    VF_DESTROY_IMG(g_relpos_view, g_relpos, g_relpos_mem);
    VF_DESTROY_IMG(g_light_view,  g_light,  g_light_mem);
    for (uint32_t bi = 0; bi < VF_VK_BLOOM_MIPS; ++bi) {
        VF_DESTROY_IMG(g_bloom_view[bi], g_bloom[bi], g_bloom_mem[bi]);
    }
    #undef VF_DESTROY_IMG

    for (uint32_t i = 0; i < g_vk.swap_count; ++i) {
        if (g_vk.swap_views[i]) {
            g_vk.vkDestroyImageView(g_vk.device, g_vk.swap_views[i], NULL);
            g_vk.swap_views[i] = VK_NULL_HANDLE;
        }
    }
    g_vk.swap_count = 0;
    if (g_vk.swapchain) {
        g_vk.vkDestroySwapchainKHR(g_vk.device, g_vk.swapchain, NULL);
        g_vk.swapchain = VK_NULL_HANDLE;
    }
}

static int vk_create_swapchain(int fb_w, int fb_h) {
    VkSurfaceCapabilitiesKHR caps = {0};
    if (g_vk.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_vk.phys_dev, g_vk.surface, &caps) != VK_SUCCESS) {
        return -1;
    }

    uint32_t fmt_cnt = 0;
    g_vk.vkGetPhysicalDeviceSurfaceFormatsKHR(g_vk.phys_dev, g_vk.surface, &fmt_cnt, NULL);
    if (fmt_cnt == 0) return -1;
    VkSurfaceFormatKHR fmts[32];
    if (fmt_cnt > 32u) fmt_cnt = 32u;
    g_vk.vkGetPhysicalDeviceSurfaceFormatsKHR(g_vk.phys_dev, g_vk.surface, &fmt_cnt, fmts);

    VkSurfaceFormatKHR chosen = fmts[0];
    for (uint32_t i = 0; i < fmt_cnt; ++i) {
        if ((fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || fmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) &&
            fmts[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = fmts[i];
            break;
        }
    }

    VkExtent2D ext = caps.currentExtent;
    if (ext.width == UINT32_MAX) {
        ext.width  = (uint32_t)(fb_w > 0 ? fb_w : 1280);
        ext.height = (uint32_t)(fb_h > 0 ? fb_h : 720);
        if (ext.width  < caps.minImageExtent.width)  ext.width  = caps.minImageExtent.width;
        if (ext.width  > caps.maxImageExtent.width)  ext.width  = caps.maxImageExtent.width;
        if (ext.height < caps.minImageExtent.height) ext.height = caps.minImageExtent.height;
        if (ext.height > caps.maxImageExtent.height) ext.height = caps.maxImageExtent.height;
    }
    if (ext.width == 0 || ext.height == 0) return -1;

    uint32_t img_cnt = caps.minImageCount + 1u;
    if (caps.maxImageCount > 0 && img_cnt > caps.maxImageCount) img_cnt = caps.maxImageCount;
    if (img_cnt > VF_VK_MAX_SWAP_IMAGES) img_cnt = VF_VK_MAX_SWAP_IMAGES;

    VkSwapchainCreateInfoKHR sci = {0};
    sci.sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    sci.surface          = g_vk.surface;
    sci.minImageCount    = img_cnt;
    sci.imageFormat      = chosen.format;
    sci.imageColorSpace  = chosen.colorSpace;
    sci.imageExtent      = ext;
    sci.imageArrayLayers = 1;
    sci.imageUsage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    sci.preTransform     = caps.currentTransform;
    sci.compositeAlpha   = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    VkPresentModeKHR chosen_pm = VK_PRESENT_MODE_FIFO_KHR;
    if (!g_vk.vsync_enabled && g_vk.vkGetPhysicalDeviceSurfacePresentModesKHR) {
        uint32_t pm_cnt = 0;
        g_vk.vkGetPhysicalDeviceSurfacePresentModesKHR(g_vk.phys_dev, g_vk.surface, &pm_cnt, NULL);
        if (pm_cnt > 16u) pm_cnt = 16u;
        VkPresentModeKHR pms[16];
        if (pm_cnt > 0u) {
            g_vk.vkGetPhysicalDeviceSurfacePresentModesKHR(g_vk.phys_dev, g_vk.surface, &pm_cnt, pms);
            int has_imm = 0, has_mb = 0;
            for (uint32_t i = 0; i < pm_cnt; ++i) {
                if (pms[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) has_imm = 1;
                if (pms[i] == VK_PRESENT_MODE_MAILBOX_KHR)   has_mb  = 1;
            }
            if (has_imm)     chosen_pm = VK_PRESENT_MODE_IMMEDIATE_KHR;
            else if (has_mb) chosen_pm = VK_PRESENT_MODE_MAILBOX_KHR;
        }
    }
    sci.presentMode      = chosen_pm;
    sci.clipped          = VK_TRUE;

    if (g_vk.vkCreateSwapchainKHR(g_vk.device, &sci, NULL, &g_vk.swapchain) != VK_SUCCESS) return -1;

    g_vk.swap_format = chosen.format;
    g_vk.swap_extent = ext;

    uint32_t got = VF_VK_MAX_SWAP_IMAGES;
    g_vk.vkGetSwapchainImagesKHR(g_vk.device, g_vk.swapchain, &got, g_vk.swap_images);
    g_vk.swap_count = got;

    for (uint32_t i = 0; i < got; ++i) {
        VkImageViewCreateInfo iv = {0};
        iv.sType    = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        iv.image    = g_vk.swap_images[i];
        iv.viewType = VK_IMAGE_VIEW_TYPE_2D;
        iv.format   = chosen.format;
        iv.subresourceRange = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        if (g_vk.vkCreateImageView(g_vk.device, &iv, NULL, &g_vk.swap_views[i]) != VK_SUCCESS) return -1;
    }

    if (vk_create_image_2d(ext.width, ext.height, 1, VK_FORMAT_D32_SFLOAT,
                           VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT,
                           VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.depth_image, &g_vk.depth_mem, &g_vk.depth_view) != 0) {
        return -1;
    }
    if (vk_create_image_2d(ext.width, ext.height, 1, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                           VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.g_albedo, &g_vk.g_albedo_mem, &g_vk.g_albedo_view) != 0) return -1;
    if (vk_create_image_2d(ext.width, ext.height, 1, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                           VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.g_normal, &g_vk.g_normal_mem, &g_vk.g_normal_view) != 0) return -1;
    if (vk_create_image_2d(ext.width, ext.height, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                           VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                           VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.g_relpos, &g_vk.g_relpos_mem, &g_vk.g_relpos_view) != 0) return -1;
    if (vk_create_image_2d(ext.width, ext.height, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                           VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                           VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.g_light, &g_vk.g_light_mem, &g_vk.g_light_view) != 0) return -1;
    uint32_t bw = ext.width, bh = ext.height;
    for (uint32_t bi = 0; bi < VF_VK_BLOOM_MIPS; ++bi) {
        bw = (bw > 1u) ? (bw >> 1u) : 1u;
        bh = (bh > 1u) ? (bh >> 1u) : 1u;
        g_vk.bloom_ext[bi] = (VkExtent2D){ bw, bh };
        if (vk_create_image_2d(bw, bh, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                               VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                               VK_IMAGE_VIEW_TYPE_2D,
                               &g_vk.g_bloom[bi], &g_vk.g_bloom_mem[bi], &g_vk.g_bloom_view[bi]) != 0) return -1;
    }
    vk_update_deferred_dsets();
    return 0;
}

static VkShaderModule vk_make_shader(const uint32_t *code, size_t bytes) {
    VkShaderModuleCreateInfo smci = {0};
    smci.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smci.codeSize = bytes;
    smci.pCode    = code;
    VkShaderModule mod = VK_NULL_HANDLE;
    if (g_vk.vkCreateShaderModule(g_vk.device, &smci, NULL, &mod) != VK_SUCCESS) return VK_NULL_HANDLE;
    return mod;
}

static VkPipeline vk_build_pipeline_ex(const uint32_t *vs_code, size_t vs_sz,
                                       const uint32_t *fs_code, size_t fs_sz,
                                       VkPipelineLayout layout,
                                       VkPrimitiveTopology topo,
                                       VkCullModeFlags cull_mode,
                                       VkBool32 depth_test, VkBool32 depth_write,
                                       VkBool32 blend_enable,
                                       uint32_t color_cnt, const VkFormat *color_fmts,
                                       VkFormat depth_fmt) {
    VkShaderModule vs = vk_make_shader(vs_code, vs_sz);
    VkShaderModule fs = vk_make_shader(fs_code, fs_sz);
    if (!vs || !fs) return VK_NULL_HANDLE;

    VkPipelineShaderStageCreateInfo stages[2] = {0};
    stages[0].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage  = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs;
    stages[0].pName  = "main";

    stages[1].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage  = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName  = "main";

    VkPipelineVertexInputStateCreateInfo vis = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ias = {
        .sType    = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = topo
    };
    VkPipelineViewportStateCreateInfo vps = {
        .sType         = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount  = 1
    };
    VkPipelineRasterizationStateCreateInfo ras = {
        .sType       = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode    = cull_mode,
        .frontFace   = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .lineWidth   = 1.0f
    };
    VkPipelineMultisampleStateCreateInfo mss = {
        .sType                = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT
    };
    VkPipelineDepthStencilStateCreateInfo dss = {
        .sType            = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable  = depth_test,
        .depthWriteEnable = depth_write,
        .depthCompareOp   = VK_COMPARE_OP_LESS_OR_EQUAL
    };
    VkPipelineColorBlendAttachmentState cbas[4] = {0};
    for (uint32_t ci = 0; ci < color_cnt && ci < 4u; ++ci) {
        cbas[ci] = (VkPipelineColorBlendAttachmentState){
            .blendEnable         = blend_enable,
            .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
            .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .colorBlendOp        = VK_BLEND_OP_ADD,
            .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
            .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .alphaBlendOp        = VK_BLEND_OP_ADD,
            .colorWriteMask      = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                   VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
        };
    }
    VkPipelineColorBlendStateCreateInfo cbs = {
        .sType           = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = color_cnt,
        .pAttachments    = cbas
    };
    VkDynamicState dyn_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dys = {
        .sType             = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2,
        .pDynamicStates    = dyn_states
    };
    VkPipelineRenderingCreateInfo rci = {
        .sType                   = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount    = color_cnt,
        .pColorAttachmentFormats = color_fmts,
        .depthAttachmentFormat   = depth_fmt
    };

    VkGraphicsPipelineCreateInfo gpci = {0};
    gpci.sType               = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.pNext               = &rci;
    gpci.stageCount          = 2;
    gpci.pStages             = stages;
    gpci.pVertexInputState   = &vis;
    gpci.pInputAssemblyState = &ias;
    gpci.pViewportState      = &vps;
    gpci.pRasterizationState = &ras;
    gpci.pMultisampleState   = &mss;
    gpci.pDepthStencilState  = &dss;
    gpci.pColorBlendState    = &cbs;
    gpci.pDynamicState       = &dys;
    gpci.layout              = layout;

    VkPipeline pipe = VK_NULL_HANDLE;
    VkResult res = g_vk.vkCreateGraphicsPipelines(g_vk.device, VK_NULL_HANDLE, 1, &gpci, NULL, &pipe);
    g_vk.vkDestroyShaderModule(g_vk.device, vs, NULL);
    g_vk.vkDestroyShaderModule(g_vk.device, fs, NULL);
    return (res == VK_SUCCESS) ? pipe : VK_NULL_HANDLE;
}

static VkPipeline vk_build_pipeline(const uint32_t *vs_code, size_t vs_sz,
                                    const uint32_t *fs_code, size_t fs_sz,
                                    VkPipelineLayout layout,
                                    VkPrimitiveTopology topo,
                                    VkCullModeFlags cull_mode,
                                    VkBool32 depth_test, VkBool32 depth_write,
                                    VkBool32 blend_enable,
                                    VkFormat depth_fmt) {
    return vk_build_pipeline_ex(vs_code, vs_sz, fs_code, fs_sz, layout, topo,
                                cull_mode, depth_test, depth_write, blend_enable,
                                1u, &g_vk.swap_format, depth_fmt);
}

static int vk_create_ui_resources(void) {
    if (vk_create_image_2d(16, 16, VF_VK_UI_TEX_LAYERS, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D_ARRAY,
                           &g_vk.ui_tex_array, &g_vk.ui_tex_mem, &g_vk.ui_tex_view) != 0) return -1;

    VkSamplerCreateInfo sci = {0};
    sci.sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sci.magFilter    = VK_FILTER_NEAREST;
    sci.minFilter    = VK_FILTER_NEAREST;
    sci.mipmapMode   = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (g_vk.vkCreateSampler(g_vk.device, &sci, NULL, &g_vk.ui_sampler) != VK_SUCCESS) return -1;

    if (vk_create_buffer(65536u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &g_vk.staging_buf, &g_vk.staging_mem, &g_vk.staging_mapped) != 0) return -1;

    uint8_t fallback[16 * 16 * 4];
    for (uint32_t y = 0; y < 16; ++y) {
        for (uint32_t x = 0; x < 16; ++x) {
            uint32_t o = (y * 16u + x) * 4u;
            uint8_t n = (uint8_t)(((x ^ y) & 1u) ? 92 : 112);
            fallback[o + 0] = n; fallback[o + 1] = (uint8_t)(n * 7 / 10);
            fallback[o + 2] = (uint8_t)(n / 2); fallback[o + 3] = 255;
        }
    }
    /* Transition all 16 UI texture layers to SHADER_READ_ONLY_OPTIMAL (fixes VUID-vkCmdDraw-None-09600) */
    {
        g_vk.vkDeviceWaitIdle(g_vk.device);
        VkCommandBuffer cmd = g_vk.cmd_bufs[0];
        g_vk.vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        g_vk.vkBeginCommandBuffer(cmd, &bi);
        VkImageMemoryBarrier b = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.ui_tex_array,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, VF_VK_UI_TEX_LAYERS },
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        g_vk.vkEndCommandBuffer(cmd);
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, VK_NULL_HANDLE);
        g_vk.vkDeviceWaitIdle(g_vk.device);
    }
    vk_upload_image_layer(g_vk.ui_tex_array, 16, 16, 1, VF_VK_UI_TEX_LAYERS, fallback);

    VkDescriptorSetLayoutBinding bindings[3] = {0};
    bindings[0] = (VkDescriptorSetLayoutBinding){ 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    bindings[1] = (VkDescriptorSetLayoutBinding){ 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    bindings[2] = (VkDescriptorSetLayoutBinding){ 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };

    VkDescriptorSetLayoutCreateInfo dslci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 3, .pBindings = bindings
    };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &dslci, NULL, &g_vk.ui_dsl) != VK_SUCCESS) return -1;

    VkDescriptorPoolSize sizes[3] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         VF_VK_FRAMES_IN_FLIGHT },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,         VF_VK_FRAMES_IN_FLIGHT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VF_VK_FRAMES_IN_FLIGHT }
    };
    VkDescriptorPoolCreateInfo dpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = VF_VK_FRAMES_IN_FLIGHT, .poolSizeCount = 3, .pPoolSizes = sizes
    };
    if (g_vk.vkCreateDescriptorPool(g_vk.device, &dpci, NULL, &g_vk.ui_dpool) != VK_SUCCESS) return -1;

    VkDescriptorSetLayout layouts[VF_VK_FRAMES_IN_FLIGHT] = { g_vk.ui_dsl, g_vk.ui_dsl };
    VkDescriptorSetAllocateInfo dsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g_vk.ui_dpool, .descriptorSetCount = VF_VK_FRAMES_IN_FLIGHT, .pSetLayouts = layouts
    };
    if (g_vk.vkAllocateDescriptorSets(g_vk.device, &dsai, g_vk.ui_dsets) != VK_SUCCESS) return -1;

    for (uint32_t f = 0; f < VF_VK_FRAMES_IN_FLIGHT; ++f) {
        if (vk_create_buffer(VF_VK_UI_SSBO_BYTES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ui_ssbo[f], &g_vk.ui_ssbo_mem[f], &g_vk.ui_ssbo_mapped[f]) != 0) return -1;
        if (vk_create_buffer(VF_VK_UI_UBO_BYTES, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ui_ubo[f], &g_vk.ui_ubo_mem[f], &g_vk.ui_ubo_mapped[f]) != 0) return -1;

        VkDescriptorBufferInfo b_ssbo = { g_vk.ui_ssbo[f], 0, VF_VK_UI_SSBO_BYTES };
        VkDescriptorBufferInfo b_ubo  = { g_vk.ui_ubo[f],  0, VF_VK_UI_UBO_BYTES };
        VkDescriptorImageInfo  i_tex  = { g_vk.ui_sampler, g_vk.ui_tex_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };

        VkWriteDescriptorSet writes[3] = {0};
        writes[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.ui_dsets[f], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &b_ssbo };
        writes[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.ui_dsets[f], .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &b_ubo };
        writes[2] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.ui_dsets[f], .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &i_tex };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 3, writes, 0, NULL);
    }

    VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(vf_vk_push_ui_t) };
    VkPipelineLayoutCreateInfo plci = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &g_vk.ui_dsl,
        .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr
    };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &plci, NULL, &g_vk.ui_pipe_layout) != VK_SUCCESS) return -1;

    g_vk.ui_pipe = vk_build_pipeline(spv_vk_ui_vert, spv_vk_ui_vert_size,
                                     spv_vk_ui_frag, spv_vk_ui_frag_size,
                                     g_vk.ui_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                     VK_CULL_MODE_NONE, VK_FALSE, VK_FALSE, VK_TRUE,
                                     VK_FORMAT_D32_SFLOAT);
    return g_vk.ui_pipe ? 0 : -1;
}

int vf_vk_init(uint64_t sdl_window_ptr, int fb_w, int fb_h) {
    if (g_vk.initialized) return 0;
    if (!sdl_window_ptr) return -1;
    memset(&g_vk, 0, sizeof(g_vk));
    g_vk.sdl_win = (void *)(uintptr_t)sdl_window_ptr;

#if defined(_WIN32)
    g_vk.vk_lib = vk_dlopen_lib("vulkan-1.dll");
#elif defined(__APPLE__)
    g_vk.vk_lib = vk_dlopen_lib("libMoltenVK.dylib");
    if (!g_vk.vk_lib) g_vk.vk_lib = vk_dlopen_lib("libvulkan.1.dylib");
#else
    g_vk.vk_lib = vk_dlopen_lib("libvulkan.so.1");
#endif
    if (!g_vk.vk_lib) return -1;

    void *p_gipa = vk_dlsym_fn(g_vk.vk_lib, "vkGetInstanceProcAddr");
    if (!p_gipa) return -1;
    memcpy(&g_vk.vkGetInstanceProcAddr, &p_gipa, sizeof(p_gipa));

    PFN_vkCreateInstance p_ci = NULL;
    void *raw_ci = (void *)g_vk.vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance");
    if (!raw_ci) return -1;
    memcpy(&p_ci, &raw_ci, sizeof(raw_ci));

    PFN_SDL_Vulkan_GetInstanceExtensions sdl_get_exts = NULL;
    PFN_SDL_Vulkan_CreateSurface         sdl_create_surf = NULL;
#if defined(_WIN32)
    HMODULE sdl_mod = GetModuleHandleA("SDL3.dll");
    if (sdl_mod) {
        sdl_get_exts    = (PFN_SDL_Vulkan_GetInstanceExtensions)(void *)GetProcAddress(sdl_mod, "SDL_Vulkan_GetInstanceExtensions");
        sdl_create_surf = (PFN_SDL_Vulkan_CreateSurface)(void *)GetProcAddress(sdl_mod, "SDL_Vulkan_CreateSurface");
    }
#else
    void *proc_self = dlopen(NULL, RTLD_NOW);
    if (proc_self) {
        void *e_sym = dlsym(proc_self, "SDL_Vulkan_GetInstanceExtensions");
        void *s_sym = dlsym(proc_self, "SDL_Vulkan_CreateSurface");
        if (e_sym) memcpy(&sdl_get_exts, &e_sym, sizeof(e_sym));
        if (s_sym) memcpy(&sdl_create_surf, &s_sym, sizeof(s_sym));
    }
    if (!sdl_get_exts || !sdl_create_surf) {
        sdl_find_ctx_t ctx = {0};
        dl_iterate_phdr(sdl_phdr_cb, &ctx);
        sdl_get_exts    = ctx.get_exts;
        sdl_create_surf = ctx.create_surf;
    }
#endif
    if (!sdl_get_exts || !sdl_create_surf) {
        fprintf(stderr, "[VoxelFlow][VK] SDL3 Vulkan symbols not found in process\n");
        return -1;
    }

    uint32_t ext_cnt = 0;
    const char *const *sdl_exts = sdl_get_exts(&ext_cnt);
    if (!sdl_exts || ext_cnt == 0) return -1;

    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "VoxelFlow", .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
        .pEngineName = "VoxelFlow DOD",  .engineVersion = VK_MAKE_VERSION(1, 0, 0),
        .apiVersion = VK_API_VERSION_1_3
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
        .enabledExtensionCount = ext_cnt, .ppEnabledExtensionNames = sdl_exts
    };
    if (p_ci(&ici, NULL, &g_vk.instance) != VK_SUCCESS) return -1;

    VK_LOAD_INST(vkDestroyInstance);
    VK_LOAD_INST(vkEnumeratePhysicalDevices);
    VK_LOAD_INST(vkGetPhysicalDeviceProperties);
    VK_LOAD_INST(vkGetPhysicalDeviceMemoryProperties);
    VK_LOAD_INST(vkGetPhysicalDeviceQueueFamilyProperties);
    VK_LOAD_INST(vkGetPhysicalDeviceSurfaceSupportKHR);
    VK_LOAD_INST(vkGetPhysicalDeviceSurfaceCapabilitiesKHR);
    VK_LOAD_INST(vkGetPhysicalDeviceSurfaceFormatsKHR);
    VK_LOAD_INST(vkGetPhysicalDeviceSurfacePresentModesKHR);
    VK_LOAD_INST(vkDestroySurfaceKHR);
    VK_LOAD_INST(vkCreateDevice);
    VK_LOAD_INST(vkGetDeviceProcAddr);

    if (!sdl_create_surf(g_vk.sdl_win, g_vk.instance, NULL, &g_vk.surface)) return -1;

    uint32_t dev_cnt = 0;
    g_vk.vkEnumeratePhysicalDevices(g_vk.instance, &dev_cnt, NULL);
    if (dev_cnt == 0) return -1;
    VkPhysicalDevice devs[16];
    if (dev_cnt > 16u) dev_cnt = 16u;
    g_vk.vkEnumeratePhysicalDevices(g_vk.instance, &dev_cnt, devs);

    g_vk.phys_dev = VK_NULL_HANDLE;
    g_vk.gfx_family = UINT32_MAX;
    for (uint32_t d = 0; d < dev_cnt; ++d) {
        VkPhysicalDeviceProperties props;
        g_vk.vkGetPhysicalDeviceProperties(devs[d], &props);
        uint32_t q_cnt = 0;
        g_vk.vkGetPhysicalDeviceQueueFamilyProperties(devs[d], &q_cnt, NULL);
        VkQueueFamilyProperties qps[32];
        if (q_cnt > 32u) q_cnt = 32u;
        g_vk.vkGetPhysicalDeviceQueueFamilyProperties(devs[d], &q_cnt, qps);

        for (uint32_t q = 0; q < q_cnt; ++q) {
            VkBool32 present_ok = VK_FALSE;
            g_vk.vkGetPhysicalDeviceSurfaceSupportKHR(devs[d], q, g_vk.surface, &present_ok);
            if ((qps[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present_ok) {
                if (g_vk.phys_dev == VK_NULL_HANDLE ||
                    props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
                    g_vk.phys_dev = devs[d];
                    g_vk.gfx_family = q;
                    if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) break;
                }
            }
        }
    }
    if (g_vk.phys_dev == VK_NULL_HANDLE) return -1;

    VkPhysicalDeviceProperties chosen_props;
    g_vk.vkGetPhysicalDeviceProperties(g_vk.phys_dev, &chosen_props);
    g_vk.vkGetPhysicalDeviceMemoryProperties(g_vk.phys_dev, &g_vk.mem_props);
    printf("[VoxelFlow][VK] Build: %s %s\n", __DATE__, __TIME__);
    printf("[VoxelFlow][VK] Selected GPU: %s (Vulkan %u.%u.%u)\n",
           chosen_props.deviceName,
           VK_VERSION_MAJOR(chosen_props.apiVersion),
           VK_VERSION_MINOR(chosen_props.apiVersion),
           VK_VERSION_PATCH(chosen_props.apiVersion));
    fflush(stdout);

    float q_prio = 1.0f;
    VkDeviceQueueCreateInfo dqci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = g_vk.gfx_family, .queueCount = 1, .pQueuePriorities = &q_prio
    };

    VkPhysicalDeviceVulkan13Features vk13 = {
        .sType                         = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .shaderDemoteToHelperInvocation = VK_TRUE,
        .dynamicRendering              = VK_TRUE
    };
    VkPhysicalDeviceVulkan11Features vk11 = {
        .sType                = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
        .pNext                = &vk13,
        .shaderDrawParameters = VK_TRUE
    };
    VkPhysicalDeviceFeatures core_feat = { .multiDrawIndirect = VK_TRUE, .samplerAnisotropy = VK_TRUE };

    const char *dev_exts[1] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &vk11,
        .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci,
        .enabledExtensionCount = 1, .ppEnabledExtensionNames = dev_exts,
        .pEnabledFeatures = &core_feat
    };
    if (g_vk.vkCreateDevice(g_vk.phys_dev, &dci, NULL, &g_vk.device) != VK_SUCCESS) return -1;

    VK_LOAD_DEV(vkDestroyDevice);
    VK_LOAD_DEV(vkGetDeviceQueue);
    VK_LOAD_DEV(vkDeviceWaitIdle);
    VK_LOAD_DEV(vkCreateSwapchainKHR);
    VK_LOAD_DEV(vkDestroySwapchainKHR);
    VK_LOAD_DEV(vkGetSwapchainImagesKHR);
    VK_LOAD_DEV(vkAcquireNextImageKHR);
    VK_LOAD_DEV(vkQueuePresentKHR);
    VK_LOAD_DEV(vkCreateImageView);
    VK_LOAD_DEV(vkDestroyImageView);
    VK_LOAD_DEV(vkCreateCommandPool);
    VK_LOAD_DEV(vkDestroyCommandPool);
    VK_LOAD_DEV(vkAllocateCommandBuffers);
    VK_LOAD_DEV(vkResetCommandBuffer);
    VK_LOAD_DEV(vkBeginCommandBuffer);
    VK_LOAD_DEV(vkEndCommandBuffer);
    VK_LOAD_DEV(vkCreateSemaphore);
    VK_LOAD_DEV(vkDestroySemaphore);
    VK_LOAD_DEV(vkCreateFence);
    VK_LOAD_DEV(vkDestroyFence);
    VK_LOAD_DEV(vkWaitForFences);
    VK_LOAD_DEV(vkResetFences);
    VK_LOAD_DEV(vkQueueSubmit);
    VK_LOAD_DEV(vkCreateBuffer);
    VK_LOAD_DEV(vkDestroyBuffer);
    VK_LOAD_DEV(vkGetBufferMemoryRequirements);
    VK_LOAD_DEV(vkAllocateMemory);
    VK_LOAD_DEV(vkFreeMemory);
    VK_LOAD_DEV(vkBindBufferMemory);
    VK_LOAD_DEV(vkMapMemory);
    VK_LOAD_DEV(vkUnmapMemory);
    VK_LOAD_DEV(vkCreateImage);
    VK_LOAD_DEV(vkDestroyImage);
    VK_LOAD_DEV(vkGetImageMemoryRequirements);
    VK_LOAD_DEV(vkBindImageMemory);
    VK_LOAD_DEV(vkCreateSampler);
    VK_LOAD_DEV(vkDestroySampler);
    VK_LOAD_DEV(vkCreateDescriptorSetLayout);
    VK_LOAD_DEV(vkDestroyDescriptorSetLayout);
    VK_LOAD_DEV(vkCreateDescriptorPool);
    VK_LOAD_DEV(vkDestroyDescriptorPool);
    VK_LOAD_DEV(vkAllocateDescriptorSets);
    VK_LOAD_DEV(vkUpdateDescriptorSets);
    VK_LOAD_DEV(vkCreatePipelineLayout);
    VK_LOAD_DEV(vkDestroyPipelineLayout);
    VK_LOAD_DEV(vkCreateShaderModule);
    VK_LOAD_DEV(vkDestroyShaderModule);
    VK_LOAD_DEV(vkCreateGraphicsPipelines);
    VK_LOAD_DEV(vkCreateComputePipelines);
    VK_LOAD_DEV(vkCmdDispatch);
    VK_LOAD_DEV(vkDestroyPipeline);
    VK_LOAD_DEV(vkCmdBeginRendering);
    VK_LOAD_DEV(vkCmdEndRendering);
    VK_LOAD_DEV(vkCmdPipelineBarrier);
    VK_LOAD_DEV(vkCmdSetViewport);
    VK_LOAD_DEV(vkCmdSetScissor);
    VK_LOAD_DEV(vkCmdBindPipeline);
    VK_LOAD_DEV(vkCmdBindDescriptorSets);
    VK_LOAD_DEV(vkCmdPushConstants);
    VK_LOAD_DEV(vkCmdDraw);
    VK_LOAD_DEV(vkCmdDrawIndirect);
    VK_LOAD_DEV(vkCmdCopyBufferToImage);

    g_vk.vkGetDeviceQueue(g_vk.device, g_vk.gfx_family, 0, &g_vk.gfx_queue);

    VkCommandPoolCreateInfo cpci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = g_vk.gfx_family
    };
    if (g_vk.vkCreateCommandPool(g_vk.device, &cpci, NULL, &g_vk.cmd_pool) != VK_SUCCESS) return -1;

    VkCommandBufferAllocateInfo cbai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = g_vk.cmd_pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = VF_VK_FRAMES_IN_FLIGHT
    };
    if (g_vk.vkAllocateCommandBuffers(g_vk.device, &cbai, g_vk.cmd_bufs) != VK_SUCCESS) return -1;
    cbai.commandBufferCount = 1u;
    if (g_vk.vkAllocateCommandBuffers(g_vk.device, &cbai, &g_vk.upload_cmd) != VK_SUCCESS) return -1;

    VkSemaphoreCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkFenceCreateInfo     fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT };
    for (uint32_t i = 0; i < VF_VK_FRAMES_IN_FLIGHT; ++i) {
        if (g_vk.vkCreateSemaphore(g_vk.device, &sci, NULL, &g_vk.img_avail_sem[i]) != VK_SUCCESS) return -1;
        if (g_vk.vkCreateFence(g_vk.device, &fci, NULL, &g_vk.in_flight_fence[i]) != VK_SUCCESS) return -1;
    }
    for (uint32_t i = 0; i < VF_VK_MAX_SWAP_IMAGES; ++i) {
        if (g_vk.vkCreateSemaphore(g_vk.device, &sci, NULL, &g_vk.render_done_sem[i]) != VK_SUCCESS) return -1;
    }

    if (vk_create_swapchain(fb_w, fb_h) != 0) return -1;
    if (vk_create_ui_resources() != 0) return -1;

    g_vk.vsync_enabled = 1;
    g_vk.initialized = 1;
    if (vf_vk_world_init(16u, 2048u) != 0) {
        fprintf(stderr, "[VoxelFlow][VK] Warning: vf_vk_world_init failed\n");
    }
    return 0;
}

int vf_vk_is_active(void) { return g_vk.initialized; }

void vf_vk_resize(int fb_w, int fb_h) {
    (void)fb_w; (void)fb_h;
    g_vk.need_recreate = 1;
}

void vf_vk_set_vsync(int enabled) {
    int v = enabled ? 1 : 0;
    if (g_vk.vsync_enabled != v) {
        g_vk.vsync_enabled = v;
        if (g_vk.initialized) g_vk.need_recreate = 1;
    }
}

int vf_vk_get_vsync(void) {
    return g_vk.vsync_enabled;
}

static void vk_flush_pending_tex(void) {
    if (g_vk.pending_tex_count == 0u || !g_vk.device) return;
    uint32_t cnt = g_vk.pending_tex_count;
    g_vk.pending_tex_count = 0u;
    for (uint32_t i = 0u; i < cnt; ++i) {
        const vf_vk_pending_tex_t *pt = &g_vk.pending_tex[i];
        if (pt->is_ui) {
            if (g_vk.ui_tex_array && pt->layer < VF_VK_UI_TEX_LAYERS) {
                vk_upload_image_layer(g_vk.ui_tex_array, 16u, 16u, pt->layer, VF_VK_UI_TEX_LAYERS, pt->rgba);
            }
        } else {
            if (g_vk.world_ready && g_vk.tex_array && pt->layer < g_vk.tex_layers) {
                vk_upload_image_layer_mips(g_vk.tex_array, pt->w, pt->h, pt->layer, VF_VK_TEX_MIPS, pt->rgba);
            }
        }
    }
}

void vf_vk_upload_ui_tex(uint32_t layer, const void *rgba16) {
    if (!g_vk.device || !rgba16 || layer >= VF_VK_UI_TEX_LAYERS) return;
    if (g_vk.world_frame_open) {
        if (g_vk.pending_tex_count < VF_VK_PENDING_TEX_MAX) {
            vf_vk_pending_tex_t *pt = &g_vk.pending_tex[g_vk.pending_tex_count++];
            pt->is_ui = 1u; pt->layer = (uint16_t)layer; pt->w = 16u; pt->h = 16u;
            memcpy(pt->rgba, rgba16, 16u * 16u * 4u);
        }
        return;
    }
    vk_upload_image_layer(g_vk.ui_tex_array, 16, 16, layer, VF_VK_UI_TEX_LAYERS, rgba16);
}

/* ============================================================================
 * 3D World Vulkan 1.3 Initialization & Resources
 * ============================================================================ */

int vf_vk_world_init(uint32_t tex_size, uint32_t tex_layers) {
    if (!g_vk.initialized) return -1;
    if (g_vk.world_ready) return 0;

    g_vk.tex_size   = tex_size ? tex_size : 16u;
    g_vk.tex_layers = (tex_layers > 0 && tex_layers <= VF_VK_MAX_TEX_LAYERS) ? tex_layers : 256u;

    if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_FACES * 8u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &g_vk.ssbo_faces, &g_vk.ssbo_faces_mem, &g_vk.ssbo_faces_mapped) != 0) return -1;
    if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_SECTIONS * 16u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &g_vk.ssbo_origins, &g_vk.ssbo_origins_mem, &g_vk.ssbo_origins_mapped) != 0) return -1;
    g_vk.occ_cpu_words = (uint32_t *)calloc(1u, VF_VK_OCC_BYTES);
    if (!g_vk.occ_cpu_words) return -1;
    for (uint32_t f = 0; f < VF_VK_FRAMES_IN_FLIGHT; ++f) {
        if (vk_create_buffer(VF_VK_OCC_BYTES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_occ[f], &g_vk.ssbo_occ_mem[f], &g_vk.ssbo_occ_mapped[f]) != 0) return -1;
        if (vk_create_buffer(VF_VK_MACRO_BYTES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_macro[f], &g_vk.ssbo_macro_mem[f], &g_vk.ssbo_macro_mapped[f]) != 0) return -1;
    }

    if (vk_create_image_2d_mips(g_vk.tex_size, g_vk.tex_size, g_vk.tex_layers, VF_VK_TEX_MIPS, VK_FORMAT_R8G8B8A8_UNORM,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D_ARRAY,
                                &g_vk.tex_array, &g_vk.tex_array_mem, &g_vk.tex_array_view) != 0) return -1;

    /* Transition all layers & mips of tex_array to SHADER_READ_ONLY_OPTIMAL */
    {
        uint8_t blank16[16 * 16 * 4];
        memset(blank16, 255, sizeof(blank16));
        g_vk.vkDeviceWaitIdle(g_vk.device);
        VkCommandBuffer cmd = g_vk.cmd_bufs[0];
        g_vk.vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        g_vk.vkBeginCommandBuffer(cmd, &bi);
        VkImageMemoryBarrier b = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.tex_array,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, VF_VK_TEX_MIPS, 0, g_vk.tex_layers },
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        g_vk.vkEndCommandBuffer(cmd);
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, VK_NULL_HANDLE);
        g_vk.vkDeviceWaitIdle(g_vk.device);
        (void)blank16;
    }

    if (vk_create_image_2d(32, 32, 1, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.sun_tex, &g_vk.sun_mem, &g_vk.sun_view) != 0) return -1;
    if (vk_create_image_2d(32, 32, 1, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.moon_tex, &g_vk.moon_mem, &g_vk.moon_view) != 0) return -1;

    /* Transition sun/moon to SHADER_READ_ONLY_OPTIMAL with blank fallback */
    uint8_t blank32[32 * 32 * 4];
    memset(blank32, 255, sizeof(blank32));
    vk_upload_image_layer(g_vk.sun_tex, 32, 32, 0, 1, blank32);
    vk_upload_image_layer(g_vk.moon_tex, 32, 32, 0, 1, blank32);

    /* Toroidal 64x64 RGBA16F footprint trail map (binding 12) */
    if (vk_create_image_2d(64, 64, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.fp_tex, &g_vk.fp_mem, &g_vk.fp_view) != 0) return -1;
    {
        VkCommandBuffer cmd = g_vk.cmd_bufs[0];
        g_vk.vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        g_vk.vkBeginCommandBuffer(cmd, &bi);
        VkImageMemoryBarrier b = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.fp_tex,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        g_vk.vkEndCommandBuffer(cmd);
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, VK_NULL_HANDLE);
        g_vk.vkDeviceWaitIdle(g_vk.device);
    }
    VkSamplerCreateInfo fpsci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT
    };
    if (g_vk.vkCreateSampler(g_vk.device, &fpsci, NULL, &g_vk.fp_sampler) != VK_SUCCESS) return -1;

    /* Block sampler: NEAREST up close (crisp pixel art), LINEAR mipmaps + 8x Aniso far (zero noise) */
    VkSamplerCreateInfo tsci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .mipLodBias = -0.25f,
        .anisotropyEnable = VK_TRUE,
        .maxAnisotropy = 8.0f,
        .minLod = 0.0f,
        .maxLod = (float)(VF_VK_TEX_MIPS - 1u)
    };
    if (g_vk.vkCreateSampler(g_vk.device, &tsci, NULL, &g_vk.tex_sampler) != VK_SUCCESS) return -1;

    VkSamplerCreateInfo ssci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
    };
    if (g_vk.vkCreateSampler(g_vk.device, &ssci, NULL, &g_vk.sky_sampler) != VK_SUCCESS) return -1;

    VkSamplerCreateInfo bsci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
    };
    if (g_vk.vkCreateSampler(g_vk.device, &bsci, NULL, &g_vk.bloom_sampler) != VK_SUCCESS) return -1;

    VkDescriptorSetLayoutBinding wb[13] = {0};
    wb[0]  = (VkDescriptorSetLayoutBinding){ 0,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[1]  = (VkDescriptorSetLayoutBinding){ 1,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[2]  = (VkDescriptorSetLayoutBinding){ 2,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    wb[3]  = (VkDescriptorSetLayoutBinding){ 3,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[4]  = (VkDescriptorSetLayoutBinding){ 4,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    wb[5]  = (VkDescriptorSetLayoutBinding){ 5,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    wb[6]  = (VkDescriptorSetLayoutBinding){ 6,  VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    wb[7]  = (VkDescriptorSetLayoutBinding){ 7,  VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    wb[8]  = (VkDescriptorSetLayoutBinding){ 8,  VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    wb[9]  = (VkDescriptorSetLayoutBinding){ 9,  VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    wb[10] = (VkDescriptorSetLayoutBinding){ 10, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[11] = (VkDescriptorSetLayoutBinding){ 11, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[12] = (VkDescriptorSetLayoutBinding){ 12, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };

    VkDescriptorSetLayoutCreateInfo dslci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 13, .pBindings = wb
    };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &dslci, NULL, &g_vk.w_dsl) != VK_SUCCESS) return -1;

    VkDescriptorPoolSize psizes[3] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         8u * VF_VK_FRAMES_IN_FLIGHT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4u * VF_VK_FRAMES_IN_FLIGHT },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,         1u * VF_VK_FRAMES_IN_FLIGHT }
    };
    VkDescriptorPoolCreateInfo dpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = VF_VK_FRAMES_IN_FLIGHT, .poolSizeCount = 3, .pPoolSizes = psizes
    };
    if (g_vk.vkCreateDescriptorPool(g_vk.device, &dpci, NULL, &g_vk.w_dpool) != VK_SUCCESS) return -1;

    VkDescriptorSetLayout dlayouts[VF_VK_FRAMES_IN_FLIGHT] = { g_vk.w_dsl, g_vk.w_dsl };
    VkDescriptorSetAllocateInfo dsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g_vk.w_dpool, .descriptorSetCount = VF_VK_FRAMES_IN_FLIGHT, .pSetLayouts = dlayouts
    };
    if (g_vk.vkAllocateDescriptorSets(g_vk.device, &dsai, g_vk.w_dsets) != VK_SUCCESS) return -1;

    for (uint32_t f = 0; f < VF_VK_FRAMES_IN_FLIGHT; ++f) {
        if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_DYN * 48u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_dyn[f], &g_vk.ssbo_dyn_mem[f], &g_vk.ssbo_dyn_mapped[f]) != 0) return -1;
        if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_LIGHTS * 48u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_lights[f], &g_vk.ssbo_lights_mem[f], &g_vk.ssbo_lights_mapped[f]) != 0) return -1;
        if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_CMDS * 16u, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.indirect_buf[f], &g_vk.indirect_mem[f], &g_vk.indirect_mapped[f]) != 0) return -1;
        if (vk_create_buffer(sizeof(vf_vk_world_ubo_t), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.world_ubo[f], &g_vk.world_ubo_mem[f], &g_vk.world_ubo_mapped[f]) != 0) return -1;
        if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_FLORA * 8u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_flora[f], &g_vk.ssbo_flora_mem[f], &g_vk.ssbo_flora_mapped[f]) != 0) return -1;
        if (vk_create_buffer(17u * 16u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_flora_field[f], &g_vk.ssbo_flora_field_mem[f], &g_vk.ssbo_flora_field_mapped[f]) != 0) return -1;
        if (vk_create_buffer(VF_VK_FP_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.fp_stage[f], &g_vk.fp_stage_mem[f], &g_vk.fp_stage_mapped[f]) != 0) return -1;

        VkDescriptorBufferInfo bi_faces   = { g_vk.ssbo_faces,     0, (VkDeviceSize)VF_VK_MAX_FACES * 8u };
        VkDescriptorBufferInfo bi_origins = { g_vk.ssbo_origins,   0, (VkDeviceSize)VF_VK_MAX_SECTIONS * 16u };
        VkDescriptorBufferInfo bi_occ     = { g_vk.ssbo_occ[f],    0, VF_VK_OCC_BYTES };
        VkDescriptorBufferInfo bi_dyn     = { g_vk.ssbo_dyn[f],    0, (VkDeviceSize)VF_VK_MAX_DYN * 48u };
        VkDescriptorBufferInfo bi_macro   = { g_vk.ssbo_macro[f],  0, VF_VK_MACRO_BYTES };
        VkDescriptorBufferInfo bi_lights  = { g_vk.ssbo_lights[f], 0, (VkDeviceSize)VF_VK_MAX_LIGHTS * 48u };
        VkDescriptorBufferInfo bi_ubo     = { g_vk.world_ubo[f],   0, sizeof(vf_vk_world_ubo_t) };

        VkDescriptorImageInfo ii_arr  = { g_vk.tex_sampler, g_vk.tex_array_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo ii_sun  = { g_vk.sky_sampler, g_vk.sun_view,       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo ii_moon = { g_vk.sky_sampler, g_vk.moon_view,      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };

        VkDescriptorBufferInfo bi_flora  = { g_vk.ssbo_flora[f],       0, (VkDeviceSize)VF_VK_MAX_FLORA * 8u };
        VkDescriptorBufferInfo bi_ffield = { g_vk.ssbo_flora_field[f], 0, 17u * 16u };
        VkDescriptorImageInfo  ii_fp     = { g_vk.fp_sampler, g_vk.fp_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };

        VkWriteDescriptorSet wr[13] = {0};
        wr[0]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 0,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_faces };
        wr[1]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 1,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_origins };
        wr[2]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 2,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_occ };
        wr[3]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 3,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_dyn };
        wr[4]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 4,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_macro };
        wr[5]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 5,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_lights };
        wr[6]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 6,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_arr };
        wr[7]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 7,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_sun };
        wr[8]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 8,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_moon };
        wr[9]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 9,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi_ubo };
        wr[10] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 10, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_flora };
        wr[11] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 11, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_ffield };
        wr[12] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 12, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_fp };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 13, wr, 0, NULL);
    }

    VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(vf_vk_sky_push_t) };
    VkPipelineLayoutCreateInfo plci = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &g_vk.w_dsl,
        .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr
    };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &plci, NULL, &g_vk.w_pipe_layout) != VK_SUCCESS) return -1;

    VkFormat gbuf_fmts[3] = {
        VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_R16G16B16A16_SFLOAT
    };
    g_vk.w_pipe_solid = vk_build_pipeline_ex(spv_vk_solid_vert, spv_vk_solid_vert_size,
                                             spv_vk_solid_frag, spv_vk_solid_frag_size,
                                             g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                             VK_CULL_MODE_BACK_BIT, VK_TRUE, VK_TRUE, VK_FALSE,
                                             3u, gbuf_fmts, VK_FORMAT_D32_SFLOAT);
    g_vk.w_pipe_dyn = vk_build_pipeline_ex(spv_vk_dyn_vert, spv_vk_dyn_vert_size,
                                           spv_vk_solid_frag, spv_vk_solid_frag_size,
                                           g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                           VK_CULL_MODE_BACK_BIT, VK_TRUE, VK_TRUE, VK_FALSE,
                                           3u, gbuf_fmts, VK_FORMAT_D32_SFLOAT);
    g_vk.w_pipe_flora = vk_build_pipeline_ex(spv_vk_flora_vert, spv_vk_flora_vert_size,
                                             spv_vk_flora_frag, spv_vk_flora_frag_size,
                                             g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                             VK_CULL_MODE_NONE, VK_TRUE, VK_TRUE, VK_FALSE,
                                             3u, gbuf_fmts, VK_FORMAT_D32_SFLOAT);
    g_vk.w_pipe_sky = vk_build_pipeline(spv_vk_sky_vert, spv_vk_sky_vert_size,
                                        spv_vk_sky_frag, spv_vk_sky_frag_size,
                                        g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                        VK_CULL_MODE_NONE, VK_FALSE, VK_FALSE, VK_TRUE,
                                        VK_FORMAT_D32_SFLOAT);
    g_vk.w_pipe_outline = vk_build_pipeline(spv_vk_outline_vert, spv_vk_outline_vert_size,
                                            spv_vk_outline_frag, spv_vk_outline_frag_size,
                                            g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
                                            VK_CULL_MODE_NONE, VK_TRUE, VK_FALSE, VK_TRUE,
                                            VK_FORMAT_D32_SFLOAT);
    if (!g_vk.w_pipe_solid || !g_vk.w_pipe_dyn || !g_vk.w_pipe_flora || !g_vk.w_pipe_sky || !g_vk.w_pipe_outline) return -1;

    VkSamplerCreateInfo gsci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
    };
    if (g_vk.vkCreateSampler(g_vk.device, &gsci, NULL, &g_vk.gbuf_sampler) != VK_SUCCESS) return -1;

    VkDescriptorSetLayoutBinding lb[4] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          1, VK_SHADER_STAGE_COMPUTE_BIT, NULL }
    };
    VkDescriptorSetLayoutCreateInfo ldci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 4, .pBindings = lb };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &ldci, NULL, &g_vk.light_dsl) != VK_SUCCESS) return -1;

    VkDescriptorSetLayoutBinding cb[6] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL }
    };
    VkDescriptorSetLayoutCreateInfo cdci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 6, .pBindings = cb };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &cdci, NULL, &g_vk.comp_dsl) != VK_SUCCESS) return -1;

    VkDescriptorPoolSize lc_sizes[3] = {
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8u },
        { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          1u },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         1u }
    };
    VkDescriptorPoolCreateInfo lcpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 2u, .poolSizeCount = 3u, .pPoolSizes = lc_sizes
    };
    if (g_vk.vkCreateDescriptorPool(g_vk.device, &lcpci, NULL, &g_vk.lc_dpool) != VK_SUCCESS) return -1;

    VkDescriptorSetLayout lc_layouts[2] = { g_vk.light_dsl, g_vk.comp_dsl };
    VkDescriptorSet       lc_sets[2] = {0};
    VkDescriptorSetAllocateInfo lcsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g_vk.lc_dpool, .descriptorSetCount = 2u, .pSetLayouts = lc_layouts
    };
    if (g_vk.vkAllocateDescriptorSets(g_vk.device, &lcsai, lc_sets) != VK_SUCCESS) return -1;
    g_vk.light_dset = lc_sets[0];
    g_vk.comp_dset  = lc_sets[1];

    /* Auto-Exposure SSBO (16B: exposure, avg_lum, pad, pad) */
    if (vk_create_buffer(16u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &g_vk.ssbo_exposure, &g_vk.ssbo_exposure_mem, &g_vk.ssbo_exposure_mapped) != 0) return -1;
    { float init_exp[4] = { 1.0f, 0.25f, 0.0f, 0.0f }; memcpy(g_vk.ssbo_exposure_mapped, init_exp, 16u); }

    /* Bloom & Exposure Descriptor Set Layouts + Pool */
    VkDescriptorSetLayoutBinding bb[2] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          1, VK_SHADER_STAGE_COMPUTE_BIT, NULL }
    };
    VkDescriptorSetLayoutCreateInfo bdci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = bb };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &bdci, NULL, &g_vk.bloom_dsl) != VK_SUCCESS) return -1;

    VkDescriptorSetLayoutBinding eb[2] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         1, VK_SHADER_STAGE_COMPUTE_BIT, NULL }
    };
    VkDescriptorSetLayoutCreateInfo edci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = eb };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &edci, NULL, &g_vk.exp_dsl) != VK_SUCCESS) return -1;

    VkDescriptorPoolSize bp_sizes[3] = {
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8u },
        { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          7u },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         1u }
    };
    VkDescriptorPoolCreateInfo bppci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 8u, .poolSizeCount = 3u, .pPoolSizes = bp_sizes
    };
    if (g_vk.vkCreateDescriptorPool(g_vk.device, &bppci, NULL, &g_vk.bloom_dpool) != VK_SUCCESS) return -1;

    VkDescriptorSetLayout bp_layouts[8] = {
        g_vk.bloom_dsl, g_vk.bloom_dsl, g_vk.bloom_dsl, g_vk.bloom_dsl,
        g_vk.bloom_dsl, g_vk.bloom_dsl, g_vk.bloom_dsl, g_vk.exp_dsl
    };
    VkDescriptorSet bp_sets[8] = {0};
    VkDescriptorSetAllocateInfo bpsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g_vk.bloom_dpool, .descriptorSetCount = 8u, .pSetLayouts = bp_layouts
    };
    if (g_vk.vkAllocateDescriptorSets(g_vk.device, &bpsai, bp_sets) != VK_SUCCESS) return -1;
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS; ++i) g_vk.bloom_down_dset[i] = bp_sets[i];
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS - 1u; ++i) g_vk.bloom_up_dset[i] = bp_sets[4u + i];
    g_vk.exp_dset = bp_sets[7];

    VkDescriptorSetLayout l_sets[2] = { g_vk.w_dsl, g_vk.light_dsl };
    VkPipelineLayoutCreateInfo lplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 2, .pSetLayouts = l_sets };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &lplci, NULL, &g_vk.light_pipe_layout) != VK_SUCCESS) return -1;

    VkShaderModule cs = vk_make_shader(spv_vk_light_comp, spv_vk_light_comp_size);
    if (!cs) return -1;
    VkComputePipelineCreateInfo cpci = {
        .sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage  = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = cs, .pName = "main" },
        .layout = g_vk.light_pipe_layout
    };
    if (g_vk.vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &cpci, NULL, &g_vk.w_pipe_light) != VK_SUCCESS) return -1;
    g_vk.vkDestroyShaderModule(g_vk.device, cs, NULL);

    /* Bloom Down / Up & Exposure Compute Pipelines */
    VkPushConstantRange pc16 = { VK_SHADER_STAGE_COMPUTE_BIT, 0u, 16u };
    VkPipelineLayoutCreateInfo bplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &g_vk.bloom_dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pc16 };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &bplci, NULL, &g_vk.bloom_pipe_layout) != VK_SUCCESS) return -1;

    VkPipelineLayoutCreateInfo eplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &g_vk.exp_dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pc16 };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &eplci, NULL, &g_vk.exp_pipe_layout) != VK_SUCCESS) return -1;

    { VkShaderModule m = vk_make_shader(spv_vk_bloom_down_comp, spv_vk_bloom_down_comp_size); if (!m) return -1;
      VkComputePipelineCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main" }, .layout = g_vk.bloom_pipe_layout };
      if (g_vk.vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &ci, NULL, &g_vk.w_pipe_bloom_down) != VK_SUCCESS) return -1;
      g_vk.vkDestroyShaderModule(g_vk.device, m, NULL); }
    { VkShaderModule m = vk_make_shader(spv_vk_bloom_up_comp, spv_vk_bloom_up_comp_size); if (!m) return -1;
      VkComputePipelineCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main" }, .layout = g_vk.bloom_pipe_layout };
      if (g_vk.vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &ci, NULL, &g_vk.w_pipe_bloom_up) != VK_SUCCESS) return -1;
      g_vk.vkDestroyShaderModule(g_vk.device, m, NULL); }
    { VkShaderModule m = vk_make_shader(spv_vk_exposure_comp, spv_vk_exposure_comp_size); if (!m) return -1;
      VkComputePipelineCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main" }, .layout = g_vk.exp_pipe_layout };
      if (g_vk.vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &ci, NULL, &g_vk.w_pipe_exposure) != VK_SUCCESS) return -1;
      g_vk.vkDestroyShaderModule(g_vk.device, m, NULL); }

    VkDescriptorSetLayout c_sets[2] = { g_vk.w_dsl, g_vk.comp_dsl };
    VkPipelineLayoutCreateInfo cplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 2, .pSetLayouts = c_sets };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &cplci, NULL, &g_vk.comp_pipe_layout) != VK_SUCCESS) return -1;

    g_vk.w_pipe_comp = vk_build_pipeline(spv_vk_composite_vert, spv_vk_composite_vert_size,
                                         spv_vk_composite_frag, spv_vk_composite_frag_size,
                                         g_vk.comp_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                         VK_CULL_MODE_NONE, VK_FALSE, VK_FALSE, VK_FALSE,
                                         VK_FORMAT_D32_SFLOAT);
    if (!g_vk.w_pipe_comp) return -1;

    g_vk.world_ready = 1;
    vk_update_deferred_dsets();
    printf("[VoxelFlow][VK] 3D World Pipeline ready (Mipmaps+Aniso8x + HDR GGX + Bloom + Auto-Exposure + AgX)\n");
    fflush(stdout);
    return 0;
}

int vf_vk_upload_sprite_rgba(uint32_t layer, const void *rgba, uint32_t w, uint32_t h) {
    if (!g_vk.world_ready || !rgba || layer >= g_vk.tex_layers) return -1;
    if (g_vk.world_frame_open) {
        if (w <= 16u && h <= 16u && g_vk.pending_tex_count < VF_VK_PENDING_TEX_MAX) {
            vf_vk_pending_tex_t *pt = &g_vk.pending_tex[g_vk.pending_tex_count++];
            pt->is_ui = 0u; pt->layer = (uint16_t)layer; pt->w = (uint16_t)w; pt->h = (uint16_t)h;
            memcpy(pt->rgba, rgba, (size_t)w * (size_t)h * 4u);
        }
        return 0;
    }
    vk_upload_image_layer_mips(g_vk.tex_array, w, h, layer, VF_VK_TEX_MIPS, rgba);
    return 0;
}

void vf_vk_upload_sky_textures(const void *sun_rgba32, const void *moon_rgba32) {
    if (!g_vk.world_ready) return;
    if (sun_rgba32)  vk_upload_image_layer(g_vk.sun_tex,  32, 32, 0, 1, sun_rgba32);
    if (moon_rgba32) vk_upload_image_layer(g_vk.moon_tex, 32, 32, 0, 1, moon_rgba32);
}

void vf_vk_upload_section(uint32_t sec_idx, int32_t sx, int32_t sy, int32_t sz,
                          const void *faces, uint32_t face_offset, uint32_t face_count) {
    if (!g_vk.world_ready || sec_idx >= VF_VK_MAX_SECTIONS) return;
    int32_t *orig = (int32_t *)g_vk.ssbo_origins_mapped + (size_t)sec_idx * 4u;
    orig[0] = sx; orig[1] = sy; orig[2] = sz; orig[3] = 0;
    if (faces && face_count > 0 && face_offset + face_count <= VF_VK_MAX_FACES) {
        uint8_t *dst = (uint8_t *)g_vk.ssbo_faces_mapped + (size_t)face_offset * 8u;
        memcpy(dst, faces, (size_t)face_count * 8u);
    }
}

void vf_vk_upload_occ(const int32_t origin[3], const uint32_t *occ_words, uint32_t occ_cnt,
                      const uint32_t *macro_words, uint32_t macro_cnt) {
    if (!g_vk.world_ready) return;
    memcpy(g_vk.occ_cpu_origin, origin, 12);
    if (occ_words && occ_cnt > 0 && g_vk.occ_cpu_words) {
        size_t b = (size_t)occ_cnt * 4u;
        if (b > VF_VK_OCC_BYTES) b = VF_VK_OCC_BYTES;
        memcpy(g_vk.occ_cpu_words, occ_words, b);
    }
    if (macro_words && macro_cnt > 0) {
        size_t b = (size_t)macro_cnt * 4u;
        if (b > VF_VK_MACRO_BYTES) b = VF_VK_MACRO_BYTES;
        memcpy(g_vk.occ_cpu_macro, macro_words, b);
    }
    g_vk.occ_dirty_mask = (1u << VF_VK_FRAMES_IN_FLIGHT) - 1u;
    if (g_vk.world_frame_open) {
        uint32_t f = g_vk.frame_idx;
        memcpy(g_vk.occ_origin[f], g_vk.occ_cpu_origin, 12);
        if (g_vk.occ_cpu_words) memcpy(g_vk.ssbo_occ_mapped[f], g_vk.occ_cpu_words, VF_VK_OCC_BYTES);
        memcpy(g_vk.ssbo_macro_mapped[f], g_vk.occ_cpu_macro, VF_VK_MACRO_BYTES);
        g_vk.occ_dirty_mask &= ~(1u << f);
    }
}

void vf_vk_set_lights(const void *lights, uint32_t count, const float ambient[3]) {
    if (!g_vk.world_ready) return;
    if (count > VF_VK_MAX_LIGHTS) count = VF_VK_MAX_LIGHTS;
    g_vk.light_count = count;
    memcpy(g_vk.ambient, ambient, 12);
    if (lights && count > 0) {
        memcpy(g_vk.ssbo_lights_mapped[g_vk.frame_idx], lights, (size_t)count * 48u);
    }
}

static void vk_begin_cmd_and_pass(int fb_w, int fb_h, const float clear_rgb[3], int with_depth) {
    if (g_vk.need_recreate) {
        g_vk.vkDeviceWaitIdle(g_vk.device);
        vk_destroy_swapchain();
        if (vk_create_swapchain(fb_w, fb_h) != 0) return;
        g_vk.need_recreate = 0;
    }

    vk_flush_pending_tex();
    uint32_t f = g_vk.frame_idx;
    g_vk.vkWaitForFences(g_vk.device, 1, &g_vk.in_flight_fence[f], VK_TRUE, UINT64_MAX);

    uint32_t img_idx = 0;
    VkResult acq = g_vk.vkAcquireNextImageKHR(g_vk.device, g_vk.swapchain, UINT64_MAX,
                                              g_vk.img_avail_sem[f], VK_NULL_HANDLE, &img_idx);
    if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
        g_vk.vkDeviceWaitIdle(g_vk.device);
        vk_destroy_swapchain();
        if (vk_create_swapchain(fb_w, fb_h) != 0) return;
        acq = g_vk.vkAcquireNextImageKHR(g_vk.device, g_vk.swapchain, UINT64_MAX,
                                         g_vk.img_avail_sem[f], VK_NULL_HANDLE, &img_idx);
        if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) {
            printf("[VoxelFlow][VK] Acquire retry failed: %d\n", (int)acq);
            fflush(stdout);
            return;
        }
    }
    g_vk.cur_img_idx = img_idx;
    g_vk.ui_ssbo_cursor = 0u;
    g_vk.vkResetFences(g_vk.device, 1, &g_vk.in_flight_fence[f]);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    g_vk.vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    g_vk.vkBeginCommandBuffer(cmd, &bi);

    VkImageMemoryBarrier to_col = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_vk.swap_images[img_idx],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
    };
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                              VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              0, 0, NULL, 0, NULL, 1, &to_col);

    if (with_depth) {
        VkImageMemoryBarrier to_dep = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.depth_image,
            .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 },
            .dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
                                  0, 0, NULL, 0, NULL, 1, &to_dep);
    }

    VkRenderingAttachmentInfo color_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.swap_views[img_idx],
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue.color = {{ clear_rgb[0], clear_rgb[1], clear_rgb[2], 1.0f }}
    };
    VkRenderingAttachmentInfo depth_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.depth_view,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .clearValue.depthStencil = { 1.0f, 0u }
    };

    VkRenderingInfo ri = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, g_vk.swap_extent },
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color_att,
        .pDepthAttachment = with_depth ? &depth_att : NULL
    };
    g_vk.vkCmdBeginRendering(cmd, &ri);
    g_vk.world_frame_open = 1;
}

static void vk_end_pass_and_present(void) {
    if (!g_vk.world_frame_open) return;
    uint32_t f = g_vk.frame_idx;
    VkCommandBuffer cmd = g_vk.cmd_bufs[f];

    g_vk.vkCmdEndRendering(cmd);

    VkImageMemoryBarrier to_pres = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_vk.swap_images[g_vk.cur_img_idx],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
    };
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                              0, 0, NULL, 0, NULL, 1, &to_pres);
    g_vk.vkEndCommandBuffer(cmd);

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = 1, .pWaitSemaphores = &g_vk.img_avail_sem[f],
        .pWaitDstStageMask = &wait_stage,
        .commandBufferCount = 1, .pCommandBuffers = &cmd,
        .signalSemaphoreCount = 1, .pSignalSemaphores = &g_vk.render_done_sem[g_vk.cur_img_idx]
    };
    static int s_pres_diag = 0;
    if (!s_pres_diag) { printf("[VoxelFlow][VK] end_pass: submitting frame f=%u img=%u\n", f, g_vk.cur_img_idx); fflush(stdout); }
    VkResult sub_res = g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, g_vk.in_flight_fence[f]);
    if (!s_pres_diag) { printf("[VoxelFlow][VK] end_pass: submit_res=%d\n", (int)sub_res); fflush(stdout); }

    VkPresentInfoKHR pi = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1, .pWaitSemaphores = &g_vk.render_done_sem[g_vk.cur_img_idx],
        .swapchainCount = 1, .pSwapchains = &g_vk.swapchain,
        .pImageIndices = &g_vk.cur_img_idx
    };
    VkResult pres = g_vk.vkQueuePresentKHR(g_vk.gfx_queue, &pi);
    if (!s_pres_diag) {
        s_pres_diag = 1;
        printf("[VoxelFlow][VK] end_pass: present_res=%d\n", (int)pres);
        fflush(stdout);
    }
    if (pres == VK_ERROR_OUT_OF_DATE_KHR || pres == VK_SUBOPTIMAL_KHR) {
        g_vk.need_recreate = 1;
    }

    g_vk.frame_idx = (f + 1u) % VF_VK_FRAMES_IN_FLIGHT;
    g_vk.global_frame++;
    g_vk.world_frame_open = 0;
}

static void vk_set_3d_viewport(VkCommandBuffer cmd) {
    /* Negative height flips OpenGL clip-space Y into Vulkan clip-space Y while keeping CCW winding */
    VkViewport vp = { 0.0f, (float)g_vk.swap_extent.height, (float)g_vk.swap_extent.width, -(float)g_vk.swap_extent.height, 0.0f, 1.0f };
    VkRect2D   sc = { {0, 0}, g_vk.swap_extent };
    g_vk.vkCmdSetViewport(cmd, 0, 1, &vp);
    g_vk.vkCmdSetScissor(cmd, 0, 1, &sc);
}

static void vk_update_world_ubo(const float vp[16], const float cam[3], const float fog[3], float fog_end) {
    vf_vk_world_ubo_t ubo = {0};
    memcpy(ubo.view_proj, vp, 64);
    ubo.cam_pos[0] = cam[0]; ubo.cam_pos[1] = cam[1]; ubo.cam_pos[2] = cam[2];
    ubo.fog_color_end[0] = fog[0]; ubo.fog_color_end[1] = fog[1]; ubo.fog_color_end[2] = fog[2];
    ubo.fog_color_end[3] = fog_end;
    uint32_t f_ubo = g_vk.frame_idx;
    ubo.occ_origin_count[0] = g_vk.occ_origin[f_ubo][0];
    ubo.occ_origin_count[1] = g_vk.occ_origin[f_ubo][1];
    ubo.occ_origin_count[2] = g_vk.occ_origin[f_ubo][2];
    ubo.occ_origin_count[3] = (int32_t)g_vk.light_count;
    ubo.ambient_frame[0] = g_vk.ambient[0];
    ubo.ambient_frame[1] = g_vk.ambient[1];
    ubo.ambient_frame[2] = g_vk.ambient[2];
    memcpy(&ubo.ambient_frame[3], &g_vk.global_frame, 4);
    memcpy(g_vk.world_ubo_mapped[g_vk.frame_idx], &ubo, sizeof(ubo));
}

static void vk_flush_gbuf_to_swapchain(void) {
    if (!g_vk.gbuf_pass_open) return;
    uint32_t f = g_vk.frame_idx;
    VkCommandBuffer cmd = g_vk.cmd_bufs[f];

    g_vk.vkCmdEndRendering(cmd);

    VkImageMemoryBarrier to_comp[4] = {0};
    VkImage gimgs[3] = { g_vk.g_albedo, g_vk.g_normal, g_vk.g_relpos };
    for (int i = 0; i < 3; ++i) {
        to_comp[i].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to_comp[i].oldLayout           = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        to_comp[i].newLayout           = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        to_comp[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_comp[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_comp[i].image               = gimgs[i];
        to_comp[i].subresourceRange    = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        to_comp[i].srcAccessMask       = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        to_comp[i].dstAccessMask       = VK_ACCESS_SHADER_READ_BIT;
    }
    to_comp[3].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_comp[3].oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
    to_comp[3].newLayout           = VK_IMAGE_LAYOUT_GENERAL;
    to_comp[3].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_comp[3].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_comp[3].image               = g_vk.g_light;
    to_comp[3].subresourceRange    = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    to_comp[3].dstAccessMask       = VK_ACCESS_SHADER_WRITE_BIT;
    g_vk.vkCmdPipelineBarrier(cmd,
                              VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                              0, 0, NULL, 0, NULL, 4, to_comp);

    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.w_pipe_light);
    VkDescriptorSet l_sets[2] = { g_vk.w_dsets[f], g_vk.light_dset };
    g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.light_pipe_layout,
                                 0, 2, l_sets, 0, NULL);
    uint32_t gx = (g_vk.swap_extent.width  + 7u) / 8u;
    uint32_t gy = (g_vk.swap_extent.height + 7u) / 8u;
    g_vk.vkCmdDispatch(cmd, gx, gy, 1u);

    /* Transition g_light GENERAL -> SHADER_READ_ONLY_OPTIMAL for Bloom, Exposure & Composite */
    VkImageMemoryBarrier light_ro = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_GENERAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_vk.g_light, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
    };
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                              0, 0, NULL, 0, NULL, 1, &light_ro);

    /* Pass 2B: GPU Auto-Exposure (1 workgroup = 256 stratified samples) */
    {
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.w_pipe_exposure);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.exp_pipe_layout, 0, 1, &g_vk.exp_dset, 0, NULL);
        float exp_pc[4] = {
            g_vk.world_clear_rgb[0] * g_vk.world_clear_rgb[0],
            g_vk.world_clear_rgb[1] * g_vk.world_clear_rgb[1],
            g_vk.world_clear_rgb[2] * g_vk.world_clear_rgb[2],
            0.045f
        };
        g_vk.vkCmdPushConstants(cmd, g_vk.exp_pipe_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16u, exp_pc);
        g_vk.vkCmdDispatch(cmd, 1u, 1u, 1u);
    }

    /* Pass 2C: Dual-Kawase HDR Bloom Pyramid (4 down + 3 up) */
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.w_pipe_bloom_down);
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS; ++i) {
        VkImageMemoryBarrier bs[2];
        uint32_t bcnt = 0u;
        if (i > 0u) {
            bs[bcnt++] = (VkImageMemoryBarrier){
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = g_vk.g_bloom[i - 1u], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
            };
        }
        bs[bcnt++] = (VkImageMemoryBarrier){
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.g_bloom[i], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                  0, 0, NULL, 0, NULL, bcnt, bs);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.bloom_pipe_layout, 0, 1, &g_vk.bloom_down_dset[i], 0, NULL);
        float bpc[4] = { 1.35f, 0.50f, (i == 0u) ? 1.0f : 0.0f, 0.0f };
        g_vk.vkCmdPushConstants(cmd, g_vk.bloom_pipe_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16u, bpc);
        g_vk.vkCmdDispatch(cmd, (g_vk.bloom_ext[i].width + 7u) / 8u, (g_vk.bloom_ext[i].height + 7u) / 8u, 1u);
    }
    {
        VkImageMemoryBarrier b_last = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_GENERAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.g_bloom[VF_VK_BLOOM_MIPS - 1u], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                  0, 0, NULL, 0, NULL, 1, &b_last);
    }
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.w_pipe_bloom_up);
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS - 1u; ++i) {
        uint32_t dst_i = (VF_VK_BLOOM_MIPS - 2u) - i;
        VkImageMemoryBarrier to_gen = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.g_bloom[dst_i], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_SHADER_READ_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                  0, 0, NULL, 0, NULL, 1, &to_gen);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.bloom_pipe_layout, 0, 1, &g_vk.bloom_up_dset[i], 0, NULL);
        float upc[4] = { 1.25f, 0.85f, 0.0f, 0.0f };
        g_vk.vkCmdPushConstants(cmd, g_vk.bloom_pipe_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16u, upc);
        g_vk.vkCmdDispatch(cmd, (g_vk.bloom_ext[dst_i].width + 7u) / 8u, (g_vk.bloom_ext[dst_i].height + 7u) / 8u, 1u);
        VkImageMemoryBarrier to_ro = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_GENERAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.g_bloom[dst_i], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                  0, 0, NULL, 0, NULL, 1, &to_ro);
    }

    VkMemoryBarrier exp_bar = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
    };
    VkImageMemoryBarrier swap_bar = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_vk.swap_images[g_vk.cur_img_idx],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
    };
    g_vk.vkCmdPipelineBarrier(cmd,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                              VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              0, 1, &exp_bar, 0, NULL, 1, &swap_bar);

    VkRenderingAttachmentInfo col_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.swap_views[g_vk.cur_img_idx],
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue.color = {{ g_vk.world_clear_rgb[0], g_vk.world_clear_rgb[1], g_vk.world_clear_rgb[2], 1.0f }}
    };
    VkRenderingAttachmentInfo dep_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.depth_view,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
        .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE
    };
    VkRenderingInfo ri = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, g_vk.swap_extent },
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &col_att,
        .pDepthAttachment = &dep_att
    };
    g_vk.vkCmdBeginRendering(cmd, &ri);

    /* 1) Sky (sun/moon) behind composite */
    if (g_vk.sky_has_data) {
        vk_set_3d_viewport(cmd);
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_sky);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                     0, 1, &g_vk.w_dsets[f], 0, NULL);
        if (g_vk.sky_sun_alpha > 0.01f && g_vk.sky_sun_dir[1] > -0.25f) {
            vf_vk_sky_push_t sp = {
                { g_vk.sky_sun_dir[0], g_vk.sky_sun_dir[1], g_vk.sky_sun_dir[2], 18.0f },
                { g_vk.sky_sun_tint[0], g_vk.sky_sun_tint[1], g_vk.sky_sun_tint[2], g_vk.sky_sun_alpha }
            };
            g_vk.vkCmdPushConstants(cmd, g_vk.w_pipe_layout,
                                    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                    0, sizeof(sp), &sp);
            g_vk.vkCmdDraw(cmd, 6, 1, 0, 0);
        }
        if (g_vk.sky_moon_alpha > 0.01f && g_vk.sky_moon_dir[1] > -0.25f) {
            vf_vk_sky_push_t sp = {
                { g_vk.sky_moon_dir[0], g_vk.sky_moon_dir[1], g_vk.sky_moon_dir[2], 13.0f },
                { g_vk.sky_moon_tint[0], g_vk.sky_moon_tint[1], g_vk.sky_moon_tint[2], g_vk.sky_moon_alpha }
            };
            g_vk.vkCmdPushConstants(cmd, g_vk.w_pipe_layout,
                                    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                    0, sizeof(sp), &sp);
            g_vk.vkCmdDraw(cmd, 6, 1, 0, 0);
        }
    }

    /* 2) Composite G-Buffer + Checkerboard/VRS Light */
    {
        VkViewport vp = { 0.0f, 0.0f, (float)g_vk.swap_extent.width, (float)g_vk.swap_extent.height, 0.0f, 1.0f };
        VkRect2D   sc = { {0, 0}, g_vk.swap_extent };
        g_vk.vkCmdSetViewport(cmd, 0, 1, &vp);
        g_vk.vkCmdSetScissor(cmd, 0, 1, &sc);
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_comp);
        VkDescriptorSet c_sets[2] = { g_vk.w_dsets[f], g_vk.comp_dset };
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.comp_pipe_layout,
                                     0, 2, c_sets, 0, NULL);
        g_vk.vkCmdDraw(cmd, 3u, 1u, 0u, 0u);
    }

    /* 3) Block Outline with depth test against G-Buffer depth */
    if (g_vk.out_has) {
        vk_set_3d_viewport(cmd);
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_outline);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                     0, 1, &g_vk.w_dsets[f], 0, NULL);
        vf_vk_out_push_t op = { { (float)g_vk.out_hx, (float)g_vk.out_hy, (float)g_vk.out_hz, 0.0f } };
        g_vk.vkCmdPushConstants(cmd, g_vk.w_pipe_layout,
                                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                0, sizeof(op), &op);
        g_vk.vkCmdDraw(cmd, 24u, 1u, 0u, 0u);
    }

    g_vk.gbuf_pass_open = 0;
}

void vf_vk_begin_world_frame(int fb_w, int fb_h, const float clear_rgb[3]) {
    static int s_bwf_diag = 0;
    if (!g_vk.initialized || !g_vk.world_ready) {
        if (!s_bwf_diag) {
            s_bwf_diag = 1;
            printf("[VoxelFlow][VK] begin_world_frame SKIPPED: init=%d ready=%d\n", g_vk.initialized, g_vk.world_ready);
            fflush(stdout);
        }
        return;
    }

    if (g_vk.need_recreate) {
        g_vk.vkDeviceWaitIdle(g_vk.device);
        vk_destroy_swapchain();
        if (vk_create_swapchain(fb_w, fb_h) != 0) return;
        g_vk.need_recreate = 0;
    }

    vk_flush_pending_tex();
    uint32_t f = g_vk.frame_idx;
    g_vk.vkWaitForFences(g_vk.device, 1, &g_vk.in_flight_fence[f], VK_TRUE, UINT64_MAX);

    uint32_t img_idx = 0;
    VkResult acq = g_vk.vkAcquireNextImageKHR(g_vk.device, g_vk.swapchain, UINT64_MAX,
                                              g_vk.img_avail_sem[f], VK_NULL_HANDLE, &img_idx);
    if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
        g_vk.vkDeviceWaitIdle(g_vk.device);
        vk_destroy_swapchain();
        if (vk_create_swapchain(fb_w, fb_h) != 0) return;
        acq = g_vk.vkAcquireNextImageKHR(g_vk.device, g_vk.swapchain, UINT64_MAX,
                                         g_vk.img_avail_sem[f], VK_NULL_HANDLE, &img_idx);
        if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) return;
    }
    g_vk.cur_img_idx = img_idx;
    g_vk.ui_ssbo_cursor = 0u;
    g_vk.vkResetFences(g_vk.device, 1, &g_vk.in_flight_fence[f]);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    g_vk.vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    g_vk.vkBeginCommandBuffer(cmd, &bi);

    if (g_vk.fp_dirty_mask & (1u << f)) {
        memcpy(g_vk.fp_stage_mapped[f], g_vk.fp_cpu, VF_VK_FP_BYTES);
        VkImageMemoryBarrier b1 = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.fp_tex,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_SHADER_READ_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b1);
        VkBufferImageCopy reg = {
            .bufferOffset = 0, .bufferRowLength = 0, .bufferImageHeight = 0,
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .imageOffset = { 0, 0, 0 }, .imageExtent = { 64, 64, 1 }
        };
        g_vk.vkCmdCopyBufferToImage(cmd, g_vk.fp_stage[f], g_vk.fp_tex, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        VkImageMemoryBarrier b2 = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.fp_tex,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
        g_vk.fp_dirty_mask &= ~(1u << f);
    }
    VkImageMemoryBarrier to_gbuf[4] = {0};
    VkImage gimgs[3] = { g_vk.g_albedo, g_vk.g_normal, g_vk.g_relpos };
    for (int i = 0; i < 3; ++i) {
        to_gbuf[i].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to_gbuf[i].oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
        to_gbuf[i].newLayout           = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        to_gbuf[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_gbuf[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_gbuf[i].image               = gimgs[i];
        to_gbuf[i].subresourceRange    = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        to_gbuf[i].dstAccessMask       = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    }
    to_gbuf[3].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_gbuf[3].oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
    to_gbuf[3].newLayout           = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    to_gbuf[3].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_gbuf[3].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_gbuf[3].image               = g_vk.depth_image;
    to_gbuf[3].subresourceRange    = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 };
    to_gbuf[3].dstAccessMask       = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                              VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
                              0, 0, NULL, 0, NULL, 4, to_gbuf);

    VkRenderingAttachmentInfo g_atts[3] = {0};
    VkImageView gviews[3] = { g_vk.g_albedo_view, g_vk.g_normal_view, g_vk.g_relpos_view };
    for (int i = 0; i < 3; ++i) {
        g_atts[i].sType       = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        g_atts[i].imageView   = gviews[i];
        g_atts[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        g_atts[i].loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR;
        g_atts[i].storeOp     = VK_ATTACHMENT_STORE_OP_STORE;
        g_atts[i].clearValue.color = (VkClearColorValue){{ 0.0f, 0.0f, 0.0f, 0.0f }};
    }
    VkRenderingAttachmentInfo depth_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.depth_view,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue.depthStencil = { 1.0f, 0u }
    };
    VkRenderingInfo ri = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, g_vk.swap_extent },
        .layerCount = 1,
        .colorAttachmentCount = 3u,
        .pColorAttachments = g_atts,
        .pDepthAttachment = &depth_att
    };
    g_vk.vkCmdBeginRendering(cmd, &ri);

    memcpy(g_vk.world_clear_rgb, clear_rgb, 12);
    g_vk.sky_has_data     = 0;
    g_vk.out_has          = 0;
    g_vk.gbuf_pass_open   = 1;
    g_vk.world_frame_open = 1;

    if (g_vk.occ_dirty_mask & (1u << f)) {
        memcpy(g_vk.occ_origin[f], g_vk.occ_cpu_origin, 12);
        if (g_vk.occ_cpu_words) memcpy(g_vk.ssbo_occ_mapped[f], g_vk.occ_cpu_words, VF_VK_OCC_BYTES);
        memcpy(g_vk.ssbo_macro_mapped[f], g_vk.occ_cpu_macro, VF_VK_MACRO_BYTES);
        g_vk.occ_dirty_mask &= ~(1u << f);
    }
    if (!s_bwf_diag) {
        s_bwf_diag = 1;
        printf("[VoxelFlow][VK] begin_world_frame AFTER: open=%d fb=%dx%d clr=(%.2f,%.2f,%.2f)\n",
               g_vk.world_frame_open, fb_w, fb_h, clear_rgb[0], clear_rgb[1], clear_rgb[2]);
        fflush(stdout);
    }
}

void vf_vk_draw_sky(const float vp[16], const float sun_dir[3], const float sun_tint[3], float sun_alpha,
                    const float moon_dir[3], const float moon_tint[3], float moon_alpha) {
    if (!g_vk.world_frame_open || !g_vk.world_ready) return;
    memcpy(g_vk.sky_vp, vp, 64);
    memcpy(g_vk.sky_sun_dir, sun_dir, 12);
    memcpy(g_vk.sky_sun_tint, sun_tint, 12);
    g_vk.sky_sun_alpha = sun_alpha;
    memcpy(g_vk.sky_moon_dir, moon_dir, 12);
    memcpy(g_vk.sky_moon_tint, moon_tint, 12);
    g_vk.sky_moon_alpha = moon_alpha;
    g_vk.sky_has_data = 1;
}

void vf_vk_draw_solid(const void *cmds, uint32_t cmd_count, const float vp[16],
                      const float cam_pos[3], const float fog_color[3], float fog_end) {
    if (!g_vk.world_frame_open || !g_vk.world_ready || !cmds || cmd_count == 0u) return;
    if (cmd_count > VF_VK_MAX_CMDS) cmd_count = VF_VK_MAX_CMDS;

    uint32_t f = g_vk.frame_idx;
    memcpy(g_vk.indirect_mapped[f], cmds, (size_t)cmd_count * 16u);
    vk_update_world_ubo(vp, cam_pos, fog_color, fog_end);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    vk_set_3d_viewport(cmd);
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_solid);
    g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                 0, 1, &g_vk.w_dsets[f], 0, NULL);
    static int s_vk_solid_diag = 0;
    if (!s_vk_solid_diag) {
        s_vk_solid_diag = 1;
        const uint32_t *c0 = (const uint32_t *)cmds;
        printf("[VoxelFlow][VK] draw_solid: cmd_cnt=%u first=(cnt=%u inst=%u first=%u base=%u) cam=(%.1f,%.1f,%.1f) lights=%u\n",
               cmd_count, c0[0], c0[1], c0[2], c0[3], cam_pos[0], cam_pos[1], cam_pos[2], g_vk.light_count);
        fflush(stdout);
    }
    g_vk.vkCmdDrawIndirect(cmd, g_vk.indirect_buf[f], 0, cmd_count, 16u);
}

void vf_vk_draw_dynamic(const void *instances, uint32_t instance_count, const float vp[16],
                        const float cam_pos[3], const float fog_color[3], float fog_end) {
    if (!g_vk.world_frame_open || !g_vk.world_ready || !instances || instance_count == 0u) return;
    if (instance_count > VF_VK_MAX_DYN) instance_count = VF_VK_MAX_DYN;

    uint32_t f = g_vk.frame_idx;
    memcpy(g_vk.ssbo_dyn_mapped[f], instances, (size_t)instance_count * 48u);
    vk_update_world_ubo(vp, cam_pos, fog_color, fog_end);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    vk_set_3d_viewport(cmd);
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_dyn);
    g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                 0, 1, &g_vk.w_dsets[f], 0, NULL);
    g_vk.vkCmdDraw(cmd, 36u, instance_count, 0u, 0u);
}

void vf_vk_upload_footprints(const uint16_t *rgba16f_64x64) {
    if (!g_vk.world_ready || !rgba16f_64x64) return;
    memcpy(g_vk.fp_cpu, rgba16f_64x64, VF_VK_FP_BYTES);
    g_vk.fp_dirty_mask = (1u << VF_VK_FRAMES_IN_FLIGHT) - 1u;
}

void vf_vk_draw_flora(const void *flora_insts, uint32_t flora_count,
                      const float wind_time[4], const float benders16[64],
                      const float vp[16], const float cam_pos[3],
                      const float fog_color[3], float fog_end)
{
    if (!g_vk.world_frame_open || !g_vk.world_ready || !flora_insts || flora_count == 0u) return;
    if (flora_count > VF_VK_MAX_FLORA) flora_count = VF_VK_MAX_FLORA;

    uint32_t f = g_vk.frame_idx;
    memcpy(g_vk.ssbo_flora_mapped[f], flora_insts, (size_t)flora_count * 8u);
    float *fld = (float *)g_vk.ssbo_flora_field_mapped[f];
    if (wind_time) memcpy(fld, wind_time, 16u);
    else memset(fld, 0, 16u);
    if (benders16) memcpy(fld + 4, benders16, 64u * sizeof(float));
    else memset(fld + 4, 0, 64u * sizeof(float));

    vk_update_world_ubo(vp, cam_pos, fog_color, fog_end);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    vk_set_3d_viewport(cmd);
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_flora);
    g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                 0, 1, &g_vk.w_dsets[f], 0, NULL);
    /* 5 blades * 2 segments * 6 verts = 60 verts per block instance */
    g_vk.vkCmdDraw(cmd, 60u, flora_count, 0u, 0u);
}

void vf_vk_draw_outline(const float vp[16], const float cam_pos[3], int32_t hx, int32_t hy, int32_t hz) {
    if (!g_vk.world_frame_open || !g_vk.world_ready) return;
    memcpy(g_vk.out_vp, vp, 64);
    memcpy(g_vk.out_cam, cam_pos, 12);
    g_vk.out_hx = hx; g_vk.out_hy = hy; g_vk.out_hz = hz;
    g_vk.out_has = 1;
}

void vf_vk_end_world_frame(void) {
    static int s_wf = 0;
    if (s_wf < 2) { printf("[VoxelFlow][VK] end_world_frame #%d begin\n", s_wf); fflush(stdout); }
    if (g_vk.gbuf_pass_open) vk_flush_gbuf_to_swapchain();
    vk_end_pass_and_present();
    if (s_wf < 2) { printf("[VoxelFlow][VK] end_world_frame #%d done\n", s_wf); fflush(stdout); s_wf++; }
}

int vf_vk_render_ui(int fb_w, int fb_h, const float clear_rgb[3],
                    const void *quads, uint32_t quad_count,
                    const void *clips, uint32_t clip_count) {
    if (!g_vk.initialized || fb_w <= 0 || fb_h <= 0) return -1;

    if (g_vk.gbuf_pass_open) vk_flush_gbuf_to_swapchain();
    int standalone = !g_vk.world_frame_open;
    if (standalone) {
        vk_begin_cmd_and_pass(fb_w, fb_h, clear_rgb, 1);
    }
    if (!g_vk.world_frame_open) return -1;

    uint32_t f = g_vk.frame_idx;
    uint32_t max_quads = VF_VK_UI_SSBO_BYTES / 48u;
    uint32_t base_q = g_vk.ui_ssbo_cursor;
    uint32_t draw_q = quad_count;
    if (base_q + draw_q > max_quads) {
        draw_q = (base_q < max_quads) ? (max_quads - base_q) : 0u;
    }
    if (quads && draw_q > 0u) {
        memcpy((uint8_t *)g_vk.ui_ssbo_mapped[f] + (size_t)base_q * 48u, quads, (size_t)draw_q * 48u);
        g_vk.ui_ssbo_cursor += draw_q;
    }
    if (clips && clip_count > 0u) {
        size_t bytes = (size_t)clip_count * 16u;
        if (bytes > VF_VK_UI_UBO_BYTES) bytes = VF_VK_UI_UBO_BYTES;
        memcpy(g_vk.ui_ubo_mapped[f], clips, bytes);
    }

    if (draw_q > 0u) {
        VkCommandBuffer cmd = g_vk.cmd_bufs[f];
        VkViewport vp = { 0.0f, 0.0f, (float)g_vk.swap_extent.width, (float)g_vk.swap_extent.height, 0.0f, 1.0f };
        VkRect2D   sc = { {0, 0}, g_vk.swap_extent };
        g_vk.vkCmdSetViewport(cmd, 0, 1, &vp);
        g_vk.vkCmdSetScissor(cmd, 0, 1, &sc);
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.ui_pipe);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.ui_pipe_layout,
                                     0, 1, &g_vk.ui_dsets[f], 0, NULL);
        vf_vk_push_ui_t push = {
            { (float)g_vk.swap_extent.width, (float)g_vk.swap_extent.height },
            0u, 0u
        };
        g_vk.vkCmdPushConstants(cmd, g_vk.ui_pipe_layout,
                                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                0, sizeof(push), &push);
        g_vk.vkCmdDraw(cmd, draw_q * 6u, 1u, base_q * 6u, 0u);
    }

    if (standalone) {
        vk_end_pass_and_present();
    }
    return 0;
}

void vf_vk_wait_idle(void) {
    if (g_vk.initialized && g_vk.device) g_vk.vkDeviceWaitIdle(g_vk.device);
}

void vf_vk_shutdown(void) {
    if (!g_vk.initialized) return;
    g_vk.vkDeviceWaitIdle(g_vk.device);
    vk_destroy_swapchain();

    if (g_vk.w_pipe_solid)   g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_solid, NULL);
    if (g_vk.w_pipe_dyn)     g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_dyn, NULL);
    if (g_vk.w_pipe_flora)   g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_flora, NULL);
    if (g_vk.w_pipe_sky)     g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_sky, NULL);
    if (g_vk.w_pipe_outline) g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_outline, NULL);
    if (g_vk.w_pipe_light)     g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_light, NULL);
    if (g_vk.w_pipe_comp)      g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_comp, NULL);
    if (g_vk.light_pipe_layout) g_vk.vkDestroyPipelineLayout(g_vk.device, g_vk.light_pipe_layout, NULL);
    if (g_vk.comp_pipe_layout)  g_vk.vkDestroyPipelineLayout(g_vk.device, g_vk.comp_pipe_layout, NULL);
    if (g_vk.lc_dpool)         g_vk.vkDestroyDescriptorPool(g_vk.device, g_vk.lc_dpool, NULL);
    if (g_vk.light_dsl)        g_vk.vkDestroyDescriptorSetLayout(g_vk.device, g_vk.light_dsl, NULL);
    if (g_vk.comp_dsl)         g_vk.vkDestroyDescriptorSetLayout(g_vk.device, g_vk.comp_dsl, NULL);
    if (g_vk.w_pipe_bloom_down) g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_bloom_down, NULL);
    if (g_vk.w_pipe_bloom_up)   g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_bloom_up, NULL);
    if (g_vk.w_pipe_exposure)   g_vk.vkDestroyPipeline(g_vk.device, g_vk.w_pipe_exposure, NULL);
    if (g_vk.bloom_pipe_layout) g_vk.vkDestroyPipelineLayout(g_vk.device, g_vk.bloom_pipe_layout, NULL);
    if (g_vk.exp_pipe_layout)   g_vk.vkDestroyPipelineLayout(g_vk.device, g_vk.exp_pipe_layout, NULL);
    if (g_vk.bloom_dpool)       g_vk.vkDestroyDescriptorPool(g_vk.device, g_vk.bloom_dpool, NULL);
    if (g_vk.bloom_dsl)         g_vk.vkDestroyDescriptorSetLayout(g_vk.device, g_vk.bloom_dsl, NULL);
    if (g_vk.exp_dsl)           g_vk.vkDestroyDescriptorSetLayout(g_vk.device, g_vk.exp_dsl, NULL);
    if (g_vk.bloom_sampler)     g_vk.vkDestroySampler(g_vk.device, g_vk.bloom_sampler, NULL);
    if (g_vk.ssbo_exposure)     g_vk.vkDestroyBuffer(g_vk.device, g_vk.ssbo_exposure, NULL);
    if (g_vk.ssbo_exposure_mem) g_vk.vkFreeMemory(g_vk.device, g_vk.ssbo_exposure_mem, NULL);
    if (g_vk.gbuf_sampler)      g_vk.vkDestroySampler(g_vk.device, g_vk.gbuf_sampler, NULL);
    if (g_vk.w_pipe_layout)  g_vk.vkDestroyPipelineLayout(g_vk.device, g_vk.w_pipe_layout, NULL);
    if (g_vk.w_dpool)        g_vk.vkDestroyDescriptorPool(g_vk.device, g_vk.w_dpool, NULL);
    if (g_vk.w_dsl)          g_vk.vkDestroyDescriptorSetLayout(g_vk.device, g_vk.w_dsl, NULL);

    if (g_vk.ui_pipe)        g_vk.vkDestroyPipeline(g_vk.device, g_vk.ui_pipe, NULL);
    if (g_vk.ui_pipe_layout) g_vk.vkDestroyPipelineLayout(g_vk.device, g_vk.ui_pipe_layout, NULL);
    if (g_vk.ui_dpool)       g_vk.vkDestroyDescriptorPool(g_vk.device, g_vk.ui_dpool, NULL);
    if (g_vk.ui_dsl)         g_vk.vkDestroyDescriptorSetLayout(g_vk.device, g_vk.ui_dsl, NULL);

    if (g_vk.cmd_pool)       g_vk.vkDestroyCommandPool(g_vk.device, g_vk.cmd_pool, NULL);
    if (g_vk.device)         g_vk.vkDestroyDevice(g_vk.device, NULL);
    if (g_vk.surface)        g_vk.vkDestroySurfaceKHR(g_vk.instance, g_vk.surface, NULL);
    if (g_vk.instance)       g_vk.vkDestroyInstance(g_vk.instance, NULL);
    g_vk.initialized = 0;
}
