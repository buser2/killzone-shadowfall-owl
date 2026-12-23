// SPDX-FileCopyrightText: Copyright 2026 TLG PC port, OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// Ported from tabnul/the-last-guardian-definitive (vk_texture_pack.cpp): loading, memory room and
// eviction as there; settings, pack folders and the dumper are OWL's.

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <xxhash.h>
#include "gow3_settings.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_platform.h"
#include "video_core/renderer_vulkan/vk_runtime.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/renderer_vulkan/vk_texture_pack.h"
#include "video_core/texture_cache/image_view.h"

#include <vk_mem_alloc.h>

namespace Vulkan {

namespace {

constexpr u64 Budget = 16ull << 30; ///< most video memory pack images ever take
// The pack only uses video memory the game leaves free: it loads up to LoadShare percent of the
// driver's current budget (all memory of the process counted) and frees its least recently used
// images above ShedShare.
constexpr u64 LoadShare = 65, ShedShare = 70;
constexpr u32 RetrySeconds = 5;
constexpr u64 UploadPerFrame = 256ull << 20;
constexpr u32 MaxLevels = 14;
constexpr u32 EvictSeconds = 30;
constexpr u32 DumpMinSize = 128; ///< textures smaller than this on both sides are not dumped

bool IsSrgb(vk::Format format) {
    switch (format) {
    case vk::Format::eBc1RgbSrgbBlock:
    case vk::Format::eBc1RgbaSrgbBlock:
    case vk::Format::eBc2SrgbBlock:
    case vk::Format::eBc3SrgbBlock:
    case vk::Format::eBc7SrgbBlock:
        return true;
    default:
        return false;
    }
}

bool IsColorBc(vk::Format format) {
    switch (format) {
    case vk::Format::eBc1RgbUnormBlock:
    case vk::Format::eBc1RgbaUnormBlock:
    case vk::Format::eBc2UnormBlock:
    case vk::Format::eBc3UnormBlock:
    case vk::Format::eBc7UnormBlock:
        return true;
    default:
        return IsSrgb(format);
    }
}

/// Formats a pack image keeps as the game has them (no sRGB view): BC5 normal maps, BC4 single channel.
bool IsDataBc(vk::Format format) {
    return format == vk::Format::eBc5SnormBlock || format == vk::Format::eBc5UnormBlock ||
           format == vk::Format::eBc4UnormBlock;
}

// DDS with a DX10 header (texconv output): mips packed from level 0.
constexpr size_t DdsHeader = 4 + 124 + 20;
constexpr u32 DxgiBc1Unorm = 71, DxgiBc4Unorm = 80, DxgiBc5Unorm = 83, DxgiBc5Snorm = 84;

/// DXGI format of a block-compressed Vulkan format (dumps), 0 if none. Always the UNORM code: the
/// bits stay as stored, so tools do not convert sRGB (the port picks the sRGB view by the game's format).
u32 Dxgi(vk::Format format) {
    switch (format) {
    case vk::Format::eBc1RgbUnormBlock:
    case vk::Format::eBc1RgbaUnormBlock: return 71;
    case vk::Format::eBc1RgbSrgbBlock:
    case vk::Format::eBc1RgbaSrgbBlock: return 71;
    case vk::Format::eBc2UnormBlock:
    case vk::Format::eBc2SrgbBlock: return 74;
    case vk::Format::eBc3UnormBlock:
    case vk::Format::eBc3SrgbBlock: return 77;
    case vk::Format::eBc4UnormBlock: return 80;
    case vk::Format::eBc4SnormBlock: return 81;
    case vk::Format::eBc5UnormBlock: return 83;
    case vk::Format::eBc5SnormBlock: return 84;
    case vk::Format::eBc7UnormBlock:
    case vk::Format::eBc7SrgbBlock: return 98;
    default: return 0;
    }
}

u32 BlockBytes(vk::Format format) {
    switch (format) {
    case vk::Format::eBc1RgbUnormBlock:
    case vk::Format::eBc1RgbaUnormBlock:
    case vk::Format::eBc1RgbSrgbBlock:
    case vk::Format::eBc1RgbaSrgbBlock:
    case vk::Format::eBc4UnormBlock:
    case vk::Format::eBc4SnormBlock:
        return 8;
    default:
        return 16;
    }
}

/// The DDS header (magic, DDS_HEADER, DDS_HEADER_DXT10) of a 2D block-compressed texture.
std::array<u8, DdsHeader> MakeDdsHeader(u32 width, u32 height, u32 levels, u32 dxgi, u32 mip0) {
    std::array<u32, DdsHeader / 4> h{};
    h[0] = 0x20534444;                                    // "DDS "
    h[1] = 124;                                           // dwSize
    h[2] = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000; // caps, height, width, pixel format, mips, linear size
    h[3] = height;
    h[4] = width;
    h[5] = mip0; // dwPitchOrLinearSize
    h[7] = levels;
    h[19] = 32;         // ddspf.dwSize
    h[20] = 0x4;        // DDPF_FOURCC
    h[21] = 0x30315844; // "DX10"
    h[27] = 0x1000 | 0x8 | (levels > 1 ? 0x400000 : 0); // texture, complex, mipmap
    h[32] = dxgi;
    h[33] = 3; // D3D10_RESOURCE_DIMENSION_TEXTURE2D
    h[35] = 1; // array size
    std::array<u8, DdsHeader> out{};
    std::memcpy(out.data(), h.data(), DdsHeader);
    return out;
}

/// Folder of pack `pack` (1-based, folders under texpack\ sorted by name), or empty.
std::string PackDir(int pack) {
    if (pack <= 0) {
        return {};
    }
    std::filesystem::path root;
    if (const char* env = std::getenv("GOW3_TEXPACK_ROOT"); env && *env) {
        root = env;
    } else if (const char* config = std::getenv("GOW3_CONFIG"); config && *config) {
        root = std::filesystem::path(config).parent_path() / "texpack";
    } else {
        root = "texpack";
    }
    std::error_code ec;
    std::vector<std::filesystem::path> dirs;
    for (const auto& item : std::filesystem::directory_iterator(root, ec)) {
        if (item.is_directory(ec) && std::filesystem::exists(item.path() / "index.txt", ec)) {
            dirs.push_back(item.path());
        }
    }
    std::sort(dirs.begin(), dirs.end());
    if (size_t(pack) > dirs.size()) {
        std::printf("Texture pack: no pack %d in %s (%zu found)\n", pack, root.string().c_str(),
                    dirs.size());
        return {};
    }
    return dirs[pack - 1].string();
}

} // namespace

TexturePack::TexturePack(const Instance& instance_, Scheduler& scheduler_, Runtime& runtime_,
                         StagingBufferPool& staging_)
    : instance{instance_}, scheduler{scheduler_}, runtime{runtime_}, staging{staging_},
      worker{[this](std::stop_token stop) { Worker(stop); }} {
    if (const char* env = std::getenv("GOW3_TEXPACK_DUMP"); env && *env) {
        dump_dir = env;
        std::error_code ec;
        std::filesystem::create_directories(dump_dir, ec);
        std::printf("Texture pack: dumping block-compressed textures to %s\n", dump_dir.c_str());
    }
}

TexturePack::~TexturePack() {
    worker.request_stop();
    wake.notify_all();
}

u64 TexturePack::Key(const VideoCore::Image& image, u32 base) {
    const auto& info = image.info;
    if (!info.props.is_block || info.props.is_volume || info.resources.layers != 1 ||
        info.num_samples > 1 || !info.guest_address ||
        !(IsColorBc(info.pixel_format) || IsDataBc(info.pixel_format))) {
        return 0;
    }
    if (base >= info.resources.levels) {
        return 0;
    }
    const auto& mip = info.mips_layout[base];
    if (mip.size == 0 || mip.offset + mip.size > info.guest_size) {
        return 0;
    }
    const auto* data = reinterpret_cast<const u8*>(info.guest_address) + mip.offset;
    // Level 0 keys match ps4-texturepack-generator's; later levels are seeded with the level.
    return base == 0 ? XXH3_64bits(data, mip.size) : XXH3_64bits_withSeed(data, mip.size, base);
}

void TexturePack::Switch(int pack) {
    scheduler.DeferOperation([old = std::make_shared<decltype(entries)>(std::move(entries))] {});
    entries = {};
    {
        std::scoped_lock lock{mutex};
        queue.clear();
        done.clear();
    }
    resident_bytes = 0;
    hits = misses = refused = no_room = shed = 0;
    room = 0;
    last_report = now;
    active = pack;
    ++generation;
    const std::string dir = PackDir(pack);
    if (dir.empty()) {
        active = 0;
        std::printf("Texture pack: off\n");
        return;
    }
    std::ifstream index{dir + "/index.txt"};
    std::string line;
    while (std::getline(index, line)) {
        unsigned long long key = 0;
        int path_start = 0;
        auto entry = std::make_shared<Entry>();
        // "<key hex> <width> <height> <path>": the path is the rest of the line.
        if (std::sscanf(line.c_str(), "%llx %u %u %n", &key, &entry->width, &entry->height,
                        &path_start) == 3 &&
            path_start > 0 && size_t(path_start) < line.size()) {
            entry->path = dir + "/" + line.substr(path_start);
            if (entry->path.back() == '\r') {
                entry->path.pop_back();
            }
            entry->pack = pack;
            entries.emplace(key, std::move(entry));
        }
    }
    UpdateRoom();
    std::printf("Texture pack: %s, %zu entries, room %llu MB\n", dir.c_str(), entries.size(),
                (unsigned long long)(room >> 20));
}

void TexturePack::UpdateRoom() {
    if (!instance.CanReportMemoryUsage()) {
        const u64 limit = std::min(Budget, instance.GetTotalMemoryBudget() / 3);
        room = limit > resident_bytes ? limit - resident_bytes : 0;
        return;
    }
    // GOW3_TEXPACK_BUDGET_MB=N (tests): as if the driver's budget were N MB.
    static const u64 forced = [] {
        const char* env = std::getenv("GOW3_TEXPACK_BUDGET_MB");
        return env && *env ? std::strtoull(env, nullptr, 10) << 20 : 0;
    }();
    const u64 budget = forced ? forced : instance.GetDeviceMemoryBudgetNow();
    const u64 usage = instance.GetDeviceMemoryUsage();
    const u64 load_limit = budget / 100 * LoadShare, shed_limit = budget / 100 * ShedShare;
    room = std::min(load_limit > usage ? load_limit - usage : 0,
                    Budget > resident_bytes ? Budget - resident_bytes : 0);
    if (usage <= shed_limit) {
        return;
    }
    std::vector<Entry*> ready;
    for (auto& [key, entry] : entries) {
        if (entry->state == Entry::State::Ready) {
            ready.push_back(entry.get());
        }
    }
    std::sort(ready.begin(), ready.end(),
              [](const Entry* a, const Entry* b) { return a->last_used < b->last_used; });
    u64 freed = 0;
    for (Entry* entry : ready) {
        if (freed >= usage - load_limit) {
            break;
        }
        freed += entry->bytes;
        entry->retry_at = now + RetrySeconds;
        Free(*entry);
        ++shed;
    }
    if (freed) {
        ++generation;
    }
}

void TexturePack::Worker(std::stop_token stop) {
    while (!stop.stop_requested()) {
        std::shared_ptr<Entry> entry;
        {
            std::unique_lock lock{mutex};
            wake.wait(lock, stop, [this] { return !queue.empty(); });
            if (queue.empty()) {
                continue;
            }
            entry = std::move(queue.front());
            queue.pop_front();
        }
        std::ifstream file{entry->path, std::ios::binary | std::ios::ate};
        if (file) {
            entry->file.resize(size_t(file.tellg()));
            file.seekg(0);
            file.read(reinterpret_cast<char*>(entry->file.data()), entry->file.size());
        }
        std::scoped_lock lock{mutex};
        done.push_back(std::move(entry));
    }
}

void TexturePack::Tick() {
    const int pack = Gow3Settings::Get().texture_pack.load();
    if (pack != requested) {
        requested = pack; // a missing pack leaves `active` 0 without looking again every frame
        Switch(pack);
    }
    const u32 seconds = u32(std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::steady_clock::now() - start)
                                .count());
    if (seconds != now) {
        now = seconds;
        Evict();
        if (active) {
            UpdateRoom();
        }
    }
    std::deque<std::shared_ptr<Entry>> ready;
    {
        std::scoped_lock lock{mutex};
        u64 bytes = 0;
        while (!done.empty() && bytes < UploadPerFrame) {
            if (done.front()->pack == active) {
                bytes += done.front()->file.size();
                ready.push_back(std::move(done.front()));
            }
            done.pop_front();
        }
    }
    for (auto& entry : ready) {
        Upload(*entry);
    }
    if (!ready.empty()) {
        ++generation;
    }
    if (active && now >= last_report + 60) {
        last_report = now;
        std::printf("Texture pack: %llu sampled from the pack, %llu without entry, %llu refused, "
                    "%llu MB resident, %llu MB room, %llu put off for room, %llu freed for the "
                    "game\n",
                    (unsigned long long)hits, (unsigned long long)misses,
                    (unsigned long long)refused, (unsigned long long)(resident_bytes >> 20),
                    (unsigned long long)(room >> 20), (unsigned long long)no_room,
                    (unsigned long long)shed);
    }
}

