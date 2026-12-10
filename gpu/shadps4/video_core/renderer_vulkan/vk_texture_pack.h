// SPDX-FileCopyrightText: Copyright 2026 TLG PC port, OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// Ported from tabnul/the-last-guardian-definitive (port/gpu/shadps4/video_core/renderer_vulkan/
// vk_texture_pack.*); its Xbox and keyboard button pictures are left out, the dumper is OWL's.

#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"
#include "video_core/texture_cache/image.h"

namespace VideoCore {
struct ImageViewInfo;
}

namespace Vulkan {

class Instance;
class Scheduler;
class Runtime;
class StagingBufferPool;

/// Host-side texture pack. Pack folders (texpack\<name>\index.txt next to settings.ini) map the
/// XXH3 of a texture's tiled mip 0 in guest memory to a DDS (BC7 colour, BC5 normal maps, BC4
/// single channel) with a full mip chain. Sampled-only bindings of a matching image read the pack
/// image instead; guest memory and the game files stay untouched. Setting texture_pack picks the
/// pack (0 = off); a switch drops the loaded images, which load again on demand on a worker.
/// GOW3_TEXPACK_DUMP=<dir>: every block-compressed texture sampled without a pack entry is written
/// there once as <key>.dds (its own format and mips, from the uploaded image) plus a line in
/// dump-index.txt, the input of owl-tools\texpack\build_pack.py.
class TexturePack {
public:
    TexturePack(const Instance&, Scheduler&, Runtime&, StagingBufferPool&);
    ~TexturePack();

    /// Key of `image` for the pack lookup from mip `base` on (0: never replaced). Killzone clamps
    /// views of textures whose top levels have not streamed in (their memory holds other data):
    /// such views are keyed, dumped and replaced from the first level they may sample.
    static u64 Key(const VideoCore::Image& image, u32 base = 0);

    /// Once per frame: applies the setting and uploads finished loads.
    void Tick();
    /// The pack view for a sampled-only binding, or null (no entry, loading, incompatible view).
    vk::ImageView Sample(VideoCore::Image& image, const VideoCore::ImageViewInfo& info);
    /// Marks the pack image of `image` as in use (a memoized binding skipped Sample).
    void Touch(const VideoCore::Image& image);
    /// Changes when views returned by Sample change (pack switched, new image ready).
    u64 Generation() const {
        return generation;
    }
    /// Whether bindings must go through Sample (a pack is on or textures are being dumped).
    bool Busy() const {
        return active != 0 || !dump_dir.empty();
    }

private:
    struct Entry {
        std::string path;
        int pack = 0;
        u32 width = 0, height = 0;
        enum class State { Unloaded, Loading, Ready, Failed } state = State::Unloaded;
        std::vector<u8> file;
        VideoCore::UniqueImage image;
        u32 levels = 0;
        vk::Format format = vk::Format::eBc7UnormBlock; ///< BC5 for normal maps
        u64 bytes = 0;
        u32 last_used = 0; ///< `now` of the last binding; unused images are freed after a while
        u32 retry_at = 0;  ///< `now` from which an Unloaded entry may load again (no room before)
        std::vector<std::pair<std::pair<bool, vk::ComponentMapping>, vk::UniqueImageView>> views;
    };
    void Switch(int pack);
    void Upload(Entry& entry, bool limited = true);
    void Worker(std::stop_token stop);
    void Evict();
    void Free(Entry& entry);
    void UpdateRoom();
    void Dump(VideoCore::Image& image, u32 base);
    vk::ImageView View(Entry& entry, const VideoCore::Image& image,
                       const VideoCore::ImageViewInfo& info);

    const Instance& instance;
    Scheduler& scheduler;
    Runtime& runtime;
    StagingBufferPool& staging;
    int active = 0;
    int requested = 0; ///< the setting Switch last saw
    u64 generation = 1;
    u64 resident_bytes = 0;
    u64 hits = 0, misses = 0, refused = 0, last_report = 0;
    u64 room = 0;
    u64 no_room = 0, shed = 0;
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    u32 now = 0; ///< seconds since start, updated by Tick
    std::unordered_map<u64, std::shared_ptr<Entry>> entries;

    std::string dump_dir;              ///< GOW3_TEXPACK_DUMP
    std::unordered_set<u64> dumped;    ///< keys written (or found on disk) this run
    u64 dump_count = 0, dump_bytes = 0;

    std::mutex mutex;
    std::condition_variable_any wake;
    std::deque<std::shared_ptr<Entry>> queue, done;
    std::jthread worker;
};

} // namespace Vulkan
