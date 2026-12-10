//  SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
//  SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Vulkan {
class Frame;
}

namespace Vulkan::HostPasses {

class PostProcessingPass {
public:
    struct Settings {
        float gamma = 1.0f;
        u32 hdr = 0; ///< 0 SDR, 1 guest HDR (passed through), 2 gow3: SDR expanded to HDR10
        u32 srgb_input = 0;
        float paper_white = 200.0f; ///< gow3 (hdr 2): nits of SDR white
        float peak = 1000.0f;       ///< gow3 (hdr 2): nits the brightest values reach
        u32 hud_split = 0;          ///< gow3 (hdr 2): binding 1 holds the HUD-free picture
    };

    void Create(vk::Device device, vk::Format surface_format);

    void Render(vk::CommandBuffer cmdbuf, vk::ImageView input, vk::Extent2D input_size,
                Frame& output, Settings settings, vk::ImageView hudless = {});

private:
    vk::UniquePipeline pipeline{};
    vk::UniquePipeline pipeline_hdr{}; ///< gow3: for 10-bit (HDR) frames
    vk::UniquePipelineLayout pipeline_layout{};
    vk::UniqueDescriptorSetLayout desc_set_layout{};
    vk::UniqueSampler sampler{};
};

} // namespace Vulkan::HostPasses
