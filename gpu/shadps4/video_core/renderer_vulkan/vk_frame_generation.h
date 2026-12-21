// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: frame generation (Gow3Settings::frame_gen, GOW3_FRAME_GEN), from uncharted_pc
// (bbport). From two finished frames of the game (UI included) it makes the frame in between;
// the Presenter shows it before the game's frame, evenly paced. The depth and motion vectors
// are taken where the temporal upscaler runs (TemporalUpscaler::RunScaled, Killzone's scene
// depth and camera motion), and the picture without UI right after the upscale.
//  - FSR 3.1 frame interpolation (FireBurn/FSR-Vulkan, native Vulkan): any GPU, 2x.
//  - DLSS Frame Generation (gow3_dlss.dll with nvngx_dlssg.dll): GeForce RTX 40 2x,
//    RTX 50 up to 4x; elsewhere it falls back to FSR 3.1.
//
// Killzone presents frame N (its display copy) at the start of frame N+1, and the presenter
// may only get to it after N+1's upscale: every capture goes to a slot, tagged with the display
// buffer its frame is copied to (TagDisplay); the presenter selects the slot of the buffer it
// shows (Select), so a frame's color, depth, motion and picture without UI always match.

#pragma once

#include <atomic>

#include <array>
#include <chrono>
#include <deque>
#include <span>
#include <vector>

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"
#include "video_core/texture_cache/image.h"

struct FfxVkFsr3_3_1_6FrameGenerationContext;

namespace Vulkan {

class Instance;
class Scheduler;

class FrameGenerator {
public:
    /// Frames generated per game frame at most (DLSS 4x).
    static constexpr u32 MaxGenerated = 3;
    /// The format of the frames read and written (the Presenter's frame images).
    static constexpr vk::Format ColorFormat = vk::Format::eR8G8B8A8Unorm;
    struct Output {
        vk::Image image;
        vk::ImageView view;
    };
    /// The game's camera for this frame (CameraMotion): FSR 3.1 uses it for disocclusion.
    struct Camera {
        float near_plane = 0.1f;
        float vertical_fov = 1.0f;
    };

    FrameGenerator(const Instance& instance, Scheduler& scheduler);
    ~FrameGenerator();

    /// Switched on in the settings (Gow3Settings::frame_gen), with a provider that can run.
    [[nodiscard]] bool Wanted() const;
    /// Frames generated per game frame with the current settings (output images needed).
    [[nodiscard]] u32 GeneratedCount() const;

    /// At the upscale, render size `w` x `h`: records the copy of the scene depth (depth aspect
    /// view, sampled in General layout) into a free slot and returns the motion vector image to
    /// write next (RG16F storage, General: the upscaler's convention), or null when off.
    vk::ImageView BeginCapture(vk::CommandBuffer cmdbuf, vk::ImageView depth, u32 w, u32 h);
    /// After the motion vectors are written. `motion_valid` false: they are zero this frame.
    void EndCapture(vk::CommandBuffer cmdbuf, std::array<float, 2> jitter, bool motion_valid,
                    const Camera& camera);

    /// The game's picture before its UI (`source`, General layout), blitted into the slot of
    /// this capture in `format` (the display buffer's), `w` x `h`.
    /// gow3: captures (and the HUD-free picture) also run for HDR highlight boost, which
    /// keeps the HUD at paper white (set by Presenter::SetHDR).
    static inline std::atomic<bool> hud_split_wanted{false};
    bool CaptureWanted() const {
        return Wanted() || hud_split_wanted.load(std::memory_order_relaxed);
    }
    void CaptureHudless(vk::CommandBuffer cmdbuf, vk::Image source, u32 source_width,
                        u32 source_height, vk::Format format, u32 w, u32 h);

    /// The game's display copy of the last captured frame into the buffer at `address`.
    void TagDisplay(VAddr address);
    /// The presenter shows the buffer at `address`: the capture of its frame, if any, is used by
    /// Hudless and Generate.
    void Select(VAddr address);

    /// The selected frame's copy without UI, sampled (ShaderReadOnlyOptimal) through a view in
    /// `format` with alpha one, like the presenter reads the display buffer; null when none.
    vk::ImageView Hudless(vk::Format format, vk::Extent2D& size);