void TexturePack::Evict() {
    bool evicted = false;
    for (auto& [key, entry] : entries) {
        if (entry->state != Entry::State::Ready || now - entry->last_used < EvictSeconds) {
            continue;
        }
        Free(*entry);
        evicted = true;
    }
    if (evicted) {
        ++generation;
    }
}

void TexturePack::Free(Entry& entry) {
    scheduler.DeferOperation(
        [old = std::make_shared<std::pair<VideoCore::UniqueImage, decltype(entry.views)>>(
             std::move(entry.image), std::move(entry.views))] {});
    entry.views.clear();
    entry.state = Entry::State::Unloaded;
    resident_bytes -= entry.bytes;
}

void TexturePack::Upload(Entry& entry, bool limited) {
    entry.state = Entry::State::Failed;
    const auto& file = entry.file;
    u32 levels = 1;
    u32 dxgi = 0;
    // texconv writes BC1 with a legacy header (FourCC "DXT1", no DX10 part): data at 128.
    size_t header = DdsHeader;
    if (file.size() > DdsHeader) {
        u32 fourcc = 0;
        std::memcpy(&levels, file.data() + 28, 4);
        std::memcpy(&fourcc, file.data() + 84, 4);
        if (fourcc == 0x31545844) { // "DXT1"
            dxgi = DxgiBc1Unorm;
            header = 128;
        } else {
            std::memcpy(&dxgi, file.data() + 128, 4);
        }
    }
    // BC1 packs (built from BC1 game textures) take half the memory of BC7.
    entry.format = dxgi == DxgiBc5Snorm   ? vk::Format::eBc5SnormBlock
                   : dxgi == DxgiBc5Unorm ? vk::Format::eBc5UnormBlock
                   : dxgi == DxgiBc4Unorm ? vk::Format::eBc4UnormBlock
                   : dxgi == DxgiBc1Unorm ? vk::Format::eBc1RgbaUnormBlock
                                          : vk::Format::eBc7UnormBlock;
    const u32 block_bytes = BlockBytes(entry.format);
    levels = std::clamp(levels, 1u, MaxLevels);
    std::array<vk::BufferImageCopy, MaxLevels> copies{};
    u64 total = 0;
    for (u32 m = 0; m < levels; ++m) {
        const u32 w = std::max(entry.width >> m, 1u), h = std::max(entry.height >> m, 1u);
        copies[m] = {.bufferOffset = total,
                     .imageSubresource = {vk::ImageAspectFlagBits::eColor, m, 0, 1},
                     .imageExtent = {w, h, 1}};
        total += u64((w + 3) / 4) * ((h + 3) / 4) * block_bytes;
    }
    if (file.size() < header + total) {
        std::printf("Texture pack: cannot load %s\n", entry.path.c_str());
        entry.file = {};
        return;
    }
    if (limited && total > room) {
        entry.file = {};
        entry.state = Entry::State::Unloaded;
        entry.retry_at = now + RetrySeconds;
        ++no_room;
        return;
    }
    entry.image = VideoCore::UniqueImage(instance.GetDevice(), instance.GetAllocator());
    entry.image.Create(vk::ImageCreateInfo{
        .flags = vk::ImageCreateFlagBits::eMutableFormat,
        .imageType = vk::ImageType::e2D,
        .format = entry.format,
        .extent = {entry.width, entry.height, 1},
        .mipLevels = levels,
        .arrayLayers = 1,
        .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst,
    });
    const auto buffer = staging.Request(total, VideoCore::MemoryType::HostUncached);
    std::memcpy(buffer.mapped, file.data() + header, total);
    buffer.Flush();
    for (u32 m = 0; m < levels; ++m) {
        copies[m].bufferOffset += buffer.offset;
    }
    scheduler.EndRendering();
    scheduler.Record([image = vk::Image(entry.image), src = buffer.buffer->Handle(), copies,
                      levels](vk::CommandBuffer cmd) {
        const vk::ImageSubresourceRange range{vk::ImageAspectFlagBits::eColor, 0, levels, 0, 1};
        vk::ImageMemoryBarrier2 barrier{
            .srcStageMask = vk::PipelineStageFlagBits2::eNone,
            .dstStageMask = vk::PipelineStageFlagBits2::eCopy,
            .dstAccessMask = vk::AccessFlagBits2::eTransferWrite,
            .oldLayout = vk::ImageLayout::eUndefined,
            .newLayout = vk::ImageLayout::eTransferDstOptimal,
            .image = image,
            .subresourceRange = range,
        };
        cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
        cmd.copyBufferToImage(src, image, vk::ImageLayout::eTransferDstOptimal, levels,
                              copies.data());
        barrier.srcStageMask = vk::PipelineStageFlagBits2::eCopy;
        barrier.srcAccessMask = vk::AccessFlagBits2::eTransferWrite;
        barrier.dstStageMask = vk::PipelineStageFlagBits2::eAllCommands;
        barrier.dstAccessMask = vk::AccessFlagBits2::eShaderRead;
        barrier.oldLayout = vk::ImageLayout::eTransferDstOptimal;
        barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
        cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
    });
    entry.levels = levels;
    entry.bytes = total;
    entry.last_used = now;
    entry.file = {};
    entry.state = Entry::State::Ready;
    resident_bytes += total;
    if (limited) {
        room -= total;
    }
    static const bool log = std::getenv("GOW3_TEXPACK_LOG");
    if (log) {
        std::printf("Texture pack: loaded %s\n", entry.path.c_str());
    }
}

