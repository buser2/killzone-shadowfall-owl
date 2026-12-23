// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: Intel XeSS Super Resolution as one more choice of TemporalUpscaler, next to FSR 3.1,
// FSR 4 and DLSS (owl-tools/research/XESS-DESIGN.md). Intel's libxess.dll is loaded at run time
// from the folder in GOW3_XESS_DIR (xess_loader.h); the launcher sets it only when the player
// picked XeSS and the DLL is there. Without it, with GOW3_XESS=0, or when XeSS refuses this GPU,
// Get() is null or Available() is false and the game takes FSR 3.1, as for DLSS. OWL ships no
// Intel code: the DLL is the player's (Intel's licence), never in git or the release zip.
//
// The inputs are the ones DLSS gets: the HDR scene color (or the tonemapped scaled-path proxy),
// depth (0 at the near plane), motion vectors in render pixels (R16G16, current to previous), the
// jitter offset in render pixels, and auto exposure. XeSS samples its inputs in
// SHADER_READ_ONLY_OPTIMAL and writes the output in GENERAL: Evaluate moves the inputs there and
// back to GENERAL around the call.

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Vulkan {

class Xess {
public:
    /// The process-wide instance, or null when GOW3_XESS_DIR is not set (the default), names a
    /// folder without a usable libxess.dll, or GOW3_XESS=0. The reason is in LoadProblem().
    static Xess* Get();
    /// Why Get() is null ("" when XeSS was not asked for).
    static const std::string& LoadProblem();
    ~Xess();

    /// Instance creation: adds what XeSS needs (or turns XeSS off when it is missing).
    void AppendInstanceExtensions(std::vector<const char*>& enabled, u32 api_version);
    /// Device creation (XeSS sessions only): adds XeSS's device extensions, then switches on in
    /// the chain about to go to vkCreateDevice the device features XeSS needs (2.0.2 on an RTX
    /// 4090: shaderStorageImageWriteWithoutFormat, shaderInt8, shaderIntegerDotProduct, already on
    /// in OWL's device, and mutableDescriptorType, appended). Turns XeSS off when the GPU lacks one.
    void AppendDeviceExtensions(vk::Instance instance, vk::PhysicalDevice physical,
                                std::vector<const char*>& enabled);
    void AppendDeviceFeatures(vk::PhysicalDevice physical, vk::Instance instance,
                              vk::DeviceCreateInfo& info);
    /// After the device exists: creates the XeSS context.
    void Initialize(vk::Instance instance, vk::PhysicalDevice physical, vk::Device device);
    void Shutdown();

    [[nodiscard]] bool Available() const;
    /// Why XeSS cannot run (empty when it can, or before device creation).
    [[nodiscard]] std::string Problem() const;

    struct Resource {
        vk::Image image;
        vk::ImageView view;
        vk::Format format;
        vk::ImageAspectFlags aspect;
        u32 width, height;
    };
    struct Frame {
        Resource color, depth, motion, output; ///< all in General on entry and on return
        u32 render_width, render_height;
        float jitter_x, jitter_y; ///< render pixels
        bool reset;
        bool hdr; ///< linear HDR color (false: tonemapped LDR)
    };
    /// Records XeSS into `command`: (re)initializes for a new output size, quality or input
    /// kind first (the GPU must be done with the previous context's work: the caller waits).
    /// False on any failure; the caller then falls back to FSR 3.1.
    bool Evaluate(vk::CommandBuffer command, const Frame& frame);
    /// The next Evaluate would re-initialize (the caller then waits for the GPU first).
    [[nodiscard]] bool NeedsInit(const Frame& frame) const;

private:
    Xess();
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace Vulkan
