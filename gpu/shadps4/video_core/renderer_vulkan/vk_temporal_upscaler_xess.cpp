// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: the XeSS branch of TemporalUpscaler (vk_xess.h, owl-tools/research/XESS-DESIGN.md). Kept
// out of vk_temporal_upscaler.cpp so the shared file only gains the dispatch lines.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "gow3_settings.h"
#include "gow3_toggles.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_temporal_upscaler.h"

namespace Vulkan {

bool TemporalUpscaler::UseXess() const {
    const Xess* xess = Xess::Get();
    return Gow3Settings::Get().upscaler == Gow3Settings::UpscalerXess && xess && xess->Available() &&
           !xess_failed;
}

bool TemporalUpscaler::RecordXess(vk::CommandBuffer cmdbuf, const Xess::Resource& color,
                                  const Xess::Resource& depth, u32 w, u32 h, u32 ow, u32 oh, bool hdr) {
    Xess* xess = Xess::Get();
    // The jitter FSR 3 and DLSS get (render pixels); toggle 1 << 26 flips it as for them, and
    // GOW3_XESS_JITTER_SCALE (vk_xess.cpp) lets a tester flip only XeSS's.
    const float sign = Gow3Toggle::Disabled(1u << 26) ? -1.0f : 1.0f;
    Xess::Frame frame{
        .color = color,
        .depth = depth,
        .motion = {vk::Image(motion_image), *motion_view, vk::Format::eR16G16Sfloat,
                   vk::ImageAspectFlagBits::eColor, w, h},
        .output = {vk::Image(output_image), *output_view, vk::Format::eR16G16B16A16Sfloat,
                   vk::ImageAspectFlagBits::eColor, ow, oh},
        .render_width = w,
        .render_height = h,
        .jitter_x = sign * jitter[0],
        .jitter_y = sign * jitter[1],
        .reset = reset,
        .hdr = hdr,
    };
    if (xess->NeedsInit(frame)) {
        // The previous context's work may still run on the GPU; `cmdbuf` stays open.
        scheduler.WaitSubmitted();
        frame.reset = reset = true;
    }
    const bool ok = xess->Evaluate(cmdbuf, frame);
    if (!ok) {
        std::printf("Upscaler: XeSS failed; falling back to FSR 3.1\n");
        static const std::string message = "XeSS failed on this GPU; using FSR 3.1";
        Gow3Settings::Get().xess_problem = message.c_str();
        Gow3Settings::Get().upscaler = Gow3Settings::UpscalerFsr3;
        xess_failed = true; // EnsureResources creates the FSR 3 context next frame
        reset = true;
    }
    return ok;
}

} // namespace Vulkan
