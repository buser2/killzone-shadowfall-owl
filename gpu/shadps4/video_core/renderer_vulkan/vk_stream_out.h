// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (Killzone): GCN stream-out through VK_EXT_transform_feedback.
//
// On GCN the VGT runs the GS copy shader once per emitted vertex of each primitive (strips
// split into lists) and hands it the stream-out state: buffer offsets (VGT_STRMOUT_BUFFER_OFFSET,
// dwords) and the vertex's write index. The copy shader stores what it read from the GSVS ring
// at offset + index * stride, through V#s it loads itself. The VGT checks each primitive against
// VGT_STRMOUT_BUFFER_SIZE and advances the offsets; IT_STRMOUT_BUFFER_UPDATE sets them and saves
// the filled size to memory.
//
// Here the geometry shader writes the streamed dwords to extra outputs decorated for transform
// feedback (copy_shader.cpp: BuildXfbOutputs), the draw captures them into the guest buffers
// (bound in the buffer cache's arenas at the V# base), and four counters in a small buffer play
// the offsets: Vulkan keeps the byte offset of the next vertex there, as the VGT keeps its
// offset, and a primitive that does not fit is dropped as on the VGT. GOW3_STREAMOUT=0: off
// (such draws are skipped as before and the device is made without the extension); on by
// default since the captures are copied back to guest memory for the CPU (StreamOutWriteback).
#pragma once

#include <array>
#include <atomic>
#include <cstdlib>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "common/types.h"
#include "shader_recompiler/frontend/copy_shader.h"
#include "video_core/amdgpu/regs.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace AmdGpu {
struct PM4CmdStrmoutBufferUpdate;
}

namespace Core {
class MemoryManager;
}

namespace VideoCore {
class BufferCache;
class TextureCache;
struct Buffer;
} // namespace VideoCore

namespace Vulkan {

class Instance;
class Runtime;
class Scheduler;

/// GOW3_STREAMOUT, read once: default on, 0 turns the capture off. (OWL had it off while the
/// decals stayed missing; the cause was the pipeline cache dropping the ES fetch shader of
/// ES+GS pipelines, vk_pipeline_serialization.cpp LoadPipelineStage.)
///
/// gow3: Killzone clips the geometry around a bullet impact on the GPU (its one stream-out
/// pipeline) and its CPU reads the triangles back to build the decal (image+0x3aeda0). Without
/// the capture the port drew no impact decals; with the capture but without the copy back to
/// guest memory (StreamOutWriteback) the CPU read old data and the decals came out as thin
/// slivers along triangle edges, magenta on the ground and white on crates.
inline bool StreamOutWanted() {
    static const bool wanted = [] {
        const char* env = std::getenv("GOW3_STREAMOUT");
        return !(env && env[0] == '0');
    }();
    return wanted;
}

/// GOW3_STREAMOUT_WRITEBACK, read once: default on, 0 turns it off (diagnostics only).
/// gow3: the game sets every buffer offset itself and never reads the filled size back: its
/// CPU reads the results (GOW3_STREAMOUT_DIAG=1 caught the reads). The port's default
/// readback mode (Relaxed) never returns GPU-written buffers to guest memory unless the CPU
/// writes the same page, so after each capture its range is copied back once the GPU is done.
inline bool StreamOutWriteback() {
    static const bool wanted = [] {
        const char* env = std::getenv("GOW3_STREAMOUT_WRITEBACK");
        return !(env && env[0] == '0');
    }();
    return wanted;
}

/// GOW3_STREAMOUT_LOG=N, read once: logs the first N captures (where they go, and how many
/// vertices the GPU wrote once they are back in guest memory). Default 0.
inline u64 CaptureLogCount() {
    static const u64 n = [] {
        const char* env = std::getenv("GOW3_STREAMOUT_LOG");
        return env ? std::strtoull(env, nullptr, 10) : 0ull;
    }();
    return n;
}

/// The stream-out configurations emulated: stream 0 only, rasterizing stream 0 (Killzone's one
/// stream-out pipeline: VGT_STRMOUT_CONFIG 0x1). Others are skipped as before.
inline bool StreamOutHandled(const AmdGpu::Regs& regs) {
    const auto& config = regs.vgt_strmout_config;
    return config.streamout_0_en && !config.streamout_1_en && !config.streamout_2_en &&
           !config.streamout_3_en && config.rast_stream == 0 && !config.use_rast_stream_mask;
}

/// Whether a stream-out pipeline with `regs` (StreamOutHandled) can be emulated: its copy shader
/// parsed, every stream-out store reproducible, something to capture. A new pipeline (by ES, GS
/// and copy shader, buffers and strides) first prints its three programs, then the verdict (one
/// line saying why when refused). Any thread. `cached_only` (draw preparation workers): decide
/// from earlier verdicts only, std::nullopt when there is none.
std::optional<bool> StreamOutPipelineUsable(const AmdGpu::Regs& regs, bool cached_only);

/// What a stream-out draw binds; copied into the recorded draw command.
struct XfbDraw {
    bool active = false;
    u32 num_counters = 0; ///< counters 0 .. num_counters - 1 (a null buffer where unused)
    std::array<vk::Buffer, 4> buffers{};
    std::array<vk::DeviceSize, 4> offsets{};
    std::array<vk::DeviceSize, 4> sizes{};
    std::array<vk::Buffer, 4> counters{};
    std::array<vk::DeviceSize, 4> counter_offsets{};

