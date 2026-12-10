// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: SMAA 1x; see smaa_pass.h. The lookup textures are the SMAA reference ones
// (third_party/smaa, MIT licence).

#include <cstring>

#include "common/assert.h"
#include "video_core/host_shaders/fs_tri_vert.h"
#include "video_core/host_shaders/smaa_blend_frag.h"
#include "video_core/host_shaders/smaa_edges_frag.h"
#include "video_core/host_shaders/smaa_weights_frag.h"
#include "video_core/renderer_vulkan/host_passes/smaa_pass.h"
#include "video_core/renderer_vulkan/vk_platform.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"

#include <vk_mem_alloc.h>

#include "../../../../third_party/smaa/AreaTex.h"
#include "../../../../third_party/smaa/SearchTex.h"

namespace Vulkan::HostPasses {

namespace {
constexpr vk::Format EdgesFormat = vk::Format::eR8G8Unorm;
constexpr vk::Format WeightsFormat = vk::Format::eR8G8B8A8Unorm;
constexpr vk::ImageSubresourceRange ColorRange{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};

bool IsSrgb(vk::Format format) {
    switch (format) {
    case vk::Format::eR8G8B8A8Srgb:
    case vk::Format::eB8G8R8A8Srgb:
    case vk::Format::eA8B8G8R8SrgbPack32:
        return true;
    default:
        return false;
    }
}

void Barrier(vk::CommandBuffer cmdbuf, vk::Image image, vk::ImageLayout from, vk::ImageLayout to,
             vk::PipelineStageFlags2 src_stage, vk::AccessFlags2 src_access,
             vk::PipelineStageFlags2 dst_stage, vk::AccessFlags2 dst_access) {
    const vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = src_stage,
        .srcAccessMask = src_access,
        .dstStageMask = dst_stage,
        .dstAccessMask = dst_access,
        .oldLayout = from,
        .newLayout = to,
        .image = image,
        .subresourceRange = ColorRange,
    };
    cmdbuf.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}
} // namespace

