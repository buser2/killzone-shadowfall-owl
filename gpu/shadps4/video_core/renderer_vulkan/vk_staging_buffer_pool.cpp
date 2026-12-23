// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "gow3_pacing.h"
#include "gow3_toggles.h"
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "common/alignment.h"
#include "common/assert.h"
#include "common/types.h"
#include "core/devtools/widget/gpu_memory.h"
#include "video_core/renderer_vulkan/vk_host_memory.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"

namespace Vulkan {

using VideoCore::MemoryType;

namespace {

// gow3: staging memory is populated (allocated and cleared) by the kernel on first CPU access,
// ~2 ms per 16 MiB block. Streaming bursts a few seconds apart re-created the blocks trimmed
// in between and copies into them ran at 0.3 GB/s (stutter). Blocks now live 30 s idle, the
// upload ring keeps GOW3_STAGING_KEEP_MB (512) and is populated at startup.
constexpr u64 RING_IDLE_FRAMES = 3000;
constexpr u64 LARGE_IDLE_FRAMES = 3000;
constexpr u64 PREWARM_BLOCKS = 8;
constexpr u64 LARGE_MIN_GRANULARITY = 64_KB;
constexpr u64 BLOCK_SIZE = 16_MB;
// gow3: device-local staging (detiling, copies) has no first-touch cost, but the ring kept every
// block it ever grew to: Killzone held 1.7 GiB of VRAM there (109 blocks), never trimmed because
// the ring rotation kept them all recently used. That ring is now first-fit (the tail goes idle)
// and keeps GOW3_STAGING_DEVICE_KEEP_MB (64) beyond 5 s idle; large device buffers also go at 5 s.
constexpr u64 DEVICE_IDLE_FRAMES = 300;
// gow3 (OWL 1.3.1): the first frame of a level uploads 1.1-1.7 GB of textures and grew both rings
// by 60-100 blocks each in it (chapters 2 and 5): creating them took 0.3-0.5 s of a 0.5-0.9 s
// frame (owl-tools/research/STALL-AND-STREAM-FIXES.md). After a loading screen starts, until the
// first 3D frame (the loading screen, the video after it), once this many flips went by, the rings
// are filled to GOW3_STAGING_PREWARM_MB (2048) each, one block per submission, and kept so.
constexpr u32 PREWARM_QUIET_FLIPS = 30;
// gow3 (OWL 1.3.1, after F2): what F2 left of the level start's staging creation was the
// dedicated buffers for requests over 16 MiB (big textures): 7-15 buffers / 118-453 MB in the
// first frame and up to 57 / 1 GB in the second, ~100 ms per level start
// (owl-tools/research/STREAMING-HITCHES.md, B). The prewarm now adds blocks of
// GOW3_STAGING_PREWARM_BLOCK_MB (64; 16 = F2 as before) within the same total, and a request up
// to that size takes room in one of them before a dedicated buffer is made. One big block per
// ring and flip (~8-10 ms for 64 MiB host memory populated), not per submission.
constexpr u64 PREWARM_BLOCK_DEFAULT_MB = 64;
constexpr u64 PREWARM_BLOCK_MAX_MB = 256;

u64 RoundAllocationSize(u64 size) {
    const u64 step = std::max(std::bit_floor(size) / 4, LARGE_MIN_GRANULARITY);
    return Common::AlignUp(size, step);
}

} // Anonymous namespace

StagingBufferPool::StagingBufferPool(const Instance& instance_, Scheduler& scheduler_)
    : instance{instance_}, scheduler{scheduler_} {
    const char* env = std::getenv("GOW3_STAGING_KEEP_MB");
    keep_blocks = (env ? std::strtoull(env, nullptr, 10) : 512) * 1_MB / BLOCK_SIZE;
    const char* device_env = std::getenv("GOW3_STAGING_DEVICE_KEEP_MB");
    keep_device_blocks = (device_env ? std::strtoull(device_env, nullptr, 10) : 64) * 1_MB / BLOCK_SIZE;
    low_threshold_mb = HostMemory::LowThresholdMb(std::getenv("GOW3_HOST_LOW_MB"));
    if (instance.GetUserVramBudget() != 0) {
        std::printf("Staging: device ring capped at %llu MiB (video memory budget %llu MiB)\n",
                    (unsigned long long)(MaxDeviceBlocks() * BLOCK_SIZE >> 20),
                    (unsigned long long)(instance.GetUserVramBudget() >> 20));
    }
    const char* prewarm_env = std::getenv("GOW3_STAGING_PREWARM_MB");
    prewarm_blocks = (prewarm_env ? std::strtoull(prewarm_env, nullptr, 10) : 2048) * 1_MB / BLOCK_SIZE;
    if (instance.GetUserVramBudget() != 0) {
        prewarm_blocks = 0; // low-VRAM mode (GOW3_VRAM_BUDGET_MB): the rings stay as they were
    }
    const char* prewarm_block_env = std::getenv("GOW3_STAGING_PREWARM_BLOCK_MB");
    const u64 prewarm_block_mb =
        prewarm_block_env ? std::strtoull(prewarm_block_env, nullptr, 10) : PREWARM_BLOCK_DEFAULT_MB;
    prewarm_block_size =
        std::clamp<u64>(prewarm_block_mb * 1_MB / BLOCK_SIZE, 1, PREWARM_BLOCK_MAX_MB * 1_MB / BLOCK_SIZE) *
        BLOCK_SIZE;
    if (prewarm_blocks != 0) {
        std::printf("Staging: rings filled to %llu MiB each after a loading screen starts, in "
                    "blocks of %llu MiB\n",
                    (unsigned long long)(prewarm_blocks * BLOCK_SIZE >> 20),
                    (unsigned long long)(prewarm_block_size >> 20));
    }
    RefreshHostMemory();
    Ring& ring = rings[u32(MemoryType::HostUncached)];
    for (u64 i = 0; i < PREWARM_BLOCKS; ++i) {
        auto& block = ring.blocks.emplace_back(Block{
            .buffer = std::make_unique<VideoCore::StreamBuffer>(
                instance, scheduler, MemoryType::HostUncached, BLOCK_SIZE),
            .last_used_frame = frame,
        });
        if (!block.buffer->mapped_data.empty()) {
            std::memset(block.buffer->mapped_data.data(), 0, block.buffer->mapped_data.size());
        }
    }
    // gow3 (from the Bloodborne Windows port, f1329ce): the device-local blocks that texture
    // detiling and depth/colour copies stage through exist from the start, so the first
    // streaming of a level does not wait for vkAllocateMemory on the recording thread. As many
    // as the trim keeps (GOW3_STAGING_DEVICE_KEEP_MB, 64 MiB by default), at most 4.
    Ring& device_ring = rings[u32(MemoryType::DeviceLocal)];
    for (u64 i = 0; i < std::min<u64>(keep_device_blocks, 4); ++i) {
        device_ring.blocks.emplace_back(Block{
            .buffer = std::make_unique<VideoCore::StreamBuffer>(
                instance, scheduler, MemoryType::DeviceLocal, BLOCK_SIZE),
            .last_used_frame = frame,
        });
    }
}

StagingBufferPool::~StagingBufferPool() = default;

StagingBufferRef StagingBufferPool::Request(u64 size, MemoryType type, u64 alignment,
                                            bool deferred) {
    Ring& ring = rings[u32(type)];
    if (deferred || size > BLOCK_SIZE) {
        if (!deferred && size <= prewarm_block_size) {
            if (auto ref = RequestFromBigBlock(ring, size, alignment, type)) {
                return *ref;
            }
        }
        return RequestLarge(size, type, deferred);
    }
    return RequestFromRing(ring, size, alignment, type);
}

u64 StagingBufferPool::RingBytes(const Ring& ring) {
    u64 bytes = 0;
    for (const Block& block : ring.blocks) {
        bytes += block.buffer->SizeBytes();
    }
    return bytes;
}

std::optional<StagingBufferRef> StagingBufferPool::RequestFromBigBlock(Ring& ring, u64 size,
                                                                       u64 alignment,
                                                                       MemoryType type) {
    // Only blocks that can hold it are tried (StreamBuffer::Reserve leaves smaller ones alone);
    // none is created here, so without big prewarmed blocks this changes nothing.
    for (size_t i = 0; i < ring.blocks.size(); ++i) {
        Block& block = ring.blocks[i];
        if (block.buffer->SizeBytes() < size) {
            continue;
        }
        if (const auto offset = block.buffer->Reserve(size, alignment, false)) {
            block.last_used_frame = frame;
            StagingBufferRef ref{
                .buffer = block.buffer.get(),
                .offset = *offset,
                .size = size,
                .type = type,
            };
            if (!block.buffer->mapped_data.empty()) {
                ref.mapped = block.buffer->mapped_data.data() + *offset;
            }
            return ref;
        }
    }
    return std::nullopt;
}

u64 StagingBufferPool::MaxDeviceBlocks() const {
    // Auto (no budget): unlimited, as before. With a budget B the device ring gets B / 8, between
    // 128 MiB and 512 MiB (4096 MiB -> 512, 3072 -> 384, 2048 -> 256): the ring was 1.1-1.9 GiB
    // in the chapter 2 load, the biggest part that can be squeezed (owl-tools/research/VRAM-4GB-TEST.md).
    const u64 budget = instance.GetUserVramBudget();
    if (budget == 0) {
        return ~u64{0};
    }
    return std::clamp<u64>(budget / 8, 128_MB, 512_MB) / BLOCK_SIZE;
}

StagingBufferRef StagingBufferPool::RequestFromRing(Ring& ring, u64 size, u64 alignment,
                                                    MemoryType type) {
    Block* best{};
    u64 best_offset{};
    const size_t start = type == MemoryType::DeviceLocal ? 0 : ring.current;
    // gow3: the 16 MiB blocks first, then the big prewarmed ones (kept for the requests over
    // 16 MiB as long as the small blocks have room). Without big blocks the order is as before.
    for (const bool big : {false, true}) {
        for (size_t i = 0; i < ring.blocks.size() && !best; ++i) {
            const size_t index = (start + i) % ring.blocks.size();
            Block* block = &ring.blocks[index];
            if ((block->buffer->SizeBytes() > BLOCK_SIZE) != big) {
                continue;
            }
            if (const auto offset = block->buffer->Reserve(size, alignment, false)) {
                ring.current = index;
                best = block;
                best_offset = *offset;
            }
        }
    }

    if (!best && type == MemoryType::DeviceLocal && !ring.blocks.empty() && instance.CanReportMemoryUsage() &&
        instance.GetDeviceMemoryUsage() >= instance.GetTotalMemoryBudget() / 4 * 3) {
        // gow3 (issue #18, 8 GB cards): this ring grew by a 16 MiB block whenever the GPU still
        // held the others, 122 blocks (1.9 GiB) in the level load of chapter 2, and nothing is
        // trimmed while submissions are slow, so the device filled up and the next allocation
        // failed. Close to the budget it waits for the block the GPU finished with first.
        size_t oldest = 0;
        for (size_t i = 1; i < ring.blocks.size(); ++i) {
            if (ring.blocks[i].buffer->LastTick() < ring.blocks[oldest].buffer->LastTick()) {
                oldest = i;
            }
        }
        if (const auto offset = ring.blocks[oldest].buffer->Reserve(size, alignment, true)) {
            ring.current = oldest;
            best = &ring.blocks[oldest];
            best_offset = *offset;
        }
    }

    if (!best && type == MemoryType::DeviceLocal && !ring.blocks.empty() &&
        ring.blocks.size() >= MaxDeviceBlocks()) {
        // gow3 (low-VRAM budget, GOW3_VRAM_BUDGET_MB): the device ring never grows past its share of
        // the budget; it waits for the block the GPU finished with first (recycling).
        size_t oldest = 0;
        for (size_t i = 1; i < ring.blocks.size(); ++i) {
            if (ring.blocks[i].buffer->LastTick() < ring.blocks[oldest].buffer->LastTick()) {
                oldest = i;
            }
        }
        if (const auto offset = ring.blocks[oldest].buffer->Reserve(size, alignment, true)) {
            ring.current = oldest;
            best = &ring.blocks[oldest];
            best_offset = *offset;
        }
    }

    if (!best && type != MemoryType::DeviceLocal && host_low && !ring.blocks.empty()) {
        // gow3 (issue #5, low RAM): Windows has little free commit left, so the ring does not grow.
        // It waits for the block the GPU finished with first; a stall is cheaper than the failure of
        // the allocation (or of a neighbour that no longer gets memory).
        size_t oldest = 0;
        for (size_t i = 1; i < ring.blocks.size(); ++i) {
            if (ring.blocks[i].buffer->LastTick() < ring.blocks[oldest].buffer->LastTick()) {
                oldest = i;
            }
        }
        if (const auto offset = ring.blocks[oldest].buffer->Reserve(size, alignment, true)) {
            ring.current = oldest;
            best = &ring.blocks[oldest];
            best_offset = *offset;
        }
    }

    if (!best) {
        Gow3Stats::Timer timer{Gow3Stats::t_staging};
        Gow3Stats::staging_created.fetch_add(1, std::memory_order_relaxed);
        Gow3Stats::staging_created_bytes.fetch_add(BLOCK_SIZE, std::memory_order_relaxed);
        best = &ring.blocks.emplace_back(Block{
            .buffer =
                std::make_unique<VideoCore::StreamBuffer>(instance, scheduler, type, BLOCK_SIZE),
            .last_used_frame = frame,
        });
        ring.current = ring.blocks.size() - 1;
        best_offset = *best->buffer->Reserve(size, alignment, false);
    }

    auto& buffer = *best->buffer;
    best->last_used_frame = frame;

    StagingBufferRef ref{
        .buffer = &buffer,
        .offset = best_offset,
        .size = size,
        .type = type,
    };
    if (!buffer.mapped_data.empty()) {
        ref.mapped = buffer.mapped_data.data() + best_offset;
    }
    return ref;
}

StagingBufferRef StagingBufferPool::RequestLarge(u64 size, MemoryType type, bool deferred) {
    auto& cache = large_caches[u32(type)];
    const u64 max_size = std::max(size + size / 4, RoundAllocationSize(size));

    LargeBuffer* best{};
    for (LargeBuffer& entry : cache) {
        const u64 entry_size = entry.buffer->SizeBytes();
        if (entry.held || entry_size < size || entry_size > max_size ||
            !scheduler.IsFree(entry.tick)) {
            continue;
        }
        if (!best || entry_size < best->buffer->SizeBytes()) {
            best = &entry;
        }
    }

    if (!best) {
        Gow3Stats::Timer timer{Gow3Stats::t_staging};
        Gow3Stats::staging_created.fetch_add(1, std::memory_order_relaxed);
        Gow3Stats::staging_created_bytes.fetch_add(RoundAllocationSize(size), std::memory_order_relaxed);
        best = &cache.emplace_back(LargeBuffer{
            .buffer = std::make_unique<VideoCore::Buffer>(instance, 0, RoundAllocationSize(size),
                                                          type, "StagingBufferPool:Dedicated"),
            .tick = 0,
            .last_used_frame = frame,
            .held = false,
        });
    }

    best->tick = scheduler.CurrentTick();
    best->last_used_frame = frame;
    best->held = deferred;

    VideoCore::Buffer& buffer = *best->buffer;
    StagingBufferRef ref{
        .buffer = &buffer,
        .offset = 0,
        .size = size,
        .type = type,
    };
    if (!buffer.mapped_data.empty()) {
        ref.mapped = buffer.mapped_data.data();
    }
    return ref;
}

void StagingBufferPool::FreeDeferred(const StagingBufferRef& ref) {
    auto& cache = large_caches[u32(ref.type)];
    const auto it = std::ranges::find_if(
        cache, [&](const LargeBuffer& entry) { return entry.buffer.get() == ref.buffer; });
    ASSERT_MSG(it != cache.end() && it->held, "FreeDeferred on an allocation that is not held");
    it->held = false;
    it->tick = scheduler.CurrentTick();
    it->last_used_frame = frame;
}

void StagingBufferPool::RefreshHostMemory() {
    const u64 free_commit = HostMemory::FreeCommitBytes();
    const bool low = HostMemory::IsLow(free_commit, low_threshold_mb);
    if (low && !host_low_logged) {
        host_low_logged = true;
        LOG_WARNING(Render_Vulkan,
                    "Low free memory (under {} MiB of commit): host staging buffers stop growing and "
                    "are given back sooner",
                    low_threshold_mb);
    }
    host_low = low;
    // The host prewarm needs its own size twice over above the low-memory threshold.
    host_roomy = free_commit != HostMemory::UNKNOWN &&
                 free_commit > low_threshold_mb * 1_MB + 2 * prewarm_blocks * BLOCK_SIZE;
}

void StagingBufferPool::Prewarm() {
    // One block per ring and submission (16 MiB blocks: ~2 ms each) or per flip (bigger blocks),
    // on the GPU thread, in frames without a scene. The total stays prewarm_blocks x 16 MiB.
    const u32 flip = Gow3Pacing::scene_free_flips.load(std::memory_order_relaxed);
    const bool big = prewarm_block_size > BLOCK_SIZE;
    if (big && flip == last_prewarm_flip) {
        return;
    }
    const u64 target = prewarm_blocks * BLOCK_SIZE;
    Ring& host = rings[u32(MemoryType::HostUncached)];
    const u64 host_bytes = RingBytes(host);
    const bool host_wants = !host_low && host_roomy && host_bytes < target;
    Ring& device = rings[u32(MemoryType::DeviceLocal)];
    const u64 device_bytes = RingBytes(device);
    const u64 device_size = std::min(prewarm_block_size, target > device_bytes ? target - device_bytes : 0);
    const bool device_wants =
        device_bytes < target && instance.CanReportMemoryUsage() &&
        instance.GetDeviceMemoryUsage() + device_size < instance.GetTotalMemoryBudget() / 2;
    // Big blocks: one per flip, host and device in turn (a 64 MiB host and a 64 MiB device
    // block in one flip held the GPU thread ~47 ms of a loading-screen frame). Timed as staging
    // creation, so the stall lines name it.
    const bool host_turn = host_wants && (!big || !device_wants || (flip & 1) == 0);
    const bool device_turn = device_wants && (!big || !host_turn);
    Gow3Stats::Timer timer{Gow3Stats::t_staging};
    if (host_turn) {
        Gow3Stats::staging_created.fetch_add(1, std::memory_order_relaxed);
        const u64 size = std::min(prewarm_block_size, target - host_bytes);
        auto& block = host.blocks.emplace_back(Block{
            .buffer = std::make_unique<VideoCore::StreamBuffer>(
                instance, scheduler, MemoryType::HostUncached, Common::AlignUp(size, BLOCK_SIZE)),
            .last_used_frame = frame,
        });
        if (!block.buffer->mapped_data.empty()) {
            // The kernel populates the pages now, not in the first copy into them.
            std::memset(block.buffer->mapped_data.data(), 0, block.buffer->mapped_data.size());
        }
    }
    if (device_turn) {
        Gow3Stats::staging_created.fetch_add(1, std::memory_order_relaxed);
        device.blocks.emplace_back(Block{
            .buffer = std::make_unique<VideoCore::StreamBuffer>(
                instance, scheduler, MemoryType::DeviceLocal, Common::AlignUp(device_size, BLOCK_SIZE)),
            .last_used_frame = frame,
        });
    }
    if (host_wants || device_wants) {
        last_prewarm_flip = flip;
    }
    if (!host_wants && !device_wants && !prewarm_logged) {
        prewarm_logged = true;
        std::printf("Staging: rings filled: host %llu MiB, device %llu MiB\n",
                    (unsigned long long)(RingBytes(host) >> 20),
                    (unsigned long long)(RingBytes(device) >> 20));
    }
}

void StagingBufferPool::TickFrame() {
    ++frame;
    if (frame % 60 == 0) {
        RefreshHostMemory(); // one system call a second at 60 FPS
    }
    const bool quiet = prewarm_blocks != 0 && Gow3Pacing::scene_free_flips.load(
                                                  std::memory_order_relaxed) >= PREWARM_QUIET_FLIPS;
    if (quiet) {
        Prewarm();
        was_quiet = true;
    } else {
        prewarm_logged = false; // logged again in the next scene-free stretch
        if (was_quiet) {
            // The level's first frames (two in chapter 5) use the filled rings: their idle time
            // starts now, not when they were filled (the trim then took them between the two).
            was_quiet = false;
            for (const u32 type : {u32(MemoryType::HostUncached), u32(MemoryType::DeviceLocal)}) {
                for (Block& block : rings[type].blocks) {
                    block.last_used_frame = frame;
                }
            }
        }
    }
    for (size_t i = 0; i < NUM_TYPES; ++i) {
        const bool device = i == u32(MemoryType::DeviceLocal);
        const bool low = host_low && !device;
        u64 keep = device ? keep_device_blocks : HostMemory::KeepBlocks(low, keep_blocks);
        if (quiet && !low && i != u32(MemoryType::HostCached)) {
            keep = std::max(keep, prewarm_blocks); // the filled rings wait for the next scene
        }
        TrimRing(rings[i], i, keep,
                 device ? DEVICE_IDLE_FRAMES : HostMemory::IdleFrames(low, RING_IDLE_FRAMES));
        TrimLarge(large_caches[i], device ? DEVICE_IDLE_FRAMES
                                          : HostMemory::IdleFrames(low, LARGE_IDLE_FRAMES));
    }
    PublishStats();
}

void StagingBufferPool::TrimRing(Ring& ring, size_t type, u64 keep, u64 idle_frames) {
    // gow3: keep counts 16 MiB blocks; with the bigger prewarm blocks it is kept as bytes (a
    // block goes only if what stays is still keep x 16 MiB). All blocks 16 MiB: as before.
    auto& blocks = ring.blocks;
    const u64 keep_bytes = keep > ~u64{0} / BLOCK_SIZE ? ~u64{0} : keep * BLOCK_SIZE;
    u64 bytes = RingBytes(ring);
    // The big prewarm blocks were all last used in the level's first frames and go idle
    // together: one per flip, so their memory is not given back in one call.
    const u32 flip = Gow3Pacing::flips.load(std::memory_order_relaxed);
    for (size_t i = blocks.size(); i-- > 0;) {
        const Block& block = blocks[i];
        const u64 block_bytes = block.buffer->SizeBytes();
        const bool big = block_bytes > BLOCK_SIZE;
        if (bytes - block_bytes < keep_bytes || frame - block.last_used_frame < idle_frames ||
            (big && last_big_release_flip[type] == flip) ||
            !scheduler.IsFree(block.buffer->LastTick())) {
            continue;
        }
        if (big) {
            last_big_release_flip[type] = flip;
            const bool last_big = std::ranges::none_of(blocks, [&](const Block& other) {
                return &other != &block && other.buffer->SizeBytes() > BLOCK_SIZE;
            });
            if (last_big) {
                std::printf("Staging: prewarm blocks released (ring %zu now %llu MiB)\n", type,
                            (unsigned long long)((bytes - block_bytes) >> 20));
            }
        }
        bytes -= block_bytes;
        blocks.erase(blocks.begin() + i);
        if (i < ring.current) {
            --ring.current;
        } else if (i == ring.current) {
            ring.current = 0;
        }
    }
    if (ring.current >= blocks.size()) {
        ring.current = 0;
    }
}

void StagingBufferPool::TrimLarge(std::vector<LargeBuffer>& cache, u64 idle_frames) {
    std::erase_if(cache, [this, idle_frames](const LargeBuffer& entry) {
        return !entry.held && frame - entry.last_used_frame >= idle_frames &&
               scheduler.IsFree(entry.tick);
    });
}

void StagingBufferPool::PublishStats() const {
    using namespace Core::Devtools::Widget;
    if (!GpuMemoryViewer::IsEnabled()) {
        return;
    }
    static constexpr std::array<const char*, NUM_TYPES> names = {"DeviceLocal", "HostUncached",
                                                                 "HostCached"};
    GpuMemoryGroup group{.name = "Staging"};
    for (size_t i = 0; i < NUM_TYPES; ++i) {
        u64 bytes = 0;
        for (const Block& block : rings[i].blocks) {
            bytes += block.buffer->SizeBytes();
        }
        for (const LargeBuffer& entry : large_caches[i]) {
            bytes += entry.buffer->SizeBytes();
        }
        if (bytes != 0) {
            group.rows.push_back({.name = names[i], .bytes = bytes});
        }
    }
    GpuMemoryViewer::Publish(std::move(group));
}

} // namespace Vulkan
