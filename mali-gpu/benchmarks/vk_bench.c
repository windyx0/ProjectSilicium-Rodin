#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>

#include "shaders_spv.h"

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

/* Minimal kbase probe structs matching kbase_kmod.c */
#define KBASE_IOCTL_TYPE 0x80
struct kb_vc { uint16_t major, minor; };
struct kb_sf { uint32_t create_flags; };
#define KB_CSF_VER _IOWR(KBASE_IOCTL_TYPE, 52, struct kb_vc)
#define KB_SET_FLAGS _IOW(KBASE_IOCTL_TYPE, 1, struct kb_sf)

static int open_kbase_user_reg(volatile const uint32_t **out_ptr) {
    int fd = open("/dev/mali0", O_RDWR | O_CLOEXEC);
    if (fd < 0) { printf("USER_REG: open /dev/mali0 failed err=%d\n", errno); return -1; }
    struct kb_vc vc = {1, 21};
    if (ioctl(fd, KB_CSF_VER, &vc) < 0) {
        printf("USER_REG: CSF_VER failed err=%d\n", errno);
        close(fd); return -1;
    }
    struct kb_sf sf = {0};
    if (ioctl(fd, KB_SET_FLAGS, &sf) < 0) {
        printf("USER_REG: SET_FLAGS failed err=%d\n", errno);
        close(fd); return -1;
    }
    void *trk = mmap(NULL, 4096, PROT_NONE, MAP_SHARED, fd, 3ULL << 12);
    if (trk == MAP_FAILED) {
        printf("USER_REG: track mmap failed err=%d\n", errno);
        close(fd); return -1;
    }
    void *ureg = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 47ULL << 12);
    if (ureg == MAP_FAILED) {
        printf("USER_REG: mmap(47<<12) FAILED err=%d (%s)\n", errno, strerror(errno));
        close(fd); return -1;
    }
    printf("USER_REG: mmap(47<<12) OK ptr=%p vc=%u.%u\n", ureg, vc.major, vc.minor);
    *out_ptr = (volatile const uint32_t *)ureg;
    return fd;
}

static void read_sys_sample(const char *tag) {
    FILE *f;
    char buf[512];
    printf("[%s]\n", tag);
    f = fopen("/proc/gpufreqv2/gpufreq_status", "r");
    if (f) {
        int lines = 0;
        while (fgets(buf, sizeof(buf), f) && lines < 12) {
            if (strstr(buf, "GPU   OPP") || strstr(buf, "STACK OPP") ||
                strstr(buf, "GPU   REALOPP") || strstr(buf, "PPM Ceiling") ||
                strstr(buf, "Power State"))
                printf("  %s", buf);
            lines++;
        }
        fclose(f);
    }
    f = fopen("/sys/kernel/ged/hal/gpu_slc_policy", "r");
    if (f) {
        while (fgets(buf, sizeof(buf), f)) printf("  SLC: %s", buf);
        fclose(f);
    }
}

static uint32_t find_mem(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
        if ((bits & (1u << i)) && ((mp->memoryTypes[i].propertyFlags & req) == req)) return i;
    }
    return UINT32_MAX;
}

#define VK_CHK(x) do { VkResult _r = (x); if (_r != VK_SUCCESS) { fprintf(stderr, "VK ERR %d at %s:%d\n", _r, __FILE__, __LINE__); exit(2); } } while(0)