void SmaaPass::Create(vk::Device device_, VmaAllocator allocator_, u32 num_images) {
    device = device_;
    allocator = allocator_;
    const std::array bindings{
        vk::DescriptorSetLayoutBinding{0, vk::DescriptorType::eCombinedImageSampler, 1,
                                       vk::ShaderStageFlagBits::eFragment},
        vk::DescriptorSetLayoutBinding{1, vk::DescriptorType::eCombinedImageSampler, 1,
                                       vk::ShaderStageFlagBits::eFragment},
        vk::DescriptorSetLayoutBinding{2, vk::DescriptorType::eCombinedImageSampler, 1,
                                       vk::ShaderStageFlagBits::eFragment},
    };
    desc_set_layout = Check<"create smaa descriptor set layout">(
        device.createDescriptorSetLayoutUnique({
            .flags = vk::DescriptorSetLayoutCreateFlagBits::ePushDescriptorKHR,
            .bindingCount = u32(bindings.size()),
            .pBindings = bindings.data(),
        }));
    const vk::PushConstantRange push_constants{
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
        .offset = 0,
        .size = sizeof(Params),
    };
    pipeline_layout = Check<"create smaa pipeline layout">(device.createPipelineLayoutUnique({
        .setLayoutCount = 1,
        .pSetLayouts = &*desc_set_layout,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &push_constants,
    }));
    vs_module = CompileSPV(FS_TRI_VERT, device);
    fs_modules[0] = CompileSPV(SMAA_EDGES_FRAG, device);
    fs_modules[1] = CompileSPV(SMAA_WEIGHTS_FRAG, device);
    fs_modules[2] = CompileSPV(SMAA_BLEND_FRAG, device);
    ASSERT(vs_module && fs_modules[0] && fs_modules[1] && fs_modules[2]);

    vk::SamplerCreateInfo sampler_ci{
        .magFilter = vk::Filter::eLinear,
        .minFilter = vk::Filter::eLinear,
        .mipmapMode = vk::SamplerMipmapMode::eNearest,
        .addressModeU = vk::SamplerAddressMode::eClampToEdge,
        .addressModeV = vk::SamplerAddressMode::eClampToEdge,
        .addressModeW = vk::SamplerAddressMode::eClampToEdge,
    };
    linear_sampler = Check<"create smaa sampler">(device.createSamplerUnique(sampler_ci));
    sampler_ci.magFilter = sampler_ci.minFilter = vk::Filter::eNearest;
    point_sampler = Check<"create smaa point sampler">(device.createSamplerUnique(sampler_ci));

    const auto make_lookup = [&](VideoCore::UniqueImage& image, vk::UniqueImageView& view,
                                 vk::Format format, u32 width, u32 height) {
        image = VideoCore::UniqueImage{device, allocator};
        image.Create(vk::ImageCreateInfo{
            .imageType = vk::ImageType::e2D,
            .format = format,
            .extent = {width, height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = vk::SampleCountFlagBits::e1,
            .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst,
            .initialLayout = vk::ImageLayout::eUndefined,
        });
        view = Check<"create smaa lookup view">(device.createImageViewUnique({
            .image = image,
            .viewType = vk::ImageViewType::e2D,
            .format = format,
            .subresourceRange = ColorRange,
        }));
    };
    make_lookup(area_tex, area_view, vk::Format::eR8G8Unorm, AREATEX_WIDTH, AREATEX_HEIGHT);
    make_lookup(search_tex, search_view, vk::Format::eR8Unorm, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT);

    const VkBufferCreateInfo buffer_ci{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = sizeof(areaTexBytes) + sizeof(searchTexBytes),
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
    };
    const VmaAllocationCreateInfo alloc_ci{
        .flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                 VMA_ALLOCATION_CREATE_MAPPED_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO,
    };
    VmaAllocationInfo info{};
    ASSERT(vmaCreateBuffer(allocator, &buffer_ci, &alloc_ci, &staging, &staging_allocation,
                           &info) == VK_SUCCESS);
    std::memcpy(info.pMappedData, areaTexBytes, sizeof(areaTexBytes));
    std::memcpy(static_cast<u8*>(info.pMappedData) + sizeof(areaTexBytes), searchTexBytes,
                sizeof(searchTexBytes));
    vmaFlushAllocation(allocator, staging_allocation, 0, VK_WHOLE_SIZE);

    images.resize(num_images);
}

void SmaaPass::UploadLookupTextures(vk::CommandBuffer cmdbuf) {
    const auto upload = [&](vk::Image image, vk::DeviceSize offset, u32 width, u32 height) {
        Barrier(cmdbuf, image, vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal,
                vk::PipelineStageFlagBits2::eNone, {}, vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferWrite);
        const vk::BufferImageCopy copy{
            .bufferOffset = offset,
            .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
            .imageExtent = {width, height, 1},
        };
        cmdbuf.copyBufferToImage(staging, image, vk::ImageLayout::eTransferDstOptimal, copy);
        Barrier(cmdbuf, image, vk::ImageLayout::eTransferDstOptimal,
                vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferWrite, vk::PipelineStageFlagBits2::eFragmentShader,
                vk::AccessFlagBits2::eShaderRead);
    };
    upload(area_tex, 0, AREATEX_WIDTH, AREATEX_HEIGHT);
    upload(search_tex, sizeof(areaTexBytes), SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT);
    uploaded = true;
}

void SmaaPass::CreateImages(Img& img, vk::Format format, vk::Extent2D size) {
    img.edges_view.reset();
    img.weights_view.reset();
    img.output_view.reset();
    const auto make = [&](VideoCore::UniqueImage& image, vk::UniqueImageView& view,
                          vk::Format fmt) {
        image = VideoCore::UniqueImage{device, allocator};
        image.Create(vk::ImageCreateInfo{
            .imageType = vk::ImageType::e2D,
            .format = fmt,
            .extent = {size.width, size.height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = vk::SampleCountFlagBits::e1,
            .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eColorAttachment,
            .initialLayout = vk::ImageLayout::eUndefined,
        });
        view = Check<"create smaa image view">(device.createImageViewUnique({
            .image = image,
            .viewType = vk::ImageViewType::e2D,
            .format = fmt,
            .subresourceRange = ColorRange,
        }));
    };
    make(img.edges, img.edges_view, EdgesFormat);
    make(img.weights, img.weights_view, WeightsFormat);
    make(img.output, img.output_view, format);
    img.format = format;
    img.size = size;
}

vk::Pipeline SmaaPass::Pipeline(int pass, vk::Format format) {
    const u64 key = u64(pass) << 32 | u64(format);
    if (const auto it = pipelines.find(key); it != pipelines.end()) {
        return *it->second;
    }
    const std::array stages{
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eVertex, .module = vs_module, .pName = "main"},
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment, .module = fs_modules[pass], .pName = "main"},
    };
    const vk::PipelineRenderingCreateInfo rendering{.colorAttachmentCount = 1,
                                                    .pColorAttachmentFormats = &format};
    const vk::PipelineVertexInputStateCreateInfo vertex_input{};
    const vk::PipelineInputAssemblyStateCreateInfo input_assembly{
        .topology = vk::PrimitiveTopology::eTriangleList};
    const vk::PipelineViewportStateCreateInfo viewport{.viewportCount = 1, .scissorCount = 1};
    const vk::PipelineRasterizationStateCreateInfo raster{
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = vk::CullModeFlagBits::eNone,
        .lineWidth = 1.0f,
    };
    const vk::PipelineMultisampleStateCreateInfo multisample{
        .rasterizationSamples = vk::SampleCountFlagBits::e1};
    const vk::PipelineColorBlendAttachmentState attachment{
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
    };
    const vk::PipelineColorBlendStateCreateInfo blend{.attachmentCount = 1,
                                                      .pAttachments = &attachment};
    const std::array dynamic_states{vk::DynamicState::eViewport, vk::DynamicState::eScissor};
    const vk::PipelineDynamicStateCreateInfo dynamic{.dynamicStateCount = u32(dynamic_states.size()),
                                                     .pDynamicStates = dynamic_states.data()};
    auto pipeline = Check<"create smaa pipeline">(device.createGraphicsPipelineUnique(
        {}, vk::GraphicsPipelineCreateInfo{
                .pNext = &rendering,
                .stageCount = u32(stages.size()),
                .pStages = stages.data(),
                .pVertexInputState = &vertex_input,
                .pInputAssemblyState = &input_assembly,
                .pViewportState = &viewport,
                .pRasterizationState = &raster,
                .pMultisampleState = &multisample,
                .pColorBlendState = &blend,
                .pDynamicState = &dynamic,
                .layout = *pipeline_layout,
            }));
    const vk::Pipeline handle = *pipeline;
    pipelines.emplace(key, std::move(pipeline));
    return handle;
}

