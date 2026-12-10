// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: SMAA 1x (Medium preset) on the game's picture before upscaling: edge detection,
// blending weights, neighborhood blending (host_shaders/smaa_*.frag). Off by default
// (Gow3Settings::smaa, GOW3_SMAA).

#pragma once

#include <unordered_map>
#include <vector>

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"
#include "video_core/texture_cache/image.h"

namespace Vulkan::HostPasses {

class SmaaPass {
public:
    void Create(vk::Device device, VmaAllocator allocator, u32 num_images);

    /// input: sampled in ShaderReadOnlyOptimal, viewed as format. Returns the antialiased
    /// picture (same size and format), in ShaderReadOnlyOptimal.
    vk::ImageView Render(vk::CommandBuffer cmdbuf, vk::ImageView input, vk::Format format,
                         vk::Extent2D size);

private:
    struct Img {
        vk::Format format{};
        vk::Extent2D size{};
        VideoCore::UniqueImage edges, weights, output;
        vk::UniqueImageView edges_view, weights_view, output_view;
    };
    struct Params {
        float rt[4];
        u32 linear_input;
    };

    void CreateImages(Img& img, vk::Format format, vk::Extent2D size);
    vk::Pipeline Pipeline(int pass, vk::Format format);
    void UploadLookupTextures(vk::CommandBuffer cmdbuf);
    void Draw(vk::CommandBuffer cmdbuf, int pass, vk::Format format, vk::Image target,
              vk::ImageView target_view, vk::Extent2D size,
              std::initializer_list<vk::DescriptorImageInfo> inputs, const Params& params);

    vk::Device device{};
    VmaAllocator allocator{};
    vk::UniqueDescriptorSetLayout desc_set_layout{};
    vk::UniquePipelineLayout pipeline_layout{};
    vk::UniqueSampler linear_sampler{}, point_sampler{};
    vk::ShaderModule vs_module{}, fs_modules[3]{};
    std::unordered_map<u64, vk::UniquePipeline> pipelines; // pass << 32 | format

    VideoCore::UniqueImage area_tex, search_tex;
    vk::UniqueImageView area_view, search_view;
    VkBuffer staging{};
    VmaAllocation staging_allocation{};
    bool uploaded = false;

    std::vector<Img> images;
    u32 cur_image = 0;
};

} // namespace Vulkan::HostPasses