int main(int argc, char **argv) {
    const char *so_path = (argc > 1) ? argv[1] : "/data/data/com.xiaoji.egggame/files/usr/home/components/rutabaga-26.10.30/libvulkan_freedreno.so";
    int req_robust2 = 1;
    int probe_ureg = 0;
    int test_c_iters = 60;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--robust2") && i + 1 < argc) req_robust2 = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--probe-user-reg")) probe_ureg = 1;
        else if (!strcmp(argv[i], "--c-iters") && i + 1 < argc) test_c_iters = atoi(argv[++i]);
    }

    volatile const uint32_t *user_reg = NULL;
    int ureg_fd = -1;
    if (probe_ureg) ureg_fd = open_kbase_user_reg(&user_reg);

    void *lib = dlopen(so_path, RTLD_NOW);
    if (!lib) { fprintf(stderr, "dlopen %s failed: %s\n", so_path, dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    if (!gipa) gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    if (!gipa) { fprintf(stderr, "no vkGetInstanceProcAddr\n"); return 1; }

    PFN_vkCreateInstance vkCreateInstance = (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "vk_bench", .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai };
    VkInstance inst = VK_NULL_HANDLE;
    VK_CHK(vkCreateInstance(&ici, NULL, &inst));

    #define IPROC(fn) PFN_##fn fn = (PFN_##fn)gipa(inst, #fn)
    IPROC(vkDestroyInstance);
    IPROC(vkEnumeratePhysicalDevices);
    IPROC(vkGetPhysicalDeviceProperties2);
    IPROC(vkGetPhysicalDeviceFeatures2);
    IPROC(vkGetPhysicalDeviceMemoryProperties);
    IPROC(vkGetPhysicalDeviceQueueFamilyProperties);
    IPROC(vkEnumerateDeviceExtensionProperties);
    IPROC(vkCreateDevice);
    IPROC(vkGetDeviceProcAddr);

    uint32_t pd_cnt = 8;
    VkPhysicalDevice pds[8];
    VkResult er = vkEnumeratePhysicalDevices(inst, &pd_cnt, pds);
    if (er != VK_SUCCESS && er != VK_INCOMPLETE) { fprintf(stderr, "enum fail %d\n", er); return 1; }
    VkPhysicalDevice pd = pds[0];

    VkPhysicalDeviceProperties2 props2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
    vkGetPhysicalDeviceProperties2(pd, &props2);

    uint32_t ext_cnt = 0;
    vkEnumerateDeviceExtensionProperties(pd, NULL, &ext_cnt, NULL);
    VkExtensionProperties *exts = calloc(ext_cnt ? ext_cnt : 1, sizeof(VkExtensionProperties));
    vkEnumerateDeviceExtensionProperties(pd, NULL, &ext_cnt, exts);
    int has_robust2_ext = 0;
    for (uint32_t i = 0; i < ext_cnt; i++) {
        if (!strcmp(exts[i].extensionName, VK_EXT_ROBUSTNESS_2_EXTENSION_NAME)) has_robust2_ext = 1;
    }
    free(exts);

    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceRobustness2FeaturesEXT r2f = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT, .pNext = &f13 };
    VkPhysicalDeviceFeatures2 feats2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = has_robust2_ext ? (void *)&r2f : (void *)&f13 };
    vkGetPhysicalDeviceFeatures2(pd, &feats2);

    printf("DRIVER=%s DEV=%s api=%u.%u.%u robust1(buf=%u,img=%u) robust2_ext=%d (buf2=%u,img2=%u,null=%u)\n",
           so_path, props2.properties.deviceName,
           VK_VERSION_MAJOR(props2.properties.apiVersion),
           VK_VERSION_MINOR(props2.properties.apiVersion),
           VK_VERSION_PATCH(props2.properties.apiVersion),
           feats2.features.robustBufferAccess, f13.robustImageAccess,
           has_robust2_ext, r2f.robustBufferAccess2, r2f.robustImageAccess2, r2f.nullDescriptor);

    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    printf("MEM_TYPES (%u):", mp.memoryTypeCount);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        printf(" [%u:0x%x]", i, mp.memoryTypes[i].propertyFlags);
    }
    printf("\n");

    uint32_t qf_cnt = 8;
    VkQueueFamilyProperties qfs[8];
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &qf_cnt, qfs);
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qf_cnt; i++) {
        if ((qfs[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) ==
            (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) { qf = i; break; }
    }

    int use_r2 = (has_robust2_ext && req_robust2 && r2f.robustImageAccess2);
    VkPhysicalDeviceRobustness2FeaturesEXT en_r2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT,
        .robustBufferAccess2 = r2f.robustBufferAccess2,
        .robustImageAccess2 = use_r2 ? VK_TRUE : VK_FALSE,
        .nullDescriptor = r2f.nullDescriptor,
    };
    const char *en_exts[] = { VK_EXT_ROBUSTNESS_2_EXTENSION_NAME };
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = has_robust2_ext ? &en_r2 : NULL,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
        .enabledExtensionCount = has_robust2_ext ? 1 : 0,
        .ppEnabledExtensionNames = has_robust2_ext ? en_exts : NULL,
    };
    VkDevice dev = VK_NULL_HANDLE;
    VK_CHK(vkCreateDevice(pd, &dci, NULL, &dev));
    printf("DEVICE_CREATED use_robustImageAccess2=%d\n", use_r2);

    #define DPROC(fn) PFN_##fn fn = (PFN_##fn)vkGetDeviceProcAddr(dev, #fn)
    DPROC(vkDestroyDevice); DPROC(vkGetDeviceQueue); DPROC(vkCreateCommandPool); DPROC(vkDestroyCommandPool);
    DPROC(vkAllocateCommandBuffers); DPROC(vkResetCommandBuffer); DPROC(vkBeginCommandBuffer); DPROC(vkEndCommandBuffer);
    DPROC(vkQueueSubmit); DPROC(vkQueueWaitIdle); DPROC(vkCreateFence); DPROC(vkDestroyFence);
    DPROC(vkWaitForFences); DPROC(vkResetFences);
    DPROC(vkCreateBuffer); DPROC(vkDestroyBuffer); DPROC(vkGetBufferMemoryRequirements);
    DPROC(vkCreateImage); DPROC(vkDestroyImage); DPROC(vkGetImageMemoryRequirements);
    DPROC(vkCreateImageView); DPROC(vkDestroyImageView); DPROC(vkCreateSampler); DPROC(vkDestroySampler);
    DPROC(vkAllocateMemory); DPROC(vkFreeMemory); DPROC(vkBindBufferMemory); DPROC(vkBindImageMemory);
    DPROC(vkMapMemory); DPROC(vkUnmapMemory);
    DPROC(vkCreateShaderModule); DPROC(vkDestroyShaderModule);
    DPROC(vkCreateDescriptorSetLayout); DPROC(vkDestroyDescriptorSetLayout);
    DPROC(vkCreateDescriptorPool); DPROC(vkDestroyDescriptorPool);
    DPROC(vkAllocateDescriptorSets); DPROC(vkUpdateDescriptorSets);
    DPROC(vkCreatePipelineLayout); DPROC(vkDestroyPipelineLayout);
    DPROC(vkCreateComputePipelines); DPROC(vkCreateGraphicsPipelines); DPROC(vkDestroyPipeline);
    DPROC(vkCreateRenderPass); DPROC(vkDestroyRenderPass);
    DPROC(vkCreateFramebuffer); DPROC(vkDestroyFramebuffer);
    DPROC(vkCmdBindPipeline); DPROC(vkCmdBindDescriptorSets); DPROC(vkCmdPushConstants);
    DPROC(vkCmdDispatch); DPROC(vkCmdDraw); DPROC(vkCmdPipelineBarrier);
    DPROC(vkCmdBeginRenderPass); DPROC(vkCmdEndRenderPass); DPROC(vkCmdCopyBufferToImage);

    VkQueue q;
    vkGetDeviceQueue(dev, qf, 0, &q);
    VkCommandPool cp;
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = qf };
    VK_CHK(vkCreateCommandPool(dev, &cpci, NULL, &cp));
    VkCommandBuffer cbs[4];
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 4 };
    VK_CHK(vkAllocateCommandBuffers(dev, &cbai, cbs));
    VkFence fence;
    VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VK_CHK(vkCreateFence(dev, &fci, NULL, &fence));

    const uint32_t W = 1024, H = 1024;
    const VkDeviceSize img_bytes = (VkDeviceSize)W * H * 4;

    VkBuffer stage_buf, out_ssbo;
    VkDeviceMemory stage_mem, out_mem;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = img_bytes, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
    VK_CHK(vkCreateBuffer(dev, &bci, NULL, &stage_buf));
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(dev, stage_buf, &mr);
    uint32_t hm = find_mem(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = hm };
    VK_CHK(vkAllocateMemory(dev, &mai, NULL, &stage_mem));
    VK_CHK(vkBindBufferMemory(dev, stage_buf, stage_mem, 0));
    uint32_t *sptr = NULL;
    VK_CHK(vkMapMemory(dev, stage_mem, 0, img_bytes, 0, (void **)&sptr));
    for (uint32_t i = 0; i < W * H; i++) sptr[i] = 0xff000000u | ((i * 2654435761u) & 0xffffffu);
    vkUnmapMemory(dev, stage_mem);

    bci.size = 262144;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    VK_CHK(vkCreateBuffer(dev, &bci, NULL, &out_ssbo));
    vkGetBufferMemoryRequirements(dev, out_ssbo, &mr);
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = find_mem(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK_CHK(vkAllocateMemory(dev, &mai, NULL, &out_mem));
    VK_CHK(vkBindBufferMemory(dev, out_ssbo, out_mem, 0));
    uint32_t *optr = NULL;
    VK_CHK(vkMapMemory(dev, out_mem, 0, 262144, 0, (void **)&optr));
    memset(optr, 0, 262144);

    VkImage imgs[4];
    VkDeviceMemory imems[4];
    VkImageView ivs[4];
    VkImageUsageFlags usages[4] = {
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
    };
    for (int i = 0; i < 4; i++) {
        VkImageCreateInfo ici2 = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {W, H, 1}, .mipLevels = 1, .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = usages[i],
        };
        VK_CHK(vkCreateImage(dev, &ici2, NULL, &imgs[i]));
        vkGetImageMemoryRequirements(dev, imgs[i], &mr);
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = find_mem(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VK_CHK(vkAllocateMemory(dev, &mai, NULL, &imems[i]));
        VK_CHK(vkBindImageMemory(dev, imgs[i], imems[i], 0));
        VkImageViewCreateInfo ivci = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = imgs[i], .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
        };
        VK_CHK(vkCreateImageView(dev, &ivci, NULL, &ivs[i]));
    }

    VkSampler samp;
    VkSamplerCreateInfo sci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT, .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT, .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
    };
    VK_CHK(vkCreateSampler(dev, &sci, NULL, &samp));

    {
        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        VK_CHK(vkBeginCommandBuffer(cbs[0], &bi));
        VkImageMemoryBarrier bars[3] = {
            { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .image = imgs[0], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1} },
            { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .image = imgs[1], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1} },
            { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL, .image = imgs[2], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1} },
        };
        vkCmdPipelineBarrier(cbs[0], VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 3, bars);
        VkBufferImageCopy bic = { .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1}, .imageExtent = {W,H,1} };
        vkCmdCopyBufferToImage(cbs[0], stage_buf, imgs[0], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
        vkCmdCopyBufferToImage(cbs[0], stage_buf, imgs[1], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
        bars[0].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; bars[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        bars[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; bars[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        bars[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; bars[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        bars[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; bars[1].newLayout = VK_IMAGE_LAYOUT_GENERAL;
        vkCmdPipelineBarrier(cbs[0], VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 2, bars);
        VK_CHK(vkEndCommandBuffer(cbs[0]));
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbs[0] };
        VK_CHK(vkQueueSubmit(q, 1, &si, fence));
        VK_CHK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        VK_CHK(vkResetFences(dev, 1, &fence));
    }

    VkAttachmentDescription att = {
        .format = VK_FORMAT_R8G8B8A8_UNORM, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    VkAttachmentReference cref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sp = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &cref };
    VkRenderPass rp;
    VkRenderPassCreateInfo rpci = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att, .subpassCount = 1, .pSubpasses = &sp };
    VK_CHK(vkCreateRenderPass(dev, &rpci, NULL, &rp));
    VkFramebuffer fb;
    VkFramebufferCreateInfo fbci = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp, .attachmentCount = 1, .pAttachments = &ivs[3], .width = W, .height = H, .layers = 1 };
    VK_CHK(vkCreateFramebuffer(dev, &fbci, NULL, &fb));

    VkShaderModule sm_vs, sm_a_fs, sm_a_cs, sm_b_cs, sm_c_fs;
    VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    smci.codeSize = sizeof(tri_vert_spv); smci.pCode = tri_vert_spv; VK_CHK(vkCreateShaderModule(dev, &smci, NULL, &sm_vs));
    smci.codeSize = sizeof(test_a_frag_spv); smci.pCode = test_a_frag_spv; VK_CHK(vkCreateShaderModule(dev, &smci, NULL, &sm_a_fs));
    smci.codeSize = sizeof(test_a_comp_spv); smci.pCode = test_a_comp_spv; VK_CHK(vkCreateShaderModule(dev, &smci, NULL, &sm_a_cs));
    smci.codeSize = sizeof(test_b_comp_spv); smci.pCode = test_b_comp_spv; VK_CHK(vkCreateShaderModule(dev, &smci, NULL, &sm_b_cs));
    smci.codeSize = sizeof(test_c_frag_spv); smci.pCode = test_c_frag_spv; VK_CHK(vkCreateShaderModule(dev, &smci, NULL, &sm_c_fs));

    VkDescriptorPoolSize dps[] = {
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8 },
        { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 8 },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 8 },
    };
    VkDescriptorPool dp;
    VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 4, .poolSizeCount = 3, .pPoolSizes = dps };
    VK_CHK(vkCreateDescriptorPool(dev, &dpci, NULL, &dp));

    VkDescriptorSetLayoutBinding b_gfx = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayout dsl_gfx;
    VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b_gfx };
    VK_CHK(vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl_gfx));

    VkDescriptorSetLayoutBinding b_a[] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
    };
    VkDescriptorSetLayout dsl_a;
    dslci.bindingCount = 2; dslci.pBindings = b_a;
    VK_CHK(vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl_a));

    VkDescriptorSetLayoutBinding b_b[] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
    };
    VkDescriptorSetLayout dsl_b;
    dslci.bindingCount = 4; dslci.pBindings = b_b;
    VK_CHK(vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl_b));

    VkDescriptorSetLayout dsls[3] = { dsl_gfx, dsl_a, dsl_b };
    VkDescriptorSet dsets[3];
    VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 3, .pSetLayouts = dsls };
    VK_CHK(vkAllocateDescriptorSets(dev, &dsai, dsets));

    VkDescriptorImageInfo di_tex = { .sampler = samp, .imageView = ivs[0], .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo di_rt  = { .sampler = samp, .imageView = ivs[3], .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo di_in  = { .imageView = ivs[1], .imageLayout = VK_IMAGE_LAYOUT_GENERAL };
    VkDescriptorImageInfo di_out = { .imageView = ivs[2], .imageLayout = VK_IMAGE_LAYOUT_GENERAL };
    VkDescriptorBufferInfo dbi   = { .buffer = out_ssbo, .offset = 0, .range = VK_WHOLE_SIZE };

    VkWriteDescriptorSet wds[7] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dsets[0], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &di_tex },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dsets[1], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &di_rt },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dsets[1], .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dsets[2], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &di_tex },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dsets[2], .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .pImageInfo = &di_in },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dsets[2], .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .pImageInfo = &di_out },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dsets[2], .dstBinding = 3, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi },
    };
    vkUpdateDescriptorSets(dev, 7, wds, 0, NULL);

    VkPushConstantRange pcr_gfx = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 };
    VkPushConstantRange pcr_cs  = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 4 };
    VkPipelineLayout pl_gfx, pl_a, pl_b;
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl_gfx, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr_gfx };
    VK_CHK(vkCreatePipelineLayout(dev, &plci, NULL, &pl_gfx));
    plci.pSetLayouts = &dsl_a; plci.pPushConstantRanges = &pcr_cs;
    VK_CHK(vkCreatePipelineLayout(dev, &plci, NULL, &pl_a));
    plci.pSetLayouts = &dsl_b;
    VK_CHK(vkCreatePipelineLayout(dev, &plci, NULL, &pl_b));

    VkPipeline pipe_a_cs, pipe_b_cs, pipe_a_gfx, pipe_c_gfx;
    VkComputePipelineCreateInfo cp_infos[2] = {
        { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm_a_cs, .pName = "main" }, .layout = pl_a },
        { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm_b_cs, .pName = "main" }, .layout = pl_b },
    };
    VkPipeline cpipes[2];
    VK_CHK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 2, cp_infos, NULL, cpipes));
    pipe_a_cs = cpipes[0]; pipe_b_cs = cpipes[1];

    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkViewport vp = { 0, 0, (float)W, (float)H, 0.0f, 1.0f };
    VkRect2D sc = { {0, 0}, {W, H} };
    VkPipelineViewportStateCreateInfo vps = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xf };
    VkPipelineColorBlendStateCreateInfo cb_s = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &cba };
    VkPipelineShaderStageCreateInfo gstages_a[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = sm_vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = sm_a_fs, .pName = "main" },
    };
    VkPipelineShaderStageCreateInfo gstages_c[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = sm_vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = sm_c_fs, .pName = "main" },
    };
    VkGraphicsPipelineCreateInfo gpis[2] = {
        { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = gstages_a, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vps, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb_s, .layout = pl_gfx, .renderPass = rp },
        { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = gstages_c, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vps, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb_s, .layout = pl_gfx, .renderPass = rp },
    };
    VkPipeline gpipes[2];
    VK_CHK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 2, gpis, NULL, gpipes));
    pipe_a_gfx = gpipes[0]; pipe_c_gfx = gpipes[1];

    VkCommandBufferBeginInfo cbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VK_CHK(vkBeginCommandBuffer(cbs[0], &cbi));
    VkRenderPassBeginInfo rpbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb, .renderArea = {{0,0},{W,H}} };
    float seed = 1.0f;
    vkCmdBeginRenderPass(cbs[0], &rpbi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cbs[0], VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_a_gfx);
    vkCmdBindDescriptorSets(cbs[0], VK_PIPELINE_BIND_POINT_GRAPHICS, pl_gfx, 0, 1, &dsets[0], 0, NULL);
    vkCmdPushConstants(cbs[0], pl_gfx, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &seed);
    vkCmdDraw(cbs[0], 3, 1, 0, 0);
    vkCmdEndRenderPass(cbs[0]);
    VK_CHK(vkEndCommandBuffer(cbs[0]));

    VK_CHK(vkBeginCommandBuffer(cbs[1], &cbi));
    vkCmdBindPipeline(cbs[1], VK_PIPELINE_BIND_POINT_COMPUTE, pipe_a_cs);
    vkCmdBindDescriptorSets(cbs[1], VK_PIPELINE_BIND_POINT_COMPUTE, pl_a, 0, 1, &dsets[1], 0, NULL);
    vkCmdPushConstants(cbs[1], pl_a, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &seed);
    vkCmdDispatch(cbs[1], W / 8, H / 8, 1);
    VK_CHK(vkEndCommandBuffer(cbs[1]));

    VK_CHK(vkBeginCommandBuffer(cbs[2], &cbi));
    vkCmdBindPipeline(cbs[2], VK_PIPELINE_BIND_POINT_COMPUTE, pipe_b_cs);
    vkCmdBindDescriptorSets(cbs[2], VK_PIPELINE_BIND_POINT_COMPUTE, pl_b, 0, 1, &dsets[2], 0, NULL);
    vkCmdPushConstants(cbs[2], pl_b, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &seed);
    vkCmdDispatch(cbs[2], W / 8, H / 8, 1);
    VK_CHK(vkEndCommandBuffer(cbs[2]));

    VK_CHK(vkBeginCommandBuffer(cbs[3], &cbi));
    vkCmdBeginRenderPass(cbs[3], &rpbi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cbs[3], VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_c_gfx);
    vkCmdBindDescriptorSets(cbs[3], VK_PIPELINE_BIND_POINT_GRAPHICS, pl_gfx, 0, 1, &dsets[0], 0, NULL);
    vkCmdPushConstants(cbs[3], pl_gfx, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &seed);
    vkCmdDraw(cbs[3], 3, 1, 0, 0);
    vkCmdEndRenderPass(cbs[3]);
    VK_CHK(vkEndCommandBuffer(cbs[3]));

    {
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbs[0] };
        VK_CHK(vkQueueSubmit(q, 1, &si, fence));
        VK_CHK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        VK_CHK(vkResetFences(dev, 1, &fence));
        si.pCommandBuffers = &cbs[1];
        VK_CHK(vkQueueSubmit(q, 1, &si, fence));
        VK_CHK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        VK_CHK(vkResetFences(dev, 1, &fence));
        si.pCommandBuffers = &cbs[2];
        VK_CHK(vkQueueSubmit(q, 1, &si, fence));
        VK_CHK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        VK_CHK(vkResetFences(dev, 1, &fence));
        si.pCommandBuffers = &cbs[3];
        VK_CHK(vkQueueSubmit(q, 1, &si, fence));
        VK_CHK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        VK_CHK(vkResetFences(dev, 1, &fence));
    }

    if (user_reg) {
        printf("USER_REG BEFORE TEST_A: [0]=0x%08x [1]=0x%08x [2]=0x%08x [3]=0x%08x\n",
               user_reg[0], user_reg[1], user_reg[2], user_reg[3]);
    }

    uint64_t t0 = now_ns();
    for (int i = 0; i < 200; i++) {
        VkSubmitInfo si0 = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbs[0] };
        VkSubmitInfo si1 = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbs[1] };
        VK_CHK(vkQueueSubmit(q, 1, &si0, VK_NULL_HANDLE));
        VK_CHK(vkQueueSubmit(q, 1, &si1, fence));
        VK_CHK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        VK_CHK(vkResetFences(dev, 1, &fence));
    }
    uint64_t t1 = now_ns();
    double ms_a = (double)(t1 - t0) / 1e6;
    printf("TEST_A (200x GFX+CS sep submit): total=%.2f ms, per_iter=%.3f ms\n", ms_a, ms_a / 200.0);

    if (user_reg) {
        printf("USER_REG AFTER TEST_A:  [0]=0x%08x [1]=0x%08x [2]=0x%08x [3]=0x%08x\n",
               user_reg[0], user_reg[1], user_reg[2], user_reg[3]);
    }

    memset(optr, 0, 4096);
    t0 = now_ns();
    for (int i = 0; i < 100; i++) {
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbs[2] };
        VK_CHK(vkQueueSubmit(q, 1, &si, (i % 10 == 9) ? fence : VK_NULL_HANDLE));
        if (i % 10 == 9) {
            VK_CHK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
            VK_CHK(vkResetFences(dev, 1, &fence));
        }
    }
    VK_CHK(vkQueueWaitIdle(q));
    t1 = now_ns();
    uint32_t csum = 0;
    for (int i = 0; i < 1024; i++) csum = csum * 131u + optr[i];
    double ms_b = (double)(t1 - t0) / 1e6;
    printf("TEST_B (100x texelFetch+imageLoad/Store, robust2=%d): total=%.2f ms, per_dispatch=%.3f ms, csum=0x%08x\n",
           use_r2, ms_b, ms_b / 100.0, csum);

    t0 = now_ns();
    for (int i = 0; i < test_c_iters; i++) {
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbs[3] };
        VK_CHK(vkQueueSubmit(q, 1, &si, (i % 10 == 9 || i == test_c_iters - 1) ? fence : VK_NULL_HANDLE));
        if (i % 10 == 9 || i == test_c_iters - 1) {
            VK_CHK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
            VK_CHK(vkResetFences(dev, 1, &fence));
            if (i == test_c_iters / 2) read_sys_sample("MID_TEST_C");
        }
    }
    t1 = now_ns();
    double ms_c = (double)(t1 - t0) / 1e6;
    printf("TEST_C (%dx Heavy ALU+Tex Frag): total=%.2f ms, per_frame=%.3f ms (%.1f FPS)\n",
           test_c_iters, ms_c, ms_c / test_c_iters, 1000.0 * test_c_iters / ms_c);

    vkQueueWaitIdle(q);
    if (user_reg) munmap((void *)user_reg, 4096);
    if (ureg_fd >= 0) close(ureg_fd);
    vkDestroyFence(dev, fence, NULL);
    vkDestroyCommandPool(dev, cp, NULL);
    vkDestroyPipeline(dev, pipe_a_cs, NULL); vkDestroyPipeline(dev, pipe_b_cs, NULL);
    vkDestroyPipeline(dev, pipe_a_gfx, NULL); vkDestroyPipeline(dev, pipe_c_gfx, NULL);
    vkDestroyPipelineLayout(dev, pl_gfx, NULL); vkDestroyPipelineLayout(dev, pl_a, NULL); vkDestroyPipelineLayout(dev, pl_b, NULL);
    vkDestroyDescriptorPool(dev, dp, NULL);
    vkDestroyDescriptorSetLayout(dev, dsl_gfx, NULL); vkDestroyDescriptorSetLayout(dev, dsl_a, NULL); vkDestroyDescriptorSetLayout(dev, dsl_b, NULL);
    vkDestroyShaderModule(dev, sm_vs, NULL); vkDestroyShaderModule(dev, sm_a_fs, NULL);
    vkDestroyShaderModule(dev, sm_a_cs, NULL); vkDestroyShaderModule(dev, sm_b_cs, NULL); vkDestroyShaderModule(dev, sm_c_fs, NULL);
    vkDestroyFramebuffer(dev, fb, NULL); vkDestroyRenderPass(dev, rp, NULL);
    vkDestroySampler(dev, samp, NULL);
    for (int i = 0; i < 4; i++) { vkDestroyImageView(dev, ivs[i], NULL); vkDestroyImage(dev, imgs[i], NULL); vkFreeMemory(dev, imems[i], NULL); }
    vkDestroyBuffer(dev, stage_buf, NULL); vkFreeMemory(dev, stage_mem, NULL);
    vkDestroyBuffer(dev, out_ssbo, NULL); vkFreeMemory(dev, out_mem, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    dlclose(lib);
    return 0;
}
