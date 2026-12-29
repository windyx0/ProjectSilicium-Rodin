#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define VK_USE_PLATFORM_WIN32_KHR
#define VK_NO_PROTOTYPES
#include "vulkan/vulkan.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spv_compute.h"
#include "spv_tri_vert.h"
#include "spv_tri_frag.h"

#define CHECK_VK(call, msg) do { \
    VkResult _r = (call); \
    if (_r != VK_SUCCESS) { \
        printf("FAIL: %s (VkResult=%d)\n", msg, (int)_r); \
        return 1; \
    } \
} while (0)

#define LOAD_INST(name) PFN_##name name = (PFN_##name)vkGetInstanceProcAddr(inst, #name); if (!name) { printf("FAIL: missing inst fn %s\n", #name); return 1; }
#define LOAD_DEV(name)  PFN_##name name = (PFN_##name)vkGetDeviceProcAddr(dev, #name);  if (!name) { printf("FAIL: missing dev fn %s\n", #name); return 1; }

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t typeBits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
        if ((typeBits & (1u << i)) && ((mp->memoryTypes[i].propertyFlags & req) == req))
            return i;
    }
    return UINT32_MAX;
}

static double now_ms(void) {
    static LARGE_INTEGER freq = {0};
    LARGE_INTEGER t;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("=== PanVK x64 Hardware Test Suite ===\n");

    HMODULE vkmod = LoadLibraryA(".\\vulkan-1.dll");
    if (!vkmod) vkmod = LoadLibraryA("C:\\ProgramData\\MT6899GPU\\x64\\vulkan-1.dll");
    if (!vkmod) {
        printf("FAIL: LoadLibrary vulkan-1.dll err=%lu\n", GetLastError());
        return 1;
    }
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr =
        (PFN_vkGetInstanceProcAddr)GetProcAddress(vkmod, "vkGetInstanceProcAddr");
    PFN_vkCreateInstance vkCreateInstance =
        (PFN_vkCreateInstance)vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance");
    if (!vkCreateInstance) {
        printf("FAIL: vkCreateInstance missing\n");
        return 1;
    }

    const char *inst_exts[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
    };
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "vktest_x64",
        .applicationVersion = 1,
        .apiVersion = VK_API_VERSION_1_3,
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
        .enabledExtensionCount = 2,
        .ppEnabledExtensionNames = inst_exts,
    };
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(vkCreateInstance(&ici, NULL, &inst), "vkCreateInstance");

    LOAD_INST(vkDestroyInstance);
    LOAD_INST(vkEnumeratePhysicalDevices);
    LOAD_INST(vkGetPhysicalDeviceProperties2);
    LOAD_INST(vkGetPhysicalDeviceQueueFamilyProperties);
    LOAD_INST(vkGetPhysicalDeviceMemoryProperties);
    LOAD_INST(vkCreateDevice);
    LOAD_INST(vkGetDeviceProcAddr);
    LOAD_INST(vkCreateWin32SurfaceKHR);
    LOAD_INST(vkDestroySurfaceKHR);
    LOAD_INST(vkGetPhysicalDeviceSurfaceSupportKHR);
    LOAD_INST(vkGetPhysicalDeviceSurfaceCapabilitiesKHR);
    LOAD_INST(vkGetPhysicalDeviceSurfaceFormatsKHR);

    /* TEST 1: Enumerate Physical Devices */
    uint32_t pdev_count = 0;
    CHECK_VK(vkEnumeratePhysicalDevices(inst, &pdev_count, NULL), "EnumeratePhysicalDevices count");
    printf("TEST1: pdev_count=%u\n", pdev_count);
    if (pdev_count == 0) {
        printf("FAIL: 0 Vulkan physical devices\n");
        return 1;
    }
    VkPhysicalDevice pdevs[8];
    if (pdev_count > 8) pdev_count = 8;
    CHECK_VK(vkEnumeratePhysicalDevices(inst, &pdev_count, pdevs), "EnumeratePhysicalDevices list");
    VkPhysicalDevice pdev = pdevs[0];

    VkPhysicalDeviceDriverProperties drv_props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 props2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv_props };
    vkGetPhysicalDeviceProperties2(pdev, &props2);
    const VkPhysicalDeviceProperties *p = &props2.properties;
    printf("TEST1: deviceName=\"%s\" api=%u.%u.%u vendor=0x%04X dev=0x%04X type=%d driver=\"%s\" info=\"%s\"\n",
           p->deviceName,
           VK_API_VERSION_MAJOR(p->apiVersion),
           VK_API_VERSION_MINOR(p->apiVersion),
           VK_API_VERSION_PATCH(p->apiVersion),
           p->vendorID, p->deviceID, (int)p->deviceType,
           drv_props.driverName, drv_props.driverInfo);

    uint32_t qf_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(pdev, &qf_count, NULL);
    VkQueueFamilyProperties qfs[16];
    if (qf_count > 16) qf_count = 16;
    vkGetPhysicalDeviceQueueFamilyProperties(pdev, &qf_count, qfs);
    uint32_t gfx_qf = UINT32_MAX;
    for (uint32_t i = 0; i < qf_count; i++) {
        printf("  QF[%u]: flags=0x%X count=%u\n", i, qfs[i].queueFlags, qfs[i].queueCount);
        if ((qfs[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT) && gfx_qf == UINT32_MAX)
            gfx_qf = i;
    }
    if (gfx_qf == UINT32_MAX) { printf("FAIL: no gfx+compute queue family\n"); return 1; }

    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(pdev, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        printf("  MEM[%u]: heap=%u flags=0x%X\n", i, mp.memoryTypes[i].heapIndex, mp.memoryTypes[i].propertyFlags);
    }

    const char *dev_exts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    float qprio = 1.0f;
    VkDeviceQueueCreateInfo qci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = gfx_qf,
        .queueCount = 1,
        .pQueuePriorities = &qprio,
    };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
        .enabledExtensionCount = 1,
        .ppEnabledExtensionNames = dev_exts,
    };
    VkDevice dev = VK_NULL_HANDLE;
    CHECK_VK(vkCreateDevice(pdev, &dci, NULL, &dev), "vkCreateDevice");

    LOAD_DEV(vkDestroyDevice);
    LOAD_DEV(vkGetDeviceQueue);
    LOAD_DEV(vkDeviceWaitIdle);
    LOAD_DEV(vkCreateBuffer);
    LOAD_DEV(vkDestroyBuffer);
    LOAD_DEV(vkGetBufferMemoryRequirements);
    LOAD_DEV(vkAllocateMemory);
    LOAD_DEV(vkFreeMemory);
    LOAD_DEV(vkBindBufferMemory);
    LOAD_DEV(vkMapMemory);
    LOAD_DEV(vkUnmapMemory);
    LOAD_DEV(vkFlushMappedMemoryRanges);
    LOAD_DEV(vkInvalidateMappedMemoryRanges);
    LOAD_DEV(vkCreateImage);
    LOAD_DEV(vkDestroyImage);
    LOAD_DEV(vkGetImageMemoryRequirements);
    LOAD_DEV(vkBindImageMemory);
    LOAD_DEV(vkCreateImageView);
    LOAD_DEV(vkDestroyImageView);
    LOAD_DEV(vkCreateRenderPass);
    LOAD_DEV(vkDestroyRenderPass);
    LOAD_DEV(vkCreateFramebuffer);
    LOAD_DEV(vkDestroyFramebuffer);
    LOAD_DEV(vkCreateShaderModule);
    LOAD_DEV(vkDestroyShaderModule);
    LOAD_DEV(vkCreateDescriptorSetLayout);
    LOAD_DEV(vkDestroyDescriptorSetLayout);
    LOAD_DEV(vkCreatePipelineLayout);
    LOAD_DEV(vkDestroyPipelineLayout);
    LOAD_DEV(vkCreateComputePipelines);
    LOAD_DEV(vkCreateGraphicsPipelines);
    LOAD_DEV(vkDestroyPipeline);
    LOAD_DEV(vkCreateDescriptorPool);
    LOAD_DEV(vkDestroyDescriptorPool);
    LOAD_DEV(vkAllocateDescriptorSets);
    LOAD_DEV(vkUpdateDescriptorSets);
    LOAD_DEV(vkCreateCommandPool);
    LOAD_DEV(vkDestroyCommandPool);
    LOAD_DEV(vkAllocateCommandBuffers);
    LOAD_DEV(vkResetCommandBuffer);
    LOAD_DEV(vkBeginCommandBuffer);
    LOAD_DEV(vkEndCommandBuffer);
    LOAD_DEV(vkCmdBindPipeline);
    LOAD_DEV(vkCmdBindDescriptorSets);
    LOAD_DEV(vkCmdDispatch);
    LOAD_DEV(vkCmdPipelineBarrier);
    LOAD_DEV(vkCmdBeginRenderPass);
    LOAD_DEV(vkCmdEndRenderPass);
    LOAD_DEV(vkCmdDraw);
    LOAD_DEV(vkCmdCopyBuffer);
    LOAD_DEV(vkCmdCopyImageToBuffer);
    LOAD_DEV(vkQueueSubmit);
    LOAD_DEV(vkCreateFence);
    LOAD_DEV(vkDestroyFence);
    LOAD_DEV(vkWaitForFences);
    LOAD_DEV(vkResetFences);
    LOAD_DEV(vkCreateSemaphore);
    LOAD_DEV(vkDestroySemaphore);
    LOAD_DEV(vkCreateSwapchainKHR);
    LOAD_DEV(vkDestroySwapchainKHR);
    LOAD_DEV(vkGetSwapchainImagesKHR);
    LOAD_DEV(vkAcquireNextImageKHR);
    LOAD_DEV(vkQueuePresentKHR);

    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(dev, gfx_qf, 0, &queue);

    VkCommandPoolCreateInfo cpci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = gfx_qf,
    };
    VkCommandPool cpool = VK_NULL_HANDLE;
    CHECK_VK(vkCreateCommandPool(dev, &cpci, NULL, &cpool), "vkCreateCommandPool");

    VkCommandBufferAllocateInfo cbai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = cpool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    VkCommandBuffer cb = VK_NULL_HANDLE;
    CHECK_VK(vkAllocateCommandBuffers(dev, &cbai, &cb), "vkAllocateCommandBuffers");

    VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence = VK_NULL_HANDLE;
    CHECK_VK(vkCreateFence(dev, &fci, NULL, &fence), "vkCreateFence");

    VkMemoryPropertyFlags host_req = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

    /* TEST 2: Compute Shader (65536 elements: dst[i] = src[i] * 3u + 0x1337u) */
    const uint32_t N = 65536;
    const VkDeviceSize buf_sz = (VkDeviceSize)N * sizeof(uint32_t);
    VkBufferCreateInfo bci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = buf_sz,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VkBuffer src_buf, dst_buf;
    CHECK_VK(vkCreateBuffer(dev, &bci, NULL, &src_buf), "create src_buf");
    CHECK_VK(vkCreateBuffer(dev, &bci, NULL, &dst_buf), "create dst_buf");

    VkMemoryRequirements src_mr, dst_mr;
    vkGetBufferMemoryRequirements(dev, src_buf, &src_mr);
    vkGetBufferMemoryRequirements(dev, dst_buf, &dst_mr);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    mai.allocationSize = src_mr.size;
    mai.memoryTypeIndex = find_mem_type(&mp, src_mr.memoryTypeBits, host_req);
    if (mai.memoryTypeIndex == UINT32_MAX) { printf("FAIL: no host coherent mem\n"); return 1; }
    VkDeviceMemory src_mem, dst_mem;
    CHECK_VK(vkAllocateMemory(dev, &mai, NULL, &src_mem), "alloc src_mem");
    mai.allocationSize = dst_mr.size;
    mai.memoryTypeIndex = find_mem_type(&mp, dst_mr.memoryTypeBits, host_req);
    CHECK_VK(vkAllocateMemory(dev, &mai, NULL, &dst_mem), "alloc dst_mem");
    CHECK_VK(vkBindBufferMemory(dev, src_buf, src_mem, 0), "bind src_buf");
    CHECK_VK(vkBindBufferMemory(dev, dst_buf, dst_mem, 0), "bind dst_buf");

    uint32_t *src_ptr = NULL, *dst_ptr = NULL;
    CHECK_VK(vkMapMemory(dev, src_mem, 0, buf_sz, 0, (void **)&src_ptr), "map src");
    CHECK_VK(vkMapMemory(dev, dst_mem, 0, buf_sz, 0, (void **)&dst_ptr), "map dst");
    for (uint32_t i = 0; i < N; i++) {
        src_ptr[i] = i * 7u + 11u;
        dst_ptr[i] = 0xDEADBEEFu;
    }

    VkDescriptorSetLayoutBinding dslb[2] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
    };
    VkDescriptorSetLayoutCreateInfo dslci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2,
        .pBindings = dslb,
    };
    VkDescriptorSetLayout cdsl;
    CHECK_VK(vkCreateDescriptorSetLayout(dev, &dslci, NULL, &cdsl), "create cdsl");
    VkPipelineLayoutCreateInfo plci = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1,
        .pSetLayouts = &cdsl,
    };
    VkPipelineLayout cpl;
    CHECK_VK(vkCreatePipelineLayout(dev, &plci, NULL, &cpl), "create cpl");

    VkShaderModuleCreateInfo smci = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = sizeof(spv_compute_words),
        .pCode = spv_compute_words,
    };
    VkShaderModule csm;
    CHECK_VK(vkCreateShaderModule(dev, &smci, NULL, &csm), "create csm");
    VkComputePipelineCreateInfo cpplci = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_COMPUTE_BIT,
            .module = csm,
            .pName = "main",
        },
        .layout = cpl,
    };
    VkPipeline cpipe;
    CHECK_VK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpplci, NULL, &cpipe), "create compute pipeline");

    VkDescriptorPoolSize dps = { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 2 };
    VkDescriptorPoolCreateInfo dpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1,
        .poolSizeCount = 1,
        .pPoolSizes = &dps,
    };
    VkDescriptorPool dpool;
    CHECK_VK(vkCreateDescriptorPool(dev, &dpci, NULL, &dpool), "create dpool");
    VkDescriptorSetAllocateInfo dsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = dpool,
        .descriptorSetCount = 1,
        .pSetLayouts = &cdsl,
    };
    VkDescriptorSet dset;
    CHECK_VK(vkAllocateDescriptorSets(dev, &dsai, &dset), "alloc dset");
    VkDescriptorBufferInfo dbis[2] = {
        { .buffer = src_buf, .offset = 0, .range = buf_sz },
        { .buffer = dst_buf, .offset = 0, .range = buf_sz },
    };
    VkWriteDescriptorSet wds[2] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbis[0] },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbis[1] },
    };
    vkUpdateDescriptorSets(dev, 2, wds, 0, NULL);

    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CHECK_VK(vkBeginCommandBuffer(cb, &cbbi), "begin compute cb");
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, cpipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, cpl, 0, 1, &dset, 0, NULL);
    vkCmdDispatch(cb, N / 64, 1, 1);
    VkMemoryBarrier mbar = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
    };
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mbar, 0, NULL, 0, NULL);
    CHECK_VK(vkEndCommandBuffer(cb), "end compute cb");

    double t0 = now_ms();
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    CHECK_VK(vkQueueSubmit(queue, 1, &si, fence), "submit compute");
    CHECK_VK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ULL), "wait compute fence");
    double t1 = now_ms();

    uint32_t mismatches = 0;
    for (uint32_t i = 0; i < N; i++) {
        uint32_t exp = src_ptr[i] * 3u + 0x1337u;
        if (dst_ptr[i] != exp) {
            if (mismatches < 5)
                printf("  MISMATCH[%u]: got=0x%08X exp=0x%08X\n", i, dst_ptr[i], exp);
            mismatches++;
        }
    }
    printf("TEST2(COMPUTE): elements=%u mismatches=%u time=%.3fms\n", N, mismatches, t1 - t0);
    if (mismatches != 0) return 1;

    vkUnmapMemory(dev, src_mem);
    vkUnmapMemory(dev, dst_mem);
    vkDestroyPipeline(dev, cpipe, NULL);
    vkDestroyShaderModule(dev, csm, NULL);
    vkDestroyDescriptorPool(dev, dpool, NULL);
    vkDestroyPipelineLayout(dev, cpl, NULL);
    vkDestroyDescriptorSetLayout(dev, cdsl, NULL);
    vkDestroyBuffer(dev, src_buf, NULL);
    vkDestroyBuffer(dev, dst_buf, NULL);
    vkFreeMemory(dev, src_mem, NULL);
    vkFreeMemory(dev, dst_mem, NULL);

    /* TEST 3A: Offscreen Graphics Triangle (blue clear, red triangle) */
    const uint32_t W = 256, H = 256;
    VkImageCreateInfo imci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { W, H, 1 },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkImage img;
    CHECK_VK(vkCreateImage(dev, &imci, NULL, &img), "create offscreen image");
    VkMemoryRequirements imr;
    vkGetImageMemoryRequirements(dev, img, &imr);
    mai.allocationSize = imr.size;
    mai.memoryTypeIndex = find_mem_type(&mp, imr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mai.memoryTypeIndex == UINT32_MAX) mai.memoryTypeIndex = find_mem_type(&mp, imr.memoryTypeBits, 0);
    VkDeviceMemory img_mem;
    CHECK_VK(vkAllocateMemory(dev, &mai, NULL, &img_mem), "alloc img_mem");
    CHECK_VK(vkBindImageMemory(dev, img, img_mem, 0), "bind img_mem");

    VkImageViewCreateInfo ivci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = img,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    VkImageView iv;
    CHECK_VK(vkCreateImageView(dev, &ivci, NULL, &iv), "create iv");

    VkAttachmentDescription att = {
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
    };
    VkAttachmentReference cref = { .attachment = 0, .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subp = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1,
        .pColorAttachments = &cref,
    };
    VkRenderPassCreateInfo rpci = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &att,
        .subpassCount = 1,
        .pSubpasses = &subp,
    };
    VkRenderPass rp;
    CHECK_VK(vkCreateRenderPass(dev, &rpci, NULL, &rp), "create rp");
    VkFramebufferCreateInfo fbci = {
        .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass = rp,
        .attachmentCount = 1,
        .pAttachments = &iv,
        .width = W, .height = H, .layers = 1,
    };
    VkFramebuffer fb;
    CHECK_VK(vkCreateFramebuffer(dev, &fbci, NULL, &fb), "create fb");

    VkShaderModule vsm, fsm;
    smci.codeSize = sizeof(spv_tri_vert_words);
    smci.pCode = spv_tri_vert_words;
    CHECK_VK(vkCreateShaderModule(dev, &smci, NULL, &vsm), "create vsm");
    smci.codeSize = sizeof(spv_tri_frag_words);
    smci.pCode = spv_tri_frag_words;
    CHECK_VK(vkCreateShaderModule(dev, &smci, NULL, &fsm), "create fsm");

    VkPipelineLayoutCreateInfo gplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPipelineLayout gpl;
    CHECK_VK(vkCreatePipelineLayout(dev, &gplci, NULL, &gpl), "create gpl");

    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vsm, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fsm, .pName = "main" },
    };
    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkViewport vp = { 0, 0, (float)W, (float)H, 0.0f, 1.0f };
    VkRect2D sc = { {0, 0}, {W, H} };
    VkPipelineViewportStateCreateInfo vps = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .frontFace = VK_FRONT_FACE_CLOCKWISE, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xF };
    VkPipelineColorBlendStateCreateInfo cbs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &cba };
    VkGraphicsPipelineCreateInfo gpci = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2,
        .pStages = stages,
        .pVertexInputState = &vi,
        .pInputAssemblyState = &ia,
        .pViewportState = &vps,
        .pRasterizationState = &rs,
        .pMultisampleState = &ms,
        .pColorBlendState = &cbs,
        .layout = gpl,
        .renderPass = rp,
        .subpass = 0,
    };
    VkPipeline gpipe;
    CHECK_VK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &gpipe), "create gfx pipeline");

    VkDeviceSize rb_sz = (VkDeviceSize)W * H * 4;
    VkBufferCreateInfo rbbci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = rb_sz,
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VkBuffer rb_buf;
    CHECK_VK(vkCreateBuffer(dev, &rbbci, NULL, &rb_buf), "create rb_buf");
    VkMemoryRequirements rbmr;
    vkGetBufferMemoryRequirements(dev, rb_buf, &rbmr);
    mai.allocationSize = rbmr.size;
    mai.memoryTypeIndex = find_mem_type(&mp, rbmr.memoryTypeBits, host_req);
    VkDeviceMemory rb_mem;
    CHECK_VK(vkAllocateMemory(dev, &mai, NULL, &rb_mem), "alloc rb_mem");
    CHECK_VK(vkBindBufferMemory(dev, rb_buf, rb_mem, 0), "bind rb_buf");
    {
        uint8_t *rb_init = NULL;
        CHECK_VK(vkMapMemory(dev, rb_mem, 0, rb_sz, 0, (void **)&rb_init), "map rb init");
        memset(rb_init, 0xAA, (size_t)rb_sz);
        vkUnmapMemory(dev, rb_mem);
    }

    CHECK_VK(vkResetFences(dev, 1, &fence), "reset fence");
    CHECK_VK(vkResetCommandBuffer(cb, 0), "reset cb");
    CHECK_VK(vkBeginCommandBuffer(cb, &cbbi), "begin gfx cb");
    VkClearValue clear = { .color = { .float32 = { 0.0f, 0.0f, 1.0f, 1.0f } } };
    VkRenderPassBeginInfo rpbi = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = rp,
        .framebuffer = fb,
        .renderArea = { {0, 0}, {W, H} },
        .clearValueCount = 1,
        .pClearValues = &clear,
    };
    vkCmdBeginRenderPass(cb, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, gpipe);
    vkCmdDraw(cb, 3, 1, 0, 0);
    vkCmdEndRenderPass(cb);
    VkImageMemoryBarrier imb = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = img,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &imb);
    VkBufferImageCopy bic = {
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageExtent = { W, H, 1 },
    };
    vkCmdCopyImageToBuffer(cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb_buf, 1, &bic);
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
                         &(VkMemoryBarrier){ .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT },
                         0, NULL, 0, NULL);
    CHECK_VK(vkEndCommandBuffer(cb), "end gfx cb");

    t0 = now_ms();
    CHECK_VK(vkQueueSubmit(queue, 1, &si, fence), "submit gfx");
    CHECK_VK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ULL), "wait gfx fence");
    t1 = now_ms();

    uint8_t *px = NULL;
    CHECK_VK(vkMapMemory(dev, rb_mem, 0, rb_sz, 0, (void **)&px), "map rb");
    const uint8_t *center = px + (128 * W + 128) * 4;
    const uint8_t *corner = px + (5 * W + 5) * 4;
    printf("TEST3A(OFFSCREEN_TRI): center=(%u,%u,%u,%u) corner=(%u,%u,%u,%u) time=%.3fms\n",
           center[0], center[1], center[2], center[3],
           corner[0], corner[1], corner[2], corner[3], t1 - t0);
    int tri_ok = (center[0] > 240 && center[1] < 15 && center[2] < 15 &&
                  corner[0] < 15 && corner[1] < 15 && corner[2] > 240);
    vkUnmapMemory(dev, rb_mem);
    if (!tri_ok) { printf("FAIL: triangle pixel check failed\n"); return 1; }

    vkDestroyPipeline(dev, gpipe, NULL);
    vkDestroyPipelineLayout(dev, gpl, NULL);
    vkDestroyShaderModule(dev, vsm, NULL);
    vkDestroyShaderModule(dev, fsm, NULL);
    vkDestroyFramebuffer(dev, fb, NULL);
    vkDestroyRenderPass(dev, rp, NULL);
    vkDestroyImageView(dev, iv, NULL);
    vkDestroyImage(dev, img, NULL);
    vkFreeMemory(dev, img_mem, NULL);
    vkDestroyBuffer(dev, rb_buf, NULL);
    vkFreeMemory(dev, rb_mem, NULL);

    /* TEST 3B: Win32 Surface + Swapchain + Present */
    WNDCLASSA wc = { 0 };
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "PanVKTestWnd";
    RegisterClassA(&wc);
    HWND hwnd = CreateWindowExA(0, "PanVKTestWnd", "PanVK G720 Test",
                                WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                50, 50, 280, 280, NULL, NULL, wc.hInstance, NULL);
    if (!hwnd) { printf("FAIL: CreateWindowExA err=%lu\n", GetLastError()); return 1; }

    VkWin32SurfaceCreateInfoKHR sci = {
        .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
        .hinstance = wc.hInstance,
        .hwnd = hwnd,
    };
    VkSurfaceKHR surf = VK_NULL_HANDLE;
    CHECK_VK(vkCreateWin32SurfaceKHR(inst, &sci, NULL, &surf), "vkCreateWin32SurfaceKHR");
    VkBool32 supported = VK_FALSE;
    CHECK_VK(vkGetPhysicalDeviceSurfaceSupportKHR(pdev, gfx_qf, surf, &supported), "SurfaceSupport");
    printf("TEST3B(WSI): surface_supported=%u\n", supported);
    if (!supported) { printf("FAIL: surface not supported\n"); return 1; }

    VkSurfaceCapabilitiesKHR caps;
    CHECK_VK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(pdev, surf, &caps), "SurfaceCaps");
    uint32_t fmt_count = 0;
    CHECK_VK(vkGetPhysicalDeviceSurfaceFormatsKHR(pdev, surf, &fmt_count, NULL), "SurfaceFormats count");
    VkSurfaceFormatKHR fmts[32];
    if (fmt_count > 32) fmt_count = 32;
    CHECK_VK(vkGetPhysicalDeviceSurfaceFormatsKHR(pdev, surf, &fmt_count, fmts), "SurfaceFormats list");
    VkSurfaceFormatKHR chosen = fmts[0];
    VkExtent2D ext = caps.currentExtent;
    if (ext.width == UINT32_MAX) { ext.width = 256; ext.height = 256; }
    uint32_t img_count = caps.minImageCount < 2 ? 2 : caps.minImageCount;
    if (caps.maxImageCount > 0 && img_count > caps.maxImageCount) img_count = caps.maxImageCount;

    VkSwapchainCreateInfoKHR swci = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surf,
        .minImageCount = img_count,
        .imageFormat = chosen.format,
        .imageColorSpace = chosen.colorSpace,
        .imageExtent = ext,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
        .clipped = VK_TRUE,
    };
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    CHECK_VK(vkCreateSwapchainKHR(dev, &swci, NULL, &swapchain), "vkCreateSwapchainKHR");
    uint32_t sw_count = 0;
    CHECK_VK(vkGetSwapchainImagesKHR(dev, swapchain, &sw_count, NULL), "GetSwapchainImages count");
    VkImage sw_imgs[8];
    if (sw_count > 8) sw_count = 8;
    CHECK_VK(vkGetSwapchainImagesKHR(dev, swapchain, &sw_count, sw_imgs), "GetSwapchainImages list");

    VkSemaphoreCreateInfo semci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkSemaphore img_avail, render_done;
    CHECK_VK(vkCreateSemaphore(dev, &semci, NULL, &img_avail), "create img_avail");
    CHECK_VK(vkCreateSemaphore(dev, &semci, NULL, &render_done), "create render_done");

    uint32_t idx = 0;
    CHECK_VK(vkAcquireNextImageKHR(dev, swapchain, 5000000000ULL, img_avail, VK_NULL_HANDLE, &idx), "AcquireNextImage");

    VkAttachmentDescription watt = {
        .format = chosen.format,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
    };
    VkRenderPass wrp;
    rpci.pAttachments = &watt;
    CHECK_VK(vkCreateRenderPass(dev, &rpci, NULL, &wrp), "create wrp");
    VkImageViewCreateInfo wivci = ivci;
    wivci.image = sw_imgs[idx];
    wivci.format = chosen.format;
    VkImageView wiv;
    CHECK_VK(vkCreateImageView(dev, &wivci, NULL, &wiv), "create wiv");
    VkFramebufferCreateInfo wfbci = {
        .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass = wrp,
        .attachmentCount = 1,
        .pAttachments = &wiv,
        .width = ext.width, .height = ext.height, .layers = 1,
    };
    VkFramebuffer wfb;
    CHECK_VK(vkCreateFramebuffer(dev, &wfbci, NULL, &wfb), "create wfb");

    CHECK_VK(vkResetFences(dev, 1, &fence), "reset wfence");
    CHECK_VK(vkResetCommandBuffer(cb, 0), "reset wcb");
    CHECK_VK(vkBeginCommandBuffer(cb, &cbbi), "begin wcb");
    VkClearValue wclear = { .color = { .float32 = { 0.0f, 1.0f, 0.0f, 1.0f } } };
    VkRenderPassBeginInfo wrpbi = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = wrp,
        .framebuffer = wfb,
        .renderArea = { {0, 0}, ext },
        .clearValueCount = 1,
        .pClearValues = &wclear,
    };
    vkCmdBeginRenderPass(cb, &wrpbi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdEndRenderPass(cb);
    CHECK_VK(vkEndCommandBuffer(cb), "end wcb");

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo wsi = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &img_avail,
        .pWaitDstStageMask = &wait_stage,
        .commandBufferCount = 1,
        .pCommandBuffers = &cb,
        .signalSemaphoreCount = 1,
        .pSignalSemaphores = &render_done,
    };
    CHECK_VK(vkQueueSubmit(queue, 1, &wsi, fence), "submit wsi");
    VkPresentInfoKHR pi = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &render_done,
        .swapchainCount = 1,
        .pSwapchains = &swapchain,
        .pImageIndices = &idx,
    };
    CHECK_VK(vkQueuePresentKHR(queue, &pi), "vkQueuePresentKHR");
    CHECK_VK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ULL), "wait wsi fence");
    CHECK_VK(vkDeviceWaitIdle(dev), "vkDeviceWaitIdle");
    printf("TEST3B(WSI): fmt=%d extent=%ux%u sw_images=%u PRESENT=VK_SUCCESS\n",
           (int)chosen.format, ext.width, ext.height, sw_count);

    /* TEST 3C: HOST_CACHED (WB_MMAP) + BO_SYNC Throughput & Coherency */
    {
        const VkDeviceSize sz = 16ULL * 1024ULL * 1024ULL;
        const uint32_t count = (uint32_t)(sz / sizeof(uint32_t));
        VkBufferCreateInfo bci = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = sz,
            .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        };
        VkBuffer src_cached = VK_NULL_HANDLE, dst_cached = VK_NULL_HANDLE, dst_wc = VK_NULL_HANDLE;
        VkDeviceMemory mem_src = VK_NULL_HANDLE, mem_dst = VK_NULL_HANDLE, mem_wc = VK_NULL_HANDLE;
        CHECK_VK(vkCreateBuffer(dev, &bci, NULL, &src_cached), "3C create src_cached");
        CHECK_VK(vkCreateBuffer(dev, &bci, NULL, &dst_cached), "3C create dst_cached");
        CHECK_VK(vkCreateBuffer(dev, &bci, NULL, &dst_wc), "3C create dst_wc");

        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, src_cached, &mr);
        uint32_t cached_mt = find_mem_type(&mp, mr.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        if (cached_mt == UINT32_MAX) {
            printf("FAIL: TEST3C no HOST_VISIBLE|HOST_CACHED memory type found\n");
            return 1;
        }
        uint32_t wc_mt = UINT32_MAX;
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
            VkMemoryPropertyFlags f = mp.memoryTypes[i].propertyFlags;
            if ((mr.memoryTypeBits & (1u << i)) &&
                (f & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
                    (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) &&
                !(f & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) {
                wc_mt = i;
                break;
            }
        }
        if (wc_mt == UINT32_MAX) {
            wc_mt = find_mem_type(&mp, mr.memoryTypeBits,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        }
        if (wc_mt == UINT32_MAX) {
            printf("FAIL: TEST3C no HOST_VISIBLE|HOST_COHERENT memory type found\n");
            return 1;
        }
        printf("TEST3C(HOST_CACHED): cached_mt=%u (flags=0x%X) wc_mt=%u (flags=0x%X)\n",
               cached_mt, mp.memoryTypes[cached_mt].propertyFlags,
               wc_mt, mp.memoryTypes[wc_mt].propertyFlags);

        VkMemoryAllocateInfo mai_c = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize = mr.size,
            .memoryTypeIndex = cached_mt,
        };
        VkMemoryAllocateInfo mai_w = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize = mr.size,
            .memoryTypeIndex = wc_mt,
        };
        CHECK_VK(vkAllocateMemory(dev, &mai_c, NULL, &mem_src), "3C alloc src_cached");
        CHECK_VK(vkAllocateMemory(dev, &mai_c, NULL, &mem_dst), "3C alloc dst_cached");
        CHECK_VK(vkAllocateMemory(dev, &mai_w, NULL, &mem_wc), "3C alloc dst_wc");
        CHECK_VK(vkBindBufferMemory(dev, src_cached, mem_src, 0), "3C bind src_cached");
        CHECK_VK(vkBindBufferMemory(dev, dst_cached, mem_dst, 0), "3C bind dst_cached");
        CHECK_VK(vkBindBufferMemory(dev, dst_wc, mem_wc, 0), "3C bind dst_wc");

        uint32_t *p_src = NULL, *p_dst = NULL, *p_wc = NULL;
        CHECK_VK(vkMapMemory(dev, mem_src, 0, sz, 0, (void **)&p_src), "3C map src_cached");
        CHECK_VK(vkMapMemory(dev, mem_dst, 0, sz, 0, (void **)&p_dst), "3C map dst_cached");
        CHECK_VK(vkMapMemory(dev, mem_wc, 0, sz, 0, (void **)&p_wc), "3C map dst_wc");

        for (uint32_t i = 0; i < count; i++)
            p_src[i] = i * 2654435761u + 0x12345678u;

        VkMappedMemoryRange flush_r = {
            .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory = mem_src,
            .offset = 0,
            .size = VK_WHOLE_SIZE,
        };
        CHECK_VK(vkFlushMappedMemoryRanges(dev, 1, &flush_r), "3C flush src_cached");

        CHECK_VK(vkResetFences(dev, 1, &fence), "3C reset fence");
        CHECK_VK(vkResetCommandBuffer(cb, 0), "3C reset cb");
        CHECK_VK(vkBeginCommandBuffer(cb, &cbbi), "3C begin cb");
        VkBufferCopy reg = { 0, 0, sz };
        vkCmdCopyBuffer(cb, src_cached, dst_cached, 1, &reg);
        vkCmdCopyBuffer(cb, src_cached, dst_wc, 1, &reg);
        VkMemoryBarrier mb = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
        };
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                             0, 1, &mb, 0, NULL, 0, NULL);
        CHECK_VK(vkEndCommandBuffer(cb), "3C end cb");

        VkSubmitInfo csi = {
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount = 1,
            .pCommandBuffers = &cb,
        };
        CHECK_VK(vkQueueSubmit(queue, 1, &csi, fence), "3C submit");
        CHECK_VK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ULL), "3C wait fence");

        VkMappedMemoryRange inv_r = {
            .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory = mem_dst,
            .offset = 0,
            .size = VK_WHOLE_SIZE,
        };
        CHECK_VK(vkInvalidateMappedMemoryRanges(dev, 1, &inv_r), "3C invalidate dst_cached");

        uint32_t mm_wc = 0, mm_cached = 0;
        volatile uint32_t sink = 0;
        uint32_t acc = 0;
        double tw0 = now_ms();
        for (uint32_t i = 0; i < count; i++) {
            uint32_t v = p_wc[i];
            acc ^= v;
            if (v != (i * 2654435761u + 0x12345678u)) mm_wc++;
        }
        double tw1 = now_ms();
        sink = acc;

        acc = 0;
        double tc0 = now_ms();
        for (uint32_t i = 0; i < count; i++) {
            uint32_t v = p_dst[i];
            acc ^= v;
            if (v != (i * 2654435761u + 0x12345678u)) mm_cached++;
        }
        double tc1 = now_ms();
        sink ^= acc;
        (void)sink;

        double wc_ms = tw1 - tw0;
        double cached_ms = tc1 - tc0;
        double wc_mbs = wc_ms > 0.001 ? 16.0 / (wc_ms / 1000.0) : 0.0;
        double cached_mbs = cached_ms > 0.001 ? 16.0 / (cached_ms / 1000.0) : 0.0;
        double speedup = cached_ms > 0.001 ? wc_ms / cached_ms : 0.0;
        printf("TEST3C(HOST_CACHED): mismatches=wc:%u,cached:%u wc_read=%.2fms (%.0f MB/s) cached_read=%.2fms (%.0f MB/s) speedup=%.2fx\n",
               mm_wc, mm_cached, wc_ms, wc_mbs, cached_ms, cached_mbs, speedup);

        vkUnmapMemory(dev, mem_src);
        vkUnmapMemory(dev, mem_dst);
        vkUnmapMemory(dev, mem_wc);
        vkDestroyBuffer(dev, src_cached, NULL);
        vkDestroyBuffer(dev, dst_cached, NULL);
        vkDestroyBuffer(dev, dst_wc, NULL);
        vkFreeMemory(dev, mem_src, NULL);
        vkFreeMemory(dev, mem_dst, NULL);
        vkFreeMemory(dev, mem_wc, NULL);

        if (mm_wc != 0 || mm_cached != 0) {
            printf("FAIL: TEST3C data mismatch (wc=%u cached=%u)\n", mm_wc, mm_cached);
            return 1;
        }
    }

    /* TEST 4: Clean Teardown */
    vkDestroyFramebuffer(dev, wfb, NULL);
    vkDestroyImageView(dev, wiv, NULL);
    vkDestroyRenderPass(dev, wrp, NULL);
    vkDestroySemaphore(dev, render_done, NULL);
    vkDestroySemaphore(dev, img_avail, NULL);
    vkDestroySwapchainKHR(dev, swapchain, NULL);
    vkDestroySurfaceKHR(inst, surf, NULL);
    DestroyWindow(hwnd);
    vkDestroyFence(dev, fence, NULL);
    vkDestroyCommandPool(dev, cpool, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    FreeLibrary(vkmod);

    printf("TEST4(TEARDOWN): CLEAN_EXIT\n");
    printf("ALL_TESTS_PASSED\n");
    return 0;
}