void SmaaPass::Draw(vk::CommandBuffer cmdbuf, int pass, vk::Format format, vk::Image target,
                    vk::ImageView target_view, vk::Extent2D size,
                    std::initializer_list<vk::DescriptorImageInfo> inputs, const Params& params) {
    Barrier(cmdbuf, target, vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal,
            vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderRead,
            vk::PipelineStageFlagBits2::eColorAttachmentOutput,
            vk::AccessFlagBits2::eColorAttachmentWrite);
    std::array<vk::WriteDescriptorSet, 3> writes{};
    u32 count = 0;
    for (const auto& input : inputs) {
        writes[count] = vk::WriteDescriptorSet{
            .dstBinding = count,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo = &input,
        };
        ++count;
    }
    cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, Pipeline(pass, format));
    cmdbuf.pushDescriptorSetKHR(vk::PipelineBindPoint::eGraphics, *pipeline_layout, 0,
                                vk::ArrayProxy<const vk::WriteDescriptorSet>(count, writes.data()));
    cmdbuf.pushConstants(*pipeline_layout, vk::ShaderStageFlagBits::eFragment, 0, sizeof(Params),
                         &params);
    cmdbuf.setViewport(0, vk::Viewport{0.0f, 0.0f, float(size.width), float(size.height), 0.0f, 1.0f});
    cmdbuf.setScissor(0, vk::Rect2D{{0, 0}, size});
    const vk::RenderingAttachmentInfo attachment{
        .imageView = target_view,
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eClear, // edges: discarded pixels stay 0
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue = vk::ClearValue{vk::ClearColorValue{std::array{0.0f, 0.0f, 0.0f, 0.0f}}},
    };
    cmdbuf.beginRendering(vk::RenderingInfo{
        .renderArea = {{0, 0}, size},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &attachment,
    });
    cmdbuf.draw(3, 1, 0, 0);
    cmdbuf.endRendering();
    Barrier(cmdbuf, target, vk::ImageLayout::eColorAttachmentOptimal,
            vk::ImageLayout::eShaderReadOnlyOptimal,
            vk::PipelineStageFlagBits2::eColorAttachmentOutput,
            vk::AccessFlagBits2::eColorAttachmentWrite, vk::PipelineStageFlagBits2::eAllCommands,
            vk::AccessFlagBits2::eShaderRead);
}

vk::ImageView SmaaPass::Render(vk::CommandBuffer cmdbuf, vk::ImageView input, vk::Format format,
                               vk::Extent2D size) {
    if (!uploaded) {
        UploadLookupTextures(cmdbuf);
    }
    Img& img = images[cur_image];
    cur_image = (cur_image + 1) % u32(images.size());
    if (img.format != format || img.size != size || !img.output_view) {
        CreateImages(img, format, size);
    }
    const Params params{
        .rt = {1.0f / float(size.width), 1.0f / float(size.height), float(size.width),
               float(size.height)},
        .linear_input = IsSrgb(format) ? 1u : 0u,
    };
    const auto ro = vk::ImageLayout::eShaderReadOnlyOptimal;
    Draw(cmdbuf, 0, EdgesFormat, img.edges, *img.edges_view, size,
         {vk::DescriptorImageInfo{*linear_sampler, input, ro}}, params);
    Draw(cmdbuf, 1, WeightsFormat, img.weights, *img.weights_view, size,
         {vk::DescriptorImageInfo{*linear_sampler, *img.edges_view, ro},
          vk::DescriptorImageInfo{*linear_sampler, *area_view, ro},
          vk::DescriptorImageInfo{*point_sampler, *search_view, ro}},
         params);
    Draw(cmdbuf, 2, format, img.output, *img.output_view, size,
         {vk::DescriptorImageInfo{*linear_sampler, input, ro},
          vk::DescriptorImageInfo{*linear_sampler, *img.weights_view, ro}},
         params);
    return *img.output_view;
}

} // namespace Vulkan::HostPasses
