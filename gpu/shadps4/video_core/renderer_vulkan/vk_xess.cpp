// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: Intel XeSS Super Resolution through Intel's libxess.dll, loaded at run time (vk_xess.h).

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <optional>
#include <string_view>

#include "video_core/renderer_vulkan/vk_xess.h"
#include "video_core/renderer_vulkan/xess_loader.h"

namespace Vulkan {

namespace {

std::string& LoadProblemText() {
    static std::string text;
    return text;
}

void Log(const char* message, XessAbi::LoggingLevel level) {
    std::printf("XeSS: %s%s\n", level >= XessAbi::LogError ? "error: " : "", message);
}

/// "x,y" from an environment variable, or the default.
std::array<float, 2> EnvPair(const char* name, std::array<float, 2> fallback) {
    const char* text = std::getenv(name);
    float x = 0.0f, y = 0.0f;
    if (text && std::sscanf(text, "%f,%f", &x, &y) == 2) {
        return {x, y};
    }
    return fallback;
}

bool HasStencil(vk::Format format) {
    return format == vk::Format::eD32SfloatS8Uint || format == vk::Format::eD24UnormS8Uint ||
           format == vk::Format::eD16UnormS8Uint || format == vk::Format::eS8Uint;
}

/// Size of the Vulkan feature structures XeSS may ask for, for a field-by-field check (their
/// members after sType/pNext are all VkBool32). 0: not one OWL knows.
std::size_t FeatureStructSize(VkStructureType type) {
    switch (type) {
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2: return sizeof(VkPhysicalDeviceFeatures2);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES: return sizeof(VkPhysicalDeviceVulkan11Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES: return sizeof(VkPhysicalDeviceVulkan12Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES: return sizeof(VkPhysicalDeviceVulkan13Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES:
        return sizeof(VkPhysicalDeviceShaderFloat16Int8Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES: return sizeof(VkPhysicalDevice16BitStorageFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES: return sizeof(VkPhysicalDevice8BitStorageFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES:
        return sizeof(VkPhysicalDeviceShaderIntegerDotProductFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES:
        return sizeof(VkPhysicalDeviceSubgroupSizeControlFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT:
        return sizeof(VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT);
    default: return 0;
    }
}

const VkBool32* Bools(const void* structure) {
    return reinterpret_cast<const VkBool32*>(static_cast<const char*>(structure) + sizeof(VkBaseInStructure));
}

std::size_t BoolCount(VkStructureType type) {
    return (FeatureStructSize(type) - sizeof(VkBaseInStructure)) / sizeof(VkBool32);
}

const VkBaseInStructure* Find(const void* chain, VkStructureType type) {
    for (auto* s = static_cast<const VkBaseInStructure*>(chain); s; s = s->pNext) {
        if (s->sType == type) return s;
    }
    return nullptr;
}

/// Where a promoted feature lives in the VulkanXY structures OWL's device chain uses: the core
/// structure and the index of the VkBool32 in it, for the extension struct's bool `index`.
/// Returns false when there is no such mapping.
bool CoreAlias(VkStructureType type, std::size_t index, VkStructureType& core, std::size_t& core_index) {
    // Field orders from the Vulkan specification (VkPhysicalDeviceVulkan11/12/13Features).
    switch (type) {
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES:
        // storageBuffer16BitAccess, uniformAndStorageBuffer16BitAccess, storagePushConstant16,
        // storageInputOutput16: the first four of Vulkan 1.1.
        core = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
        core_index = index;
        return index < 4;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES:
        // storageBuffer8BitAccess.. at 1..3 of Vulkan 1.2 (after samplerMirrorClampToEdge,
        // drawIndirectCount).
        core = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        core_index = 2 + index;
        return index < 3;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES:
        // shaderFloat16, shaderInt8 at 7, 8 of Vulkan 1.2.
        core = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        core_index = 7 + index;
        return index < 2;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES:
        // subgroupSizeControl, computeFullSubgroups at 7, 8 of Vulkan 1.3.
        core = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        core_index = 7 + index;
        return index < 2;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES:
        // shaderIntegerDotProduct at 13 of Vulkan 1.3.
        core = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        core_index = 13;
        return index == 0;
    default: return false;
    }
}

} // namespace

struct Xess::Impl {
    XessLoader::Library library;
    XessAbi::Context context{};
    std::vector<std::string> instance_extensions, device_extensions;
    /// Feature structures appended to the device chain; live until the device exists (std::list:
    /// the chain points into them).
    std::list<std::vector<char>> appended_features;
    std::string problem;
    bool eligible{true}, instance_ready{}, device_ready{}, initialized{}, available{};
    struct Key {
        u32 output_width, output_height;
        XessAbi::Quality quality;
        u32 flags;
        bool operator==(const Key&) const = default;
    };
    std::optional<Key> key;
    /// The render size the current key was chosen for (any size inside its range may follow).
    u32 key_render_width{}, key_render_height{};

    void Disable(std::string_view reason) {
        eligible = available = false;
        problem = reason;
        std::printf("XeSS: unavailable (%.*s); using FSR 3.1\n", int(reason.size()), reason.data());
    }
};

const std::string& Xess::LoadProblem() {
    return LoadProblemText();
}

Xess* Xess::Get() {
    static Xess* const xess = []() -> Xess* {
        const std::string folder = XessLoader::ConfiguredFolder();
        if (folder.empty()) {
            return nullptr; // not asked for: nothing below runs, nothing changes
        }
        XessLoader::Library library = XessLoader::Load(folder);
        if (!library.Ok()) {
            LoadProblemText() = library.problem;
            std::printf("XeSS: %s (%s); using FSR 3.1\n", library.problem.c_str(), library.path.c_str());
            return nullptr;
        }
        std::printf("XeSS: libxess.dll %u.%u.%u from %s\n", library.version.major, library.version.minor,
                    library.version.patch, folder.c_str());
        auto* created = new Xess;
        created->impl->library = std::move(library);
        std::atexit([] {
            if (Xess* live = Get()) {
                live->Shutdown();
            }
        });
        return created;
    }();
    return xess;
}

Xess::Xess() : impl{std::make_unique<Impl>()} {}

Xess::~Xess() {
    Shutdown();
}

void Xess::AppendInstanceExtensions(std::vector<const char*>& enabled, u32 api_version) {
    if (!impl->eligible) {
        return;
    }
    u32 count = 0, min_api = 0;
    const char* const* names = nullptr;
    if (impl->library.api.VkGetRequiredInstanceExtensions(&count, &names, &min_api) != XessAbi::Success) {
        return impl->Disable("the Vulkan instance extension query failed");
    }
    if (min_api > api_version) {
        char text[96];
        std::snprintf(text, sizeof(text), "it needs Vulkan %u.%u, the driver has %u.%u",
                      VK_API_VERSION_MAJOR(min_api), VK_API_VERSION_MINOR(min_api),
                      VK_API_VERSION_MAJOR(api_version), VK_API_VERSION_MINOR(api_version));
        return impl->Disable(text);
    }
    const auto [result, available] = vk::enumerateInstanceExtensionProperties();
    if (result != vk::Result::eSuccess) {
        return impl->Disable("the Vulkan instance extensions could not be listed");
    }
    impl->instance_extensions.clear();
    for (u32 i = 0; i < count; ++i) {
        const std::string_view name{names[i]};
        if (std::ranges::none_of(available, [&](const auto& e) { return name == e.extensionName.data(); })) {
            return impl->Disable("the Vulkan instance extension " + std::string{name} + " is missing");
        }
        impl->instance_extensions.emplace_back(name);
    }
    for (const auto& name : impl->instance_extensions) {
        if (std::ranges::none_of(enabled, [&](const char* current) { return name == current; })) {
            enabled.push_back(name.c_str());
        }
    }
    impl->instance_ready = true;
}

void Xess::AppendDeviceExtensions(vk::Instance instance, vk::PhysicalDevice physical,
                                  std::vector<const char*>& enabled) {
    if (!impl->eligible || !impl->instance_ready) {
        return;
    }
    u32 count = 0;
    const char* const* names = nullptr;
    if (impl->library.api.VkGetRequiredDeviceExtensions(static_cast<VkInstance>(instance),
                                                        static_cast<VkPhysicalDevice>(physical), &count,
                                                        &names) != XessAbi::Success) {
        return impl->Disable("this GPU or driver does not support XeSS");
    }
    const auto [result, available] = physical.enumerateDeviceExtensionProperties();
    if (result != vk::Result::eSuccess) {
        return impl->Disable("the Vulkan device extensions could not be listed");
    }
    impl->device_extensions.clear();
    for (u32 i = 0; i < count; ++i) {
        const std::string_view name{names[i]};
        if (std::ranges::none_of(available, [&](const auto& e) { return name == e.extensionName.data(); })) {
            return impl->Disable("the Vulkan device extension " + std::string{name} + " is missing");
        }
        impl->device_extensions.emplace_back(name);
    }
    for (const auto& name : impl->device_extensions) {
        if (std::ranges::none_of(enabled, [&](const char* current) { return name == current; })) {
            enabled.push_back(name.c_str());
        }
    }
    impl->device_ready = true;
}

void Xess::AppendDeviceFeatures(vk::PhysicalDevice physical, vk::Instance instance,
                                vk::DeviceCreateInfo& info) {
    if (!impl->eligible || !impl->device_ready) {
        return;
    }
    // The device's extension list has a fixed size (vk_instance.cpp): check ours made it in.
    for (const auto& name : impl->device_extensions) {
        const auto* begin = info.ppEnabledExtensionNames;
        if (std::none_of(begin, begin + info.enabledExtensionCount,
                         [&](const char* e) { return name == e; })) {
            impl->device_ready = false;
            return impl->Disable("the device extension list is full (" + name + " left out)");
        }
    }
    void* required = nullptr;
    if (impl->library.api.VkGetRequiredDeviceFeatures(static_cast<VkInstance>(instance),
                                                      static_cast<VkPhysicalDevice>(physical),
                                                      &required) != XessAbi::Success) {
        impl->device_ready = false;
        return impl->Disable("the Vulkan device feature query failed");
    }
    // What the GPU supports, per structure type XeSS names.
    const auto supported = [&](VkStructureType type, std::vector<char>& storage) -> const VkBool32* {
        storage.assign(FeatureStructSize(type), 0);
        auto* probe = reinterpret_cast<VkBaseOutStructure*>(storage.data());
        probe->sType = type;
        if (type == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2) {
            VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceFeatures2(
                static_cast<VkPhysicalDevice>(physical), reinterpret_cast<VkPhysicalDeviceFeatures2*>(probe));
        } else {
            VkPhysicalDeviceFeatures2 features2{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                                                .pNext = probe};
            VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceFeatures2(static_cast<VkPhysicalDevice>(physical),
                                                                       &features2);
        }
        return Bools(probe);
    };
    // XeSS sessions only (the default launch never gets here): a feature XeSS needs that OWL's
    // device leaves off is switched on when the GPU has it; a structure OWL does not chain at all
    // is appended at the end of the chain. A feature the GPU lacks turns XeSS off.
    impl->appended_features.clear();
    VkBaseOutStructure* last = reinterpret_cast<VkBaseOutStructure*>(&info);
    while (last->pNext) last = last->pNext;
    for (auto* s = static_cast<const VkBaseInStructure*>(required); s; s = s->pNext) {
        const std::size_t size = FeatureStructSize(s->sType);
        if (size == 0) {
            impl->device_ready = false;
            return impl->Disable("it asks for Vulkan device features OWL does not know (structure " +
                                 std::to_string(int(s->sType)) + ")");
        }
        std::vector<char> storage;
        const VkBool32* have = supported(s->sType, storage);
        const VkBool32* want = Bools(s);
        auto* same = const_cast<VkBaseInStructure*>(Find(info.pNext, s->sType));
        std::vector<char>* appended = nullptr;
        for (std::size_t i = 0; i < BoolCount(s->sType); ++i) {
            if (want[i] != VK_TRUE) continue;
            if (have[i] != VK_TRUE) {
                impl->device_ready = false;
                return impl->Disable("this GPU lacks a Vulkan feature XeSS needs (structure " +
                                     std::to_string(int(s->sType)) + ", field " + std::to_string(i) + ")");
            }
            VkBool32* target = nullptr;
            VkStructureType core{};
            std::size_t core_index = 0;
            if (same) {
                target = const_cast<VkBool32*>(Bools(same)) + i;
            } else if (CoreAlias(s->sType, i, core, core_index) && Find(info.pNext, core)) {
                target = const_cast<VkBool32*>(Bools(Find(info.pNext, core))) + core_index;
            } else {
                if (!appended) {
                    impl->appended_features.emplace_back(size, 0);
                    appended = &impl->appended_features.back();
                    auto* added = reinterpret_cast<VkBaseOutStructure*>(appended->data());
                    added->sType = s->sType;
                    last->pNext = added;
                    last = added;
                }
                target = const_cast<VkBool32*>(Bools(appended->data())) + i;
            }
            if (*target != VK_TRUE) {
                std::printf("XeSS: turning on device feature %d/%zu\n", int(s->sType), i);
                *target = VK_TRUE;
            }
        }
    }
}

void Xess::Initialize(vk::Instance instance, vk::PhysicalDevice physical, vk::Device device) {
    if (!impl->eligible || !impl->device_ready || impl->initialized) {
        return;
    }
    impl->initialized = true;
    const auto& api = impl->library.api;
    const XessAbi::Result result =
        api.VkCreateContext(static_cast<VkInstance>(instance), static_cast<VkPhysicalDevice>(physical),
                            static_cast<VkDevice>(device), &impl->context);
    if (result != XessAbi::Success || !impl->context) {
        impl->context = nullptr;
        return impl->Disable(std::string{"this GPU or driver cannot run XeSS ("} +
                             XessLoader::ResultName(result) + ")");
    }
    api.SetLoggingCallback(impl->context, XessAbi::LogWarning, Log);
    if (api.IsOptimalDriver(impl->context) == XessAbi::WarningOldDriver) {
        std::printf("XeSS: the GPU driver is older than Intel recommends\n");
    }
    // OWL's motion vectors and jitter are in render pixels, as FSR and DLSS take them. Testers can
    // flip a convention without a rebuild: GOW3_XESS_MV_SCALE=-1,-1, GOW3_XESS_JITTER_SCALE=-1,-1.
    const auto mv = EnvPair("GOW3_XESS_MV_SCALE", {1.0f, 1.0f});
    const auto jitter = EnvPair("GOW3_XESS_JITTER_SCALE", {1.0f, 1.0f});
    api.SetVelocityScale(impl->context, mv[0], mv[1]);
    api.SetJitterScale(impl->context, jitter[0], jitter[1]);
    impl->available = true;
    std::printf("XeSS: ready (motion scale %.2f,%.2f, jitter scale %.2f,%.2f)\n", mv[0], mv[1], jitter[0],
                jitter[1]);
}

void Xess::Shutdown() {
    if (impl->context && impl->library.api.DestroyContext) {
        impl->library.api.DestroyContext(impl->context);
    }
    impl->context = nullptr;
    impl->key.reset();
    impl->available = false;
}

bool Xess::Available() const {
    return impl->available;
}

std::string Xess::Problem() const {
    return impl->problem;
}

bool Xess::NeedsInit(const Frame& frame) const {
    if (!impl->key) return true;
    const u32 flags = frame.hdr ? XessAbi::InitEnableAutoexposure : XessAbi::InitLdrInputColor;
    return impl->key->output_width != frame.output.width || impl->key->output_height != frame.output.height ||
           impl->key->flags != flags || frame.render_width != impl->key_render_width ||
           frame.render_height != impl->key_render_height;
}

bool Xess::Evaluate(vk::CommandBuffer command, const Frame& frame) {
    if (!impl->available || !impl->context) {
        return false;
    }
    const auto& api = impl->library.api;
    if (NeedsInit(frame)) {
        // The mode whose input range holds this render size, nearest the actual scale first.
        const XessAbi::Size2D output{frame.output.width, frame.output.height};
        const float scale = float(frame.output.height) / float(std::max(frame.render_height, 1u));
        XessAbi::Quality order[7];
        XessLoader::QualitiesByDistance(scale, order);
        std::optional<XessAbi::Quality> chosen;
        for (const auto quality : order) {
            XessAbi::Size2D optimal{}, low{}, high{};
            if (api.GetOptimalInputResolution(impl->context, &output, quality, &optimal, &low, &high) !=
                XessAbi::Success) {
                continue;
            }
            if (frame.render_width >= low.x && frame.render_width <= high.x && frame.render_height >= low.y &&
                frame.render_height <= high.y) {
                chosen = quality;
                break;
            }
        }
        if (!chosen) {
            std::printf("XeSS: no quality mode takes %ux%u -> %ux%u\n", frame.render_width, frame.render_height,
                        output.x, output.y);
            return false;
        }
        const u32 flags = frame.hdr ? XessAbi::InitEnableAutoexposure : XessAbi::InitLdrInputColor;
        const XessAbi::VkInitParams init{.outputResolution = output,
                                         .qualitySetting = *chosen,
                                         .initFlags = flags,
                                         .creationNodeMask = 0,
                                         .visibleNodeMask = 0,
                                         .tempBufferHeap = VK_NULL_HANDLE,
                                         .bufferHeapOffset = 0,
                                         .tempTextureHeap = VK_NULL_HANDLE,
                                         .textureHeapOffset = 0,
                                         .pipelineCache = VK_NULL_HANDLE};
        const XessAbi::Result result = api.VkInit(impl->context, &init);
        if (result != XessAbi::Success) {
            impl->key.reset();
            std::printf("XeSS: init %ux%u -> %ux%u failed (%s)\n", frame.render_width, frame.render_height,
                        output.x, output.y, XessLoader::ResultName(result));
            return false;
        }
        impl->key = Impl::Key{output.x, output.y, *chosen, flags};
        impl->key_render_width = frame.render_width;
        impl->key_render_height = frame.render_height;
        std::printf("XeSS: %ux%u -> %ux%u, quality %d (%.1fx), %s input\n", frame.render_width,
                    frame.render_height, output.x, output.y, int(*chosen), XessLoader::QualityRatio(*chosen),
                    frame.hdr ? "HDR" : "LDR");
    }

    // Inputs: General -> SHADER_READ_ONLY_OPTIMAL for XeSS, back to General after.
    const auto range = [](const Resource& r, bool whole) {
        vk::ImageAspectFlags aspect = r.aspect;
        if (whole && HasStencil(r.format)) {
            aspect = vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil;
        }
        return vk::ImageSubresourceRange{aspect, 0, 1, 0, 1};
    };
    const auto transition = [&](vk::ImageLayout from, vk::ImageLayout to) {
        const auto all = vk::PipelineStageFlagBits2::eAllCommands;
        const auto access = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite;
        std::array<vk::ImageMemoryBarrier2, 3> barriers;
        const Resource* inputs[3] = {&frame.color, &frame.depth, &frame.motion};
        for (int i = 0; i < 3; ++i) {
            barriers[i] = vk::ImageMemoryBarrier2{.srcStageMask = all,
                                                  .srcAccessMask = access,
                                                  .dstStageMask = all,
                                                  .dstAccessMask = access,
                                                  .oldLayout = from,
                                                  .newLayout = to,
                                                  .image = inputs[i]->image,
                                                  .subresourceRange = range(*inputs[i], true)};
        }
        command.pipelineBarrier2({.imageMemoryBarrierCount = u32(barriers.size()),
                                  .pImageMemoryBarriers = barriers.data()});
    };
    const auto describe = [&](const Resource& r) {
        const vk::ImageSubresourceRange view_range = range(r, false);
        return XessAbi::VkImageViewInfo{static_cast<VkImageView>(r.view), static_cast<VkImage>(r.image),
                                        static_cast<VkImageSubresourceRange>(view_range),
                                        static_cast<VkFormat>(r.format), r.width, r.height};
    };
    transition(vk::ImageLayout::eGeneral, vk::ImageLayout::eShaderReadOnlyOptimal);
    XessAbi::VkExecuteParams params{};
    params.colorTexture = describe(frame.color);
    params.velocityTexture = describe(frame.motion);
    params.depthTexture = describe(frame.depth);
    params.outputTexture = describe(frame.output);
    params.jitterOffsetX = frame.jitter_x;
    params.jitterOffsetY = frame.jitter_y;
    params.exposureScale = 1.0f;
    params.resetHistory = frame.reset ? 1u : 0u;
    params.inputWidth = frame.render_width;
    params.inputHeight = frame.render_height;
    const XessAbi::Result result =
        api.VkExecute(impl->context, static_cast<VkCommandBuffer>(command), &params);
    transition(vk::ImageLayout::eShaderReadOnlyOptimal, vk::ImageLayout::eGeneral);
    if (result != XessAbi::Success) {
        std::printf("XeSS: execute failed (%s)\n", XessLoader::ResultName(result));
        return false;
    }
    return true;
}

} // namespace Vulkan
