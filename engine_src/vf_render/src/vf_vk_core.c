#include "vf_vk_internal.h"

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

vf_vk_state_t g_vk;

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

int vk_create_buffer(VkDeviceSize size, VkBufferUsageFlags usage,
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

int vk_create_image_2d_mips(uint32_t w, uint32_t h, uint32_t layers, uint32_t mip_levels,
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

int vk_create_image_2d(uint32_t w, uint32_t h, uint32_t layers, VkFormat fmt,
                              VkImageUsageFlags usage, VkImageAspectFlags aspect,
                              VkImageViewType view_type,
                              VkImage *out_img, VkDeviceMemory *out_mem, VkImageView *out_view) {
    return vk_create_image_2d_mips(w, h, layers, 1u, fmt, usage, aspect, view_type, out_img, out_mem, out_view);
}

void vk_upload_image_layer(VkImage img, uint32_t w, uint32_t h,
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
void vk_upload_image_layer_mips(VkImage img, uint32_t w, uint32_t h,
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


void vk_destroy_swapchain(void) {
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

int vk_create_swapchain(int fb_w, int fb_h) {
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
    VK_LOAD_DEV(vkCmdClearColorImage);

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
    if (g_vk.ssbo_tex_meta)     g_vk.vkDestroyBuffer(g_vk.device, g_vk.ssbo_tex_meta, NULL);
    if (g_vk.ssbo_tex_meta_mem) g_vk.vkFreeMemory(g_vk.device, g_vk.ssbo_tex_meta_mem, NULL);
    for (uint32_t f = 0; f < VF_VK_FRAMES_IN_FLIGHT; ++f) {
        if (g_vk.ssbo_bodies[f])     g_vk.vkDestroyBuffer(g_vk.device, g_vk.ssbo_bodies[f], NULL);
        if (g_vk.ssbo_bodies_mem[f]) g_vk.vkFreeMemory(g_vk.device, g_vk.ssbo_bodies_mem[f], NULL);
    }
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
