#ifndef VF_VK_INTERNAL_H
#define VF_VK_INTERNAL_H

#if !defined(_WIN32)
#  ifndef _GNU_SOURCE
#    define _GNU_SOURCE
#  endif
#endif
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include "vf_vk_backend.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef const char *const *(*PFN_SDL_Vulkan_GetInstanceExtensions)(uint32_t *count);
typedef int (*PFN_SDL_Vulkan_CreateSurface)(void *window, VkInstance instance,
                                            const VkAllocationCallbacks *allocator,
                                            VkSurfaceKHR *surface);

#define VF_VK_FRAMES_IN_FLIGHT   2u
#define VF_VK_MAX_SWAP_IMAGES    8u
#define VF_VK_UI_SSBO_BYTES      (3u * 16384u * 48u)
#define VF_VK_UI_UBO_BYTES       (64u * 16u)

#define VF_VK_MAX_FACES          4194304u
#define VF_VK_MAX_SECTIONS       16384u
#define VF_VK_MAX_CMDS           8192u
#define VF_VK_MAX_DYN            4096u
#define VF_VK_MAX_FLORA          65536u
#define VF_VK_FP_BYTES           (64u * 64u * 8u)
#define VF_VK_MAX_LIGHTS         4096u
#define VF_VK_OCC_BYTES          (262144u * 4u)
#define VF_VK_MACRO_BYTES        (64u * 4u)
#define VF_VK_MAX_TEX_LAYERS     2048u
#define VF_VK_UI_TEX_LAYERS      2048u
#define VF_VK_PENDING_TEX_MAX    256u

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

#define VF_VK_OUTLINE_MAX_BOXES  8u

typedef struct vf_vk_out_push {
    float box_min[4];
    float box_size[4];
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
    PFN_vkCmdClearColorImage         vkCmdClearColorImage;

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
    float    out_box_min[VF_VK_OUTLINE_MAX_BOXES][4];
    float    out_box_size[VF_VK_OUTLINE_MAX_BOXES][4];
    uint32_t out_box_count;

    VkBuffer       ssbo_faces;
    VkDeviceMemory ssbo_faces_mem;
    void          *ssbo_faces_mapped;

    VkBuffer       ssbo_origins;
    VkDeviceMemory ssbo_origins_mem;
    void          *ssbo_origins_mapped;

    VkBuffer       ssbo_tex_meta;
    VkDeviceMemory ssbo_tex_meta_mem;
    void          *ssbo_tex_meta_mapped;
    uint32_t       tex_meta_cpu[VF_VK_MAX_TEX_LAYERS];

    VkBuffer       ssbo_occ[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_occ_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_occ_mapped[VF_VK_FRAMES_IN_FLIGHT];

    VkBuffer       ssbo_macro[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_macro_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_macro_mapped[VF_VK_FRAMES_IN_FLIGHT];

    VkBuffer       ssbo_dyn[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_dyn_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_dyn_mapped[VF_VK_FRAMES_IN_FLIGHT];
    VkBuffer       ssbo_bodies[VF_VK_FRAMES_IN_FLIGHT];
    VkDeviceMemory ssbo_bodies_mem[VF_VK_FRAMES_IN_FLIGHT];
    void          *ssbo_bodies_mapped[VF_VK_FRAMES_IN_FLIGHT];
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


extern vf_vk_state_t g_vk;

/* Internal cross-module helpers (vf_vk_core.c / vf_vk_pipelines.c) */
int  vk_create_buffer(VkDeviceSize size, VkBufferUsageFlags usage,
                      VkMemoryPropertyFlags props, VkBuffer *out_buf,
                      VkDeviceMemory *out_mem, void **out_mapped);
int  vk_create_image_2d_mips(uint32_t w, uint32_t h, uint32_t layers, uint32_t mip_levels,
                             VkFormat fmt, VkImageUsageFlags usage, VkImageAspectFlags aspect,
                             VkImageViewType view_type,
                             VkImage *out_img, VkDeviceMemory *out_mem, VkImageView *out_view);
int  vk_create_image_2d(uint32_t w, uint32_t h, uint32_t layers, VkFormat fmt,
                        VkImageUsageFlags usage, VkImageAspectFlags aspect,
                        VkImageViewType view_type,
                        VkImage *out_img, VkDeviceMemory *out_mem, VkImageView *out_view);
void vk_upload_image_layer(VkImage img, uint32_t w, uint32_t h,
                           uint32_t layer, uint32_t total_layers, const void *rgba);
void vk_upload_image_layer_mips(VkImage img, uint32_t w, uint32_t h,
                                uint32_t layer, uint32_t mip_levels, const void *rgba);
void vk_destroy_swapchain(void);
int  vk_create_swapchain(int fb_w, int fb_h);
void vk_update_deferred_dsets(void);
int  vk_create_ui_resources(void);


void vk_flush_pending_tex(void);
void vk_begin_cmd_and_pass(int fb_w, int fb_h, const float clear_rgb[3], int with_depth);
void vk_end_pass_and_present(void);
void vk_set_3d_viewport(VkCommandBuffer cmd);
void vk_update_world_ubo(const float vp[16], const float cam[3], const float fog[3], float fog_end);
void vk_flush_gbuf_to_swapchain(void);


VkShaderModule vk_make_shader(const uint32_t *code, size_t bytes);
VkPipeline vk_build_pipeline_ex(const uint32_t *vs_code, size_t vs_sz, const uint32_t *fs_code, size_t fs_sz, VkPipelineLayout layout, VkPrimitiveTopology topo, VkCullModeFlags cull_mode, VkBool32 depth_test, VkBool32 depth_write, VkBool32 blend_enable, uint32_t color_cnt, const VkFormat *color_fmts, VkFormat depth_fmt);
VkPipeline vk_build_pipeline(const uint32_t *vs_code, size_t vs_sz, const uint32_t *fs_code, size_t fs_sz, VkPipelineLayout layout, VkPrimitiveTopology topo, VkCullModeFlags cull_mode, VkBool32 depth_test, VkBool32 depth_write, VkBool32 blend_enable, VkFormat depth_fmt);

#endif /* VF_VK_INTERNAL_H */
