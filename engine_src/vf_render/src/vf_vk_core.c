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