void TexturePack::Dump(VideoCore::Image& image, u32 base) {
    const auto& info = image.info;
    const u32 width = std::max(info.size.width >> base, 1u),
              height = std::max(info.size.height >> base, 1u);
    const u32 dxgi = Dxgi(info.pixel_format);
    if (!dxgi || (width < DumpMinSize && height < DumpMinSize) || image.host_mip_base != 0 ||
        True(image.flags & VideoCore::ImageFlagBits::GpuModified) ||
        !dumped.insert(image.pack_key).second) {
        return;
    }
    char name[32];
    std::snprintf(name, sizeof(name), "%016llx.dds", (unsigned long long)image.pack_key);
    const std::string path = dump_dir + "/" + name;
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        return; // an earlier run wrote it
    }
    const u32 levels = std::clamp(info.resources.levels - base, 1u, MaxLevels);
    const u32 block_bytes = BlockBytes(info.pixel_format);
    std::array<vk::BufferImageCopy, MaxLevels> copies{};
    u64 total = 0;
    for (u32 m = 0; m < levels; ++m) {
        const u32 w = std::max(width >> m, 1u), h = std::max(height >> m, 1u);
        copies[m] = {.bufferOffset = total,
                     .imageSubresource = {vk::ImageAspectFlagBits::eColor, base + m, 0, 1},
                     .imageExtent = {w, h, 1}};
        total += u64((w + 3) / 4) * ((h + 3) / 4) * block_bytes;
    }
    // A buffer of its own: read on the CPU once the GPU has run this frame's copy.
    const VkBufferCreateInfo buffer_ci{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                       .size = total,
                                       .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    const VmaAllocationCreateInfo alloc_ci{
        .flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO};
    VkBuffer buffer{};
    VmaAllocation allocation{};
    VmaAllocationInfo alloc_info{};
    if (vmaCreateBuffer(instance.GetAllocator(), &buffer_ci, &alloc_ci, &buffer, &allocation,
                        &alloc_info) != VK_SUCCESS) {
        return;
    }
    scheduler.EndRendering();
    runtime.Transit(&image, vk::ImageLayout::eTransferSrcOptimal, vk::PipelineStageFlagBits2::eCopy,
                    vk::AccessFlagBits2::eTransferRead);
    runtime.FlushBarriers();
    scheduler.Record([src = image.GetImage(), dst = vk::Buffer(buffer), copies,
                      levels](vk::CommandBuffer cmd) {
        cmd.copyImageToBuffer(src, vk::ImageLayout::eTransferSrcOptimal, dst, levels,
                              copies.data());
    });
    const u32 mip0 = u32(((width + 3) / 4) * ((height + 3) / 4) * block_bytes);
    const auto header = MakeDdsHeader(width, height, levels, dxgi, mip0);
    char line[160];
    std::snprintf(line, sizeof(line), "%016llx %u %u %d %u %s %u\n",
                  (unsigned long long)image.pack_key, width, height, int(info.pixel_format),
                  levels, name, base);
    scheduler.DeferOperation([allocator = instance.GetAllocator(), buffer, allocation,
                              mapped = static_cast<const u8*>(alloc_info.pMappedData), total,
                              header, path, index = dump_dir + "/dump-index.txt",
                              entry = std::string(line)] {
        vmaInvalidateAllocation(allocator, allocation, 0, total);
        if (FILE* file = std::fopen(path.c_str(), "wb")) {
            std::fwrite(header.data(), 1, header.size(), file);
            std::fwrite(mapped, 1, total, file);
            std::fclose(file);
            if (FILE* list = std::fopen(index.c_str(), "a")) {
                std::fputs(entry.c_str(), list);
                std::fclose(list);
            }
        }
        vmaDestroyBuffer(allocator, buffer, allocation);
    });
    ++dump_count;
    dump_bytes += total;
    if ((dump_count & 255) == 1) {
        std::printf("Texture pack: %llu textures dumped (%llu MB)\n",
                    (unsigned long long)dump_count, (unsigned long long)(dump_bytes >> 20));
    }
}