    /// The frame was composed into `color` (ColorFormat, General layout, `width` x `height`):
    /// records the generated frame into `outputs` (storage and transfer source, left in General
    /// layout) and returns how many. Zero when off, and for frames without a capture (menus,
    /// movies). `hudless`: the same frame composed from Hudless() (General), or null: FSR 3.1
    /// then interpolates it and draws this frame's UI over the result.
    u32 Generate(vk::CommandBuffer cmdbuf, vk::Image color, vk::ImageView color_view,
                 vk::ImageUsageFlags color_usage, vk::Image hudless, vk::ImageView hudless_view,
                 u32 width, u32 height, std::span<const Output> outputs);

private:
    struct HudlessView {
        vk::Format format;
        vk::UniqueImageView view;
    };
    enum class SlotState { Free, Filling, Captured, Tagged };
    struct Slot {
        SlotState state = SlotState::Free;
        u64 sequence = 0; ///< capture order (consecutive frames: consecutive numbers)
        VAddr display = 0;
        VideoCore::UniqueImage depth_image;  ///< R32F hardware depth
        VideoCore::UniqueImage motion_image; ///< RG16F
        vk::UniqueImageView depth_view, motion_view;
        u32 width = 0, height = 0;
        std::array<float, 2> jitter{};
        Camera camera{};
        bool motion_valid = false;
        // The picture before the UI, in the display buffer's format.
        VideoCore::UniqueImage hudless_image;
        vk::Format hudless_format{};
        u32 hudless_width = 0, hudless_height = 0;
        std::vector<HudlessView> hudless_views;
        bool has_hudless = false;
    };
    static constexpr u32 SlotCount = 3;

    void EnsureInputs(Slot& slot, u32 w, u32 h);
    void CreatePipeline();
    u32 GenerateFsr3(vk::CommandBuffer cmdbuf, const Slot& slot, vk::Image color,
                     vk::ImageUsageFlags color_usage, u32 width, u32 height, const Output& output,
                     float frame_ms);
    u32 GenerateDlss(vk::CommandBuffer cmdbuf, const Slot& slot, vk::Image color,
                     vk::ImageView color_view, vk::Image hudless, vk::ImageView hudless_view,
                     u32 width, u32 height, std::span<const Output> outputs, u32 count);
    /// Where `color` and `hudless` differ (the UI), `color` replaces the generated pixels.
    void ComposeUi(vk::CommandBuffer cmdbuf, vk::ImageView color, vk::ImageView hudless,
                   const Output& output, u32 width, u32 height);
    void DestroyFsr3();
    /// A provider failed for good: DLSS hands over to FSR 3.1, FSR 3.1 switches it off.
    void Fail(int provider, const char* reason);
    /// A failed FSR 3.1 step: skips this generated frame; a run of 30 turns generation off.
    u32 Fsr3Failed(const char* step, int result);

    const Instance& instance;
    Scheduler& scheduler;

    vk::UniqueDescriptorSetLayout desc_layout;
    vk::UniquePipelineLayout pipeline_layout;
    vk::UniquePipeline pipeline;
    vk::UniqueDescriptorSetLayout ui_desc_layout;
    vk::UniquePipelineLayout ui_pipeline_layout;
    vk::UniquePipeline ui_pipeline;

    std::array<Slot, SlotCount> slots;
    int filling = -1;  ///< the slot of the capture being recorded
    int selected = -1; ///< the slot of the frame the presenter shows
    u64 next_sequence = 0;
    u64 last_generated_sequence = 0;
    bool reset = true;
    int last_provider = 0;
    u32 last_dlss_count = 0; ///< generated frames per game frame at the last DLSS evaluation
    bool last_hudless = false;
    std::chrono::steady_clock::time_point last_generate{};

    // FSR 3.1: the context and the frames it still holds views for until the GPU is done.
    FfxVkFsr3_3_1_6FrameGenerationContext* fsr3 = nullptr;
    u32 fsr3_width = 0, fsr3_height = 0, fsr3_render_width = 0, fsr3_render_height = 0;
    u64 fsr3_frame_id = 0;
    u32 fsr3_failures = 0; ///< in a row
    struct Pending {
        u64 frame_id;
        u64 tick;
    };
    std::deque<Pending> fsr3_pending;
};

} // namespace Vulkan