    /// Inside the render pass, around the draw: binds the buffers and starts the capture at the
    /// counters' offsets; End saves the new offsets.
    void Begin(vk::CommandBuffer cmdbuf) const;
    void End(vk::CommandBuffer cmdbuf) const;
};

class StreamOut {
public:
    explicit StreamOut(const Instance& instance, Runtime& runtime,
                       VideoCore::BufferCache& buffer_cache,
                       VideoCore::TextureCache& texture_cache, Core::MemoryManager* memory);
    ~StreamOut();

    /// A geometry draw with `regs`: the guest buffers it streams out to, obtained as written
    /// (before the render pass begins). Inactive when the draw does not stream out or a V# is
    /// not found (the draw then renders without capturing). Sets `needs_barrier` on hazards.
    XfbDraw Prepare(const AmdGpu::Regs& regs, bool& needs_barrier);

    /// After the draw is recorded: its writes, for the barriers of later readers.
    void Finish(const XfbDraw& draw);

    /// gow3: before a fence the guest sees (end of pipe / end of shader): waits until every
    /// capture copied back so far is in guest memory (toggle StreamOutFenceWait). Same thread
    /// as the draws. Cheap when nothing is pending.
    void BeforeGuestFence();

    /// IT_STRMOUT_BUFFER_UPDATE: sets a buffer's offset (from the packet, or memory) and saves
    /// its filled size to memory.
    void BufferUpdate(const AmdGpu::PM4CmdStrmoutBufferUpdate& packet);

private:
    struct Layout {
        Shader::CopyShaderData data;
        u32 buffer_mask = ~0u;
        std::array<u32, 4> strides{};
        std::vector<Shader::XfbOutput> outputs;
    };

    const Layout& LayoutFor(const AmdGpu::Regs& regs);
    void LogFirstDraw(const AmdGpu::Regs& regs, const Layout& layout,
                      const std::array<std::optional<u64>, 4>& bases,
                      const std::array<u64, 4>& sizes);

    const Instance& instance;
    Runtime& runtime;
    VideoCore::BufferCache& buffer_cache;
    VideoCore::TextureCache& texture_cache;
    Core::MemoryManager* memory;
    std::unique_ptr<VideoCore::Buffer> counters; ///< four u32 byte offsets (Vulkan's counters)
    /// gow3: host-visible ring the captures are copied into on their way back to guest memory
    /// (StreamOutWriteback); 8 MiB is a few hundred frames of Killzone's captures, and each
    /// copy is written back within the frame its GPU work completes.
    std::unique_ptr<VideoCore::Buffer> readback;
    u64 readback_head = 0;
    /// Tick of the last copy into each eighth of the ring: a lap that comes back to a part whose
    /// write-backs have not run yet waits for them instead of overwriting their bytes.
    std::array<u64, 8> readback_ticks{};
    std::unordered_map<u64, Layout> layouts;     ///< by copy shader hash
    struct Written {
        VAddr guest;
        u64 start; ///< bytes before the capture's first vertex (the offset the game set)
        const VideoCore::Buffer* buffer;
        u64 offset;
        u64 size;
        /// gow3 diag (GOW3_STREAMOUT_LOG): the box the geometry shader tests triangles against
        /// (min xyz, pad, max xyz, pad: GS V# at user data 4) and the ES matrix translation,
        /// read from guest memory when the draw was prepared.
        std::array<float, 8> box{};
        std::array<float, 4> translation{};
        bool have_box = false;
        /// Bounds of matrix * vertex for every vertex of the ES V# 0, computed on the CPU from
        /// guest memory (min xyz, max xyz); expect_n vertices decoded (0: format not handled).
        std::array<float, 6> expect{};
        u32 expect_n = 0;
    };
    std::array<Written, 4> written{};
    u32 num_written = 0;
    u64 draws = 0;
    u64 updates = 0;
    u64 writebacks = 0;
    /// gow3: write-backs queued (draw thread) and done (pending-ops thread), the tick of the last.
    u64 writebacks_queued = 0;
    std::atomic<u64> writebacks_done{0};
    u64 last_writeback_tick = 0;
    u64 fence_waits = 0;
    u64 fences_early = 0;
    bool logged_unresolved = false;
    bool logged_past_end = false;
    /// gow3: the offset the game last set from a packet, in bytes (-1: left by a capture).
    std::array<s64, 4> explicit_offset{-1, -1, -1, -1};
};

} // namespace Vulkan