vk::ImageView TexturePack::Sample(VideoCore::Image& image, const VideoCore::ImageViewInfo& info) {
    if (!Busy()) {
        return {};
    }
    // The first level the view may sample (min_lod in 1/256 levels).
    const u32 base = std::min(info.min_lod >> 8, image.info.resources.levels - 1);
    if (image.pack_key == ~0ull || image.pack_base != base) {
        image.pack_key = Key(image, base); // guest memory holds the uploaded data (refreshed before)
        image.pack_base = base;
    }
    if (!image.pack_key) {
        return {};
    }
    const auto it = entries.find(image.pack_key);
    if (it == entries.end()) {
        if (!dump_dir.empty()) {
            Dump(image, base);
        }
        if (!active) {
            return {};
        }
        ++misses;
        static const bool log = std::getenv("GOW3_TEXPACK_LOG");
        static std::unordered_set<u64> logged;
        if (log && image.info.size.width >= 256 && logged.insert(image.pack_key).second) {
            std::printf("Texture pack: miss %016llx %ux%u format %d bytes %u\n",
                        (unsigned long long)image.pack_key, image.info.size.width,
                        image.info.size.height, int(image.info.pixel_format),
                        image.info.mips_layout[0].size);
        }
        return {};
    }
    Entry& entry = *it->second;
    entry.last_used = now;
    if (entry.state == Entry::State::Unloaded && room > 0 && now >= entry.retry_at) {
        entry.state = Entry::State::Loading;
        std::scoped_lock lock{mutex};
        queue.push_back(it->second);
        wake.notify_one();
    }
    return View(entry, image, info);
}

