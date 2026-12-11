#include "vf_vk_internal.h"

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


