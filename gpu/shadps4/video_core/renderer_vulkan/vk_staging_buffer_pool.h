// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "common/types.h"
#include "video_core/buffer_cache/buffer.h"

namespace Vulkan {

class Instance;
class Scheduler;

struct StagingBufferRef {
    VideoCore::Buffer* buffer{};
    u64 offset{};
    u64 size{};
    u8* mapped{};
    VideoCore::MemoryType type{};

    void Flush() const noexcept {
        buffer->Flush(offset, size);
    }

    void Invalidate() const noexcept {
        buffer->Invalidate(offset, size);
    }
};

class StagingBufferPool {
public:
    explicit StagingBufferPool(const Instance& instance, Scheduler& scheduler);
    ~StagingBufferPool();

    StagingBufferPool(const StagingBufferPool&) = delete;
    StagingBufferPool& operator=(const StagingBufferPool&) = delete;

    /// Requests size bytes of memory of the given type.
    [[nodiscard]] StagingBufferRef Request(u64 size, VideoCore::MemoryType type, u64 alignment = 0,
                                           bool deferred = false);

    /// Releases a deferred allocation. It becomes reusable once the current tick completes.
    void FreeDeferred(const StagingBufferRef& ref);

    /// Releases idle memory.
    void TickFrame();

private:
    struct Block {
        std::unique_ptr<VideoCore::StreamBuffer> buffer;
        u64 last_used_frame;
    };

    struct Ring {
        std::vector<Block> blocks;
        size_t current = 0;
    };

    struct LargeBuffer {
        std::unique_ptr<VideoCore::Buffer> buffer;
        u64 tick;
        u64 last_used_frame;
        bool held;
    };

    static constexpr size_t NUM_TYPES = 3;

    StagingBufferRef RequestFromRing(Ring& ring, u64 size, u64 alignment,
                                     VideoCore::MemoryType type);
    StagingBufferRef RequestLarge(u64 size, VideoCore::MemoryType type, bool deferred);
    /// gow3: a request over 16 MiB from a big prewarmed ring block, without creating one.
    [[nodiscard]] std::optional<StagingBufferRef> RequestFromBigBlock(Ring& ring, u64 size,
                                                                      u64 alignment,
                                                                      VideoCore::MemoryType type);
    [[nodiscard]] static u64 RingBytes(const Ring& ring);

    void TrimRing(Ring& ring, size_t type, u64 keep, u64 idle_frames);
    void Prewarm();
    void RefreshHostMemory();
    void TrimLarge(std::vector<LargeBuffer>& cache, u64 idle_frames);

    void PublishStats() const;

    const Instance& instance;
    Scheduler& scheduler;

    std::array<Ring, NUM_TYPES> rings;
    u64 keep_blocks = 0; ///< gow3: ring blocks never trimmed
    [[nodiscard]] u64 MaxDeviceBlocks() const;
    u64 keep_device_blocks = 0; ///< gow3: same for the device-local ring
    std::array<std::vector<LargeBuffer>, NUM_TYPES> large_caches;
    u64 frame = 0;
    u64 low_threshold_mb = 0; ///< gow3: free commit (MiB) under which the host rings stop growing
    bool host_low = false;
    bool host_low_logged = false;
    u64 prewarm_blocks = 0;   ///< gow3: ring size filled in scene-free frames (0: off)
    u64 prewarm_block_size = 0; ///< gow3: size of the blocks the prewarm adds (16 MiB: F2 as in 1.3.1)
    u32 last_prewarm_flip = 0;  ///< gow3: scene-free flip of the last big prewarm block
    /// gow3: flip of the last big block released, per ring (one per flip: freeing 1.5 GiB of
    /// them in one call held a frame ~100 ms, 30 s after the level start).
    std::array<u32, NUM_TYPES> last_big_release_flip{};
    bool host_roomy = false;  ///< gow3: free commit leaves room for the host prewarm
    bool prewarm_logged = false;
    bool was_quiet = false;   ///< gow3: the last TickFrame was in a prewarm stretch
};

} // namespace Vulkan