vk::ImageView TexturePack::View(Entry& entry, const VideoCore::Image& image,
                                const VideoCore::ImageViewInfo& info) {
    // Whole-texture 2D views only: a partial mip range has no pack counterpart. A view clamped to
    // LOD >= n was keyed from level n, whose data the pack image holds from its own level 0, so
    // the pack view samples all of its levels without the clamp.
    if (entry.state != Entry::State::Ready || info.type != AmdGpu::ImageType::Color2D ||
        info.range.base.level != 0 || info.range.extent.levels < image.info.resources.levels ||
        (IsDataBc(entry.format) ? info.format != entry.format : !IsColorBc(info.format))) {
        if (entry.state == Entry::State::Ready) {
            ++refused;
            static const bool log = std::getenv("GOW3_TEXPACK_LOG");
            static u32 logged = 0;
            if (log && logged < 40) {
                ++logged;
                std::printf("Texture pack: refused %ux%u view type %d levels %u+%u of %u min_lod %u "
                            "format %d (image %d)\n",
                            image.info.size.width, image.info.size.height, int(info.type),
                            info.range.base.level, info.range.extent.levels,
                            image.info.resources.levels, info.min_lod, int(info.format),
                            int(image.info.pixel_format));
            }
        }
        return {};
    }
    ++hits;
    auto mapping = info.mapping;
    if (info.format == vk::Format::eBc1RgbUnormBlock ||
        info.format == vk::Format::eBc1RgbSrgbBlock) {
        mapping.a = vk::ComponentSwizzle::eOne;
    }
    static const bool tint = std::getenv("GOW3_TEXPACK_TINT"); // debug: R and B swapped
    if (tint && !IsDataBc(entry.format)) {
        std::swap(mapping.r, mapping.b);
    }
    const auto key = std::make_pair(IsSrgb(info.format), mapping);
    for (const auto& [view_key, view] : entry.views) {
        if (view_key == key) {
            return *view;
        }
    }
    auto view = Check(instance.GetDevice().createImageViewUnique({
        .image = entry.image,
        .viewType = vk::ImageViewType::e2D,
        .format = IsDataBc(entry.format) ? entry.format
                  : entry.format == vk::Format::eBc1RgbaUnormBlock
                      ? (key.first ? vk::Format::eBc1RgbaSrgbBlock : vk::Format::eBc1RgbaUnormBlock)
                  : key.first ? vk::Format::eBc7SrgbBlock
                              : vk::Format::eBc7UnormBlock,
        .components = mapping,
        .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, entry.levels, 0, 1},
    }));
    const vk::ImageView result = *view;
    entry.views.emplace_back(key, std::move(view));
    return result;
}

void TexturePack::Touch(const VideoCore::Image& image) {
    if (const auto it = entries.find(image.pack_key); it != entries.end()) {
        it->second->last_used = now;
    }
}

} // namespace Vulkan
