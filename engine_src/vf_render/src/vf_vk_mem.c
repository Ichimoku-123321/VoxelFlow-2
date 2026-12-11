#include "vf_vk_internal.h"
#include <math.h>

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


