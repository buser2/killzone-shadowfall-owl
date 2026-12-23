// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: XeSS check outside the game (ninja -C out/gpu xess-probe; owl-tools/research/XESS-DESIGN.md).
//   xess-probe <folder with libxess.dll>
// Loads libxess.dll from that folder (never copied anywhere), prints what XeSS asks of Vulkan
// (instance and device extensions, the device feature chain, the minimum API version), creates a
// headless device with it, checks each quality mode's input range for a 1920x1080 output and
// upscales a flat grey 1280x720 picture a few times. Exit code 0 only when the output came back
// grey: the ABI declarations in xess_abi.h then match the runtime. Draws nothing on screen.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

#include "video_core/renderer_vulkan/xess_loader.h"

namespace {

#define CHECK(call)                                                                                \
    do {                                                                                           \
        const VkResult result_ = (call);                                                           \
        if (result_ != VK_SUCCESS) {                                                               \
            std::printf("FAIL %s = %d (line %d)\n", #call, int(result_), __LINE__);                \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

uint32_t MemoryType(VkPhysicalDevice physical, uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(physical, &props);
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
        if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & want) == want) return i;
    }
    return UINT32_MAX;
}

struct Image {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    VkFormat format{};
    VkImageAspectFlags aspect{};
    uint32_t width{}, height{};
};

bool MakeImage(VkDevice device, VkPhysicalDevice physical, VkFormat format, VkImageAspectFlags aspect,
               VkImageUsageFlags usage, uint32_t w, uint32_t h, Image& out) {
    out = {.format = format, .aspect = aspect, .width = w, .height = h};
    const VkImageCreateInfo info{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                 .imageType = VK_IMAGE_TYPE_2D,
                                 .format = format,
                                 .extent = {w, h, 1},
                                 .mipLevels = 1,
                                 .arrayLayers = 1,
                                 .samples = VK_SAMPLE_COUNT_1_BIT,
                                 .tiling = VK_IMAGE_TILING_OPTIMAL,
                                 .usage = usage,
                                 .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    if (vkCreateImage(device, &info, nullptr, &out.image) != VK_SUCCESS) return false;
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(device, out.image, &req);
    const VkMemoryAllocateInfo alloc{.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                     .allocationSize = req.size,
                                     .memoryTypeIndex = MemoryType(physical, req.memoryTypeBits,
                                                                   VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    if (vkAllocateMemory(device, &alloc, nullptr, &out.memory) != VK_SUCCESS) return false;
    vkBindImageMemory(device, out.image, out.memory, 0);
    const VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                     .image = out.image,
                                     .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                     .format = format,
                                     .subresourceRange = {aspect, 0, 1, 0, 1}};
    return vkCreateImageView(device, &view, nullptr, &out.view) == VK_SUCCESS;
}

void Barrier(VkCommandBuffer cmd, const Image& image, VkImageLayout from, VkImageLayout to) {
    const VkImageMemoryBarrier barrier{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                                       .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                                       .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                                       .oldLayout = from,
                                       .newLayout = to,
                                       .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                       .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                       .image = image.image,
                                       .subresourceRange = {image.aspect, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0,
                         nullptr, 0, nullptr, 1, &barrier);
}

XessAbi::VkImageViewInfo Describe(const Image& image) {
    return {image.view, image.image, {image.aspect, 0, 1, 0, 1}, image.format, image.width, image.height};
}

float HalfToFloat(uint16_t h) {
    const uint32_t sign = (h >> 15) & 1, exp = (h >> 10) & 31, mant = h & 1023;
    if (exp == 0) return (sign ? -1.0f : 1.0f) * std::ldexp(float(mant), -24);
    if (exp == 31) return mant ? NAN : (sign ? -INFINITY : INFINITY);
    return (sign ? -1.0f : 1.0f) * std::ldexp(float(mant | 1024), int(exp) - 25);
}

void Log(const char* message, XessAbi::LoggingLevel level) {
    std::printf("  [xess %d] %s\n", int(level), message);
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: xess-probe <folder with libxess.dll>\n");
        return 2;
    }
    XessLoader::Library xess = XessLoader::Load(argv[1]);
    if (!xess.Ok()) {
        std::printf("XeSS not usable: %s\n", xess.problem.c_str());
        return 1;
    }
    const auto& api = xess.api;
    std::printf("libxess.dll %u.%u.%u from %s\n", xess.version.major, xess.version.minor,
                xess.version.patch, xess.path.c_str());

    uint32_t inst_count = 0, min_api = 0;
    const char* const* inst_names = nullptr;
    if (api.VkGetRequiredInstanceExtensions(&inst_count, &inst_names, &min_api) != XessAbi::Success) {
        std::printf("FAIL xessVKGetRequiredInstanceExtensions\n");
        return 1;
    }
    std::printf("instance: Vulkan %u.%u minimum, %u extension(s)\n", VK_API_VERSION_MAJOR(min_api),
                VK_API_VERSION_MINOR(min_api), inst_count);
    for (uint32_t i = 0; i < inst_count; ++i) std::printf("  %s\n", inst_names[i]);
    const VkApplicationInfo app{.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                .pApplicationName = "xess-probe",
                                .apiVersion = min_api > VK_API_VERSION_1_3 ? min_api : VK_API_VERSION_1_3};
    const VkInstanceCreateInfo inst_info{.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                         .pApplicationInfo = &app,
                                         .enabledExtensionCount = inst_count,
                                         .ppEnabledExtensionNames = inst_names};
    VkInstance instance{};
    CHECK(vkCreateInstance(&inst_info, nullptr, &instance));
    uint32_t gpu_count = 1;
    VkPhysicalDevice physical{};
    vkEnumeratePhysicalDevices(instance, &gpu_count, &physical);
    if (!gpu_count) {
        std::printf("FAIL no GPU\n");
        return 1;
    }
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physical, &props);
    std::printf("GPU: %s (vendor 0x%04x)\n", props.deviceName, props.vendorID);

    uint32_t dev_count = 0;
    const char* const* dev_names = nullptr;
    if (api.VkGetRequiredDeviceExtensions(instance, physical, &dev_count, &dev_names) != XessAbi::Success) {
        std::printf("FAIL xessVKGetRequiredDeviceExtensions\n");
        return 1;
    }
    std::printf("device: %u extension(s)\n", dev_count);
    for (uint32_t i = 0; i < dev_count; ++i) std::printf("  %s\n", dev_names[i]);
    void* features = nullptr;
    const XessAbi::Result feature_result = api.VkGetRequiredDeviceFeatures(instance, physical, &features);
    std::printf("device features: %s\n", XessLoader::ResultName(feature_result));
    for (auto* s = static_cast<const VkBaseInStructure*>(features); s; s = s->pNext) {
        // Feature structs are VkBool32 arrays after sType and pNext; print the ones set.
        std::printf("  sType %d:", int(s->sType));
        const auto* bools = reinterpret_cast<const VkBool32*>(reinterpret_cast<const char*>(s) +
                                                              sizeof(VkBaseInStructure));
        const int max = s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 ? 55 : 16;
        for (int i = 0; i < max; ++i) {
            if (bools[i] == VK_TRUE) std::printf(" [%d]", i);
        }
        std::printf("\n");
    }

    uint32_t family_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &family_count, nullptr);
    std::vector<VkQueueFamilyProperties> families(family_count);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &family_count, families.data());
    uint32_t family = 0;
    while (family < family_count && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
    const float priority = 1.0f;
    const VkDeviceQueueCreateInfo queue_info{.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                             .queueFamilyIndex = family,
                                             .queueCount = 1,
                                             .pQueuePriorities = &priority};
    const VkDeviceCreateInfo dev_info{.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                                      .pNext = features,
                                      .queueCreateInfoCount = 1,
                                      .pQueueCreateInfos = &queue_info,
                                      .enabledExtensionCount = dev_count,
                                      .ppEnabledExtensionNames = dev_names};
    VkDevice device{};
    CHECK(vkCreateDevice(physical, &dev_info, nullptr, &device));
    VkQueue queue{};
    vkGetDeviceQueue(device, family, 0, &queue);

    XessAbi::Context context{};
    XessAbi::Result r = api.VkCreateContext(instance, physical, device, &context);
    std::printf("xessVKCreateContext: %s\n", XessLoader::ResultName(r));
    if (r != XessAbi::Success) return 1;
    api.SetLoggingCallback(context, XessAbi::LogWarning, Log);
    std::printf("optimal driver: %s\n", XessLoader::ResultName(api.IsOptimalDriver(context)));

    const XessAbi::Size2D output{1920, 1080};
    XessAbi::Quality order[7];
    XessLoader::QualitiesByDistance(1.0f, order);
    for (const auto quality : order) {
        XessAbi::Size2D optimal{}, low{}, high{};
        r = api.GetOptimalInputResolution(context, &output, quality, &optimal, &low, &high);
        std::printf("quality %d (%.1fx): %s optimal %ux%u range %ux%u..%ux%u\n", int(quality),
                    XessLoader::QualityRatio(quality), XessLoader::ResultName(r), optimal.x, optimal.y,
                    low.x, low.y, high.x, high.y);
    }

    const uint32_t w = 1280, h = 720;
    const XessAbi::Quality quality = XessLoader::QualityForScale(float(output.y) / float(h));
    const XessAbi::VkInitParams init{.outputResolution = output,
                                     .qualitySetting = quality,
                                     .initFlags = XessAbi::InitEnableAutoexposure};
    r = api.VkInit(context, &init);
    std::printf("xessVKInit quality %d: %s\n", int(quality), XessLoader::ResultName(r));
    if (r != XessAbi::Success) return 1;

    Image color, depth, motion, out;
    const VkImageUsageFlags in_usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!MakeImage(device, physical, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_ASPECT_COLOR_BIT, in_usage, w, h, color) ||
        !MakeImage(device, physical, VK_FORMAT_D32_SFLOAT, VK_IMAGE_ASPECT_DEPTH_BIT, in_usage, w, h, depth) ||
        !MakeImage(device, physical, VK_FORMAT_R16G16_SFLOAT, VK_IMAGE_ASPECT_COLOR_BIT, in_usage, w, h, motion) ||
        !MakeImage(device, physical, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_ASPECT_COLOR_BIT,
                   VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                   output.x, output.y, out)) {
        std::printf("FAIL image creation\n");
        return 1;
    }
    VkBuffer readback{};
    VkDeviceMemory readback_memory{};
    const VkDeviceSize readback_size = VkDeviceSize(output.x) * output.y * 8;
    const VkBufferCreateInfo buf_info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                      .size = readback_size,
                                      .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    CHECK(vkCreateBuffer(device, &buf_info, nullptr, &readback));
    VkMemoryRequirements buf_req{};
    vkGetBufferMemoryRequirements(device, readback, &buf_req);
    const VkMemoryAllocateInfo buf_alloc{
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = buf_req.size,
        .memoryTypeIndex = MemoryType(physical, buf_req.memoryTypeBits,
                                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    CHECK(vkAllocateMemory(device, &buf_alloc, nullptr, &readback_memory));
    vkBindBufferMemory(device, readback, readback_memory, 0);

    const VkCommandPoolCreateInfo pool_info{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                            .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                            .queueFamilyIndex = family};
    VkCommandPool pool{};
    CHECK(vkCreateCommandPool(device, &pool_info, nullptr, &pool));
    const VkCommandBufferAllocateInfo cmd_info{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                               .commandPool = pool,
                                               .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                               .commandBufferCount = 1};
    VkCommandBuffer cmd{};
    CHECK(vkAllocateCommandBuffers(device, &cmd_info, &cmd));

    const float grey = 0.5f;
    const float jitters[4][2] = {{0.25f, -0.25f}, {-0.25f, 0.25f}, {0.125f, 0.375f}, {-0.375f, -0.125f}};
    for (int frame = 0; frame < 4; ++frame) {
        const VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                             .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        CHECK(vkBeginCommandBuffer(cmd, &begin));
        for (Image* image : {&color, &depth, &motion}) {
            Barrier(cmd, *image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        }
        const VkClearColorValue grey_value{.float32 = {grey, grey, grey, 1.0f}};
        const VkClearColorValue zero{};
        const VkClearDepthStencilValue depth_value{0.5f, 0};
        const VkImageSubresourceRange color_range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        const VkImageSubresourceRange depth_range{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cmd, color.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &grey_value, 1, &color_range);
        vkCmdClearColorImage(cmd, motion.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &color_range);
        vkCmdClearDepthStencilImage(cmd, depth.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &depth_value, 1,
                                    &depth_range);
        for (Image* image : {&color, &depth, &motion}) {
            Barrier(cmd, *image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        Barrier(cmd, out, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        XessAbi::VkExecuteParams exec{};
        exec.colorTexture = Describe(color);
        exec.velocityTexture = Describe(motion);
        exec.depthTexture = Describe(depth);
        exec.outputTexture = Describe(out);
        exec.jitterOffsetX = jitters[frame][0];
        exec.jitterOffsetY = jitters[frame][1];
        exec.exposureScale = 1.0f;
        exec.resetHistory = frame == 0;
        exec.inputWidth = w;
        exec.inputHeight = h;
        r = api.VkExecute(context, cmd, &exec);
        if (r != XessAbi::Success) {
            std::printf("FAIL xessVKExecute frame %d: %s\n", frame, XessLoader::ResultName(r));
            return 1;
        }
        Barrier(cmd, out, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        const VkBufferImageCopy copy{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                     .imageExtent = {output.x, output.y, 1}};
        vkCmdCopyImageToBuffer(cmd, out.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1, &copy);
        CHECK(vkEndCommandBuffer(cmd));
        const VkSubmitInfo submit{.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1,
                                  .pCommandBuffers = &cmd};
        CHECK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        CHECK(vkQueueWaitIdle(queue));
    }
    void* mapped = nullptr;
    CHECK(vkMapMemory(device, readback_memory, 0, readback_size, 0, &mapped));
    const auto* pixels = static_cast<const uint16_t*>(mapped);
    int bad = 0;
    float sample = 0.0f;
    for (uint32_t y = 0; y < output.y; y += 97) {
        for (uint32_t x = 0; x < output.x; x += 89) {
            const uint16_t* p = pixels + (std::size_t(y) * output.x + x) * 4;
            for (int c = 0; c < 3; ++c) {
                const float v = HalfToFloat(p[c]);
                sample = v;
                if (!(std::fabs(v - grey) < 0.05f)) ++bad;
            }
        }
    }
    vkUnmapMemory(device, readback_memory);
    std::printf("output: %d channel(s) off grey of the samples, last %.4f\n", bad, sample);
    api.DestroyContext(context);
    vkDeviceWaitIdle(device);
    XessLoader::Unload(xess);
    std::printf(bad ? "FAIL output is not the input grey\n" : "OK XeSS upscaled 1280x720 -> 1920x1080\n");
    return bad ? 1 : 0;
}
