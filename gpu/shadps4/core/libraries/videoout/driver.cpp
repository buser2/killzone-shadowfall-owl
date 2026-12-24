// SPDX-FileCopyrightText: Copyright 2025-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <vector>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif
#ifndef _WIN32
#include <sys/resource.h>
#endif
#include "common/assert.h"
#include "gow3_toggles.h"
#include "video_core/renderer_vulkan/vk_low_latency.h"
#include "gow3_pacing.h"
#include "gow3_settings.h"
#include "gow3_frame_gen_live.h"
#include "gow3_graphics.h"
#include "video_core/renderer_vulkan/vk_frame_capture.h"
#include "video_core/renderer_vulkan/vk_pending_draws.h"
#include "common/debug.h"
#include "common/thread.h"
#include "core/debug_state.h"
#include "core/emulator_settings.h"
#include "core/libraries/kernel/time.h"
#include "core/libraries/videoout/driver.h"
#include "core/libraries/videoout/videoout_error.h"
#include "imgui/renderer/imgui_core.h"
#include "video_core/amdgpu/liverpool.h"
#include "video_core/renderer_vulkan/vk_presenter.h"
#include "video_core/renderer_vulkan/vk_rasterizer.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_wait_diagnostics.h"

extern std::unique_ptr<Vulkan::Presenter> presenter;
extern std::unique_ptr<AmdGpu::Liverpool> liverpool;
extern "C" uint64_t runtime_file_bytes_read(void); // src/runtime_file.c

namespace Vulkan {
extern std::atomic<u64> g_gow3_compile_ns;
extern std::atomic<u32> g_gow3_compiles;
extern std::atomic<u64> g_gow3_capture_ns, g_gow3_async_ns, g_gow3_compile_wait_ns;
extern std::atomic<u64> g_gow3_snapshot_ns, g_gow3_guest_wait_ns;
extern std::atomic<u32> g_gow3_pending_draws;
} // namespace Vulkan

namespace Libraries::VideoOut {

constexpr static bool Is32BppPixelFormat(PixelFormat format) {
    switch (format) {
    case PixelFormat::A8R8G8B8Srgb:
    case PixelFormat::A8B8G8R8Srgb:
    case PixelFormat::A2R10G10B10:
    case PixelFormat::A2R10G10B10Srgb:
    case PixelFormat::A2R10G10B10Bt2020Pq:
        return true;
    default:
        return false;
    }
}

constexpr u32 PixelFormatBpp(PixelFormat pixel_format) {
    switch (pixel_format) {
    case PixelFormat::A16R16G16B16Float:
        return 8;
    default:
        return 4;
    }
}

VideoOutDriver::VideoOutDriver(u32 width, u32 height) {
    main_port.resolution.full_width = width;
    main_port.resolution.full_height = height;
    main_port.resolution.pane_width = width;
    main_port.resolution.pane_height = height;
    const char* separate = std::getenv("GOW3_PRESENT_THREAD");
    separate_swap = !(separate && separate[0] == '0');
    if (separate_swap) {
        swap_thread = std::jthread([&](std::stop_token token) { SwapThread(token); });
    }
    present_thread = std::jthread([&](std::stop_token token) { PresentThread(token); });
}

void VideoOutDriver::RunPresenter(std::function<void()> work, bool if_idle) {
    if (!separate_swap) {
        work();
        return;
    }
    {
        std::scoped_lock lock{swap_mutex};
        if (if_idle && (swap_busy || !swap_queue.empty())) {
            return; // a redraw of the last frame is pointless while frames are queued
        }
        swap_queue.push_back(std::move(work));
    }
    swap_cv.notify_one();
}

void VideoOutDriver::SwapThread(std::stop_token token) {
    Common::SetCurrentThreadName("gow3:Present");
    while (true) {
        std::function<void()> work;
        {
            std::unique_lock lock{swap_mutex};
            swap_busy = false;
            if (!swap_cv.wait(lock, token, [this] { return !swap_queue.empty(); })) {
                return;
            }
            work = std::move(swap_queue.front());
            swap_queue.pop_front();
            swap_busy = true;
        }
        work();
    }
}

VideoOutDriver::~VideoOutDriver() = default;

int VideoOutDriver::Open(const ServiceThreadParams* params) {
    if (main_port.is_open) {
        return ORBIS_VIDEO_OUT_ERROR_RESOURCE_BUSY;
    }
    main_port.is_open = true;
    liverpool->SetVoPort(&main_port);
    return 1;
}

void VideoOutDriver::Close(s32 handle) {
    std::scoped_lock lock{mutex};

    // Mark as closed
    main_port.is_open = false;
    main_port.flip_rate = 0;
    main_port.prev_index = -1;

    // Clear port information
    std::memset(main_port.buffer_labels.data(), 0, sizeof(main_port.buffer_labels));
    std::memset(main_port.groups.data(), 0, sizeof(main_port.groups));
    std::memset(&main_port.vblank_status, 0, sizeof(main_port.vblank_status));
    main_port.flip_status = FlipStatus{};

    // Re-initialize buffers
    std::memset(main_port.buffer_slots.data(), 0, sizeof(main_port.buffer_slots));
    for (auto& buffer : main_port.buffer_slots) {
        buffer.group_index = -1;
    }

    // Clear events
    for (auto event : main_port.flip_events) {
        auto equeue = Kernel::GetEqueue(event);
        if (equeue != nullptr) {
            equeue->RemoveEvent(static_cast<u64>(OrbisVideoOutInternalEventId::Flip),
                                Kernel::OrbisKernelEvent::Filter::VideoOut);
        }
    }
    main_port.flip_events.clear();
    for (auto event : main_port.vblank_events) {
        auto equeue = Kernel::GetEqueue(event);
        if (equeue != nullptr) {
            equeue->RemoveEvent(static_cast<u64>(OrbisVideoOutInternalEventId::Vblank),
                                Kernel::OrbisKernelEvent::Filter::VideoOut);
        }
    }
    main_port.vblank_events.clear();
}

VideoOutPort* VideoOutDriver::GetPort(int handle) {
    if (handle != 1) [[unlikely]] {
        return nullptr;
    }
    return &main_port;
}

int VideoOutDriver::RegisterBuffers(VideoOutPort* port, s32 startIndex, void* const* addresses,
                                    s32 bufferNum, const BufferAttribute* attribute) {
    const s32 group_index = port->FindFreeGroup();
    if (group_index >= MaxDisplayBufferGroups) {
        return ORBIS_VIDEO_OUT_ERROR_NO_EMPTY_SLOT;
    }

    if (startIndex + bufferNum > MaxDisplayBuffers || startIndex > MaxDisplayBuffers ||
        bufferNum > MaxDisplayBuffers) {
        LOG_ERROR(Lib_VideoOut,
                  "Attempted to register too many buffers startIndex = {}, bufferNum = {}",
                  startIndex, bufferNum);
        return ORBIS_VIDEO_OUT_ERROR_INVALID_VALUE;
    }

    const s32 end_index = startIndex + bufferNum;
    if (bufferNum > 0 &&
        std::any_of(port->buffer_slots.begin() + startIndex, port->buffer_slots.begin() + end_index,
                    [](auto& buffer) { return buffer.group_index != -1; })) {
        return ORBIS_VIDEO_OUT_ERROR_SLOT_OCCUPIED;
    }

    if (attribute->reserved0 != 0 || attribute->reserved1 != 0) {
        LOG_ERROR(Lib_VideoOut, "Invalid reserved members");
        return ORBIS_VIDEO_OUT_ERROR_INVALID_VALUE;
    }
    if (attribute->aspect_ratio != 0) {
        LOG_ERROR(Lib_VideoOut, "Invalid aspect ratio = {}", attribute->aspect_ratio);
        return ORBIS_VIDEO_OUT_ERROR_INVALID_ASPECT_RATIO;
    }
    if (attribute->width > attribute->pitch_in_pixel) {
        LOG_ERROR(Lib_VideoOut, "Buffer width {} is larger than pitch {}", attribute->width,
                  attribute->pitch_in_pixel);
        return ORBIS_VIDEO_OUT_ERROR_INVALID_PITCH;
    }
    if (attribute->tiling_mode < TilingMode::Tile || attribute->tiling_mode > TilingMode::Linear) {
        LOG_ERROR(Lib_VideoOut, "Invalid tilingMode = {}",
                  static_cast<u32>(attribute->tiling_mode));
        return ORBIS_VIDEO_OUT_ERROR_INVALID_TILING_MODE;
    }

    LOG_INFO(Lib_VideoOut,
             "startIndex = {}, bufferNum = {}, pixelFormat = {}, aspectRatio = {}, "
             "tilingMode = {}, width = {}, height = {}, pitchInPixel = {}, option = {:#x}",
             startIndex, bufferNum, GetPixelFormatString(attribute->pixel_format),
             attribute->aspect_ratio, static_cast<u32>(attribute->tiling_mode), attribute->width,
             attribute->height, attribute->pitch_in_pixel, attribute->option);

    auto& group = port->groups[group_index];
    std::memcpy(&group.attrib, attribute, sizeof(BufferAttribute));
    group.is_occupied = true;

    for (u32 i = 0; i < bufferNum; i++) {
        const uintptr_t address = reinterpret_cast<uintptr_t>(addresses[i]);
        port->buffer_slots[startIndex + i] = VideoOutBuffer{
            .group_index = group_index,
            .address_left = address,
            .address_right = 0,
        };
        Vulkan::FrameCapture::AddDisplayBuffer(address);

        // Reset flip label also when registering buffer
        port->buffer_labels[startIndex + i] = 0;
        port->SignalVoLabel();

        presenter->RegisterVideoOutSurface(group, address);
        LOG_INFO(Lib_VideoOut, "buffers[{}] = {:#x}", i + startIndex, address);
    }

    return group_index;
}

int VideoOutDriver::UnregisterBuffers(VideoOutPort* port, s32 attributeIndex) {
    if (attributeIndex >= MaxDisplayBufferGroups || !port->groups[attributeIndex].is_occupied) {
        LOG_ERROR(Lib_VideoOut, "Invalid attribute index {}", attributeIndex);
        return ORBIS_VIDEO_OUT_ERROR_INVALID_VALUE;
    }

    auto& group = port->groups[attributeIndex];
    group.is_occupied = false;

    for (auto& buffer : port->buffer_slots) {
        if (buffer.group_index != attributeIndex) {
            continue;
        }
        buffer.group_index = -1;
    }

    return ORBIS_OK;
}

int VideoOutDriver::ChangeBufferAttribute(VideoOutPort* port, s32 attributeIndex,
                                          const BufferAttribute* attribute) {
    if (attributeIndex >= MaxDisplayBufferGroups || !port->groups[attributeIndex].is_occupied) {
        LOG_ERROR(Lib_VideoOut, "Invalid attribute index {}", attributeIndex);
        return ORBIS_VIDEO_OUT_ERROR_INVALID_VALUE;
    }

    if (attribute->reserved0 != 0 || attribute->reserved1 != 0) {
        LOG_ERROR(Lib_VideoOut, "Invalid reserved members");
        return ORBIS_VIDEO_OUT_ERROR_INVALID_VALUE;
    }
    if (attribute->aspect_ratio != 0) {
        LOG_ERROR(Lib_VideoOut, "Invalid aspect ratio = {}", attribute->aspect_ratio);
        return ORBIS_VIDEO_OUT_ERROR_INVALID_ASPECT_RATIO;
    }
    if (attribute->width > attribute->pitch_in_pixel) {
        LOG_ERROR(Lib_VideoOut, "Buffer width {} is larger than pitch {}", attribute->width,
                  attribute->pitch_in_pixel);
        return ORBIS_VIDEO_OUT_ERROR_INVALID_PITCH;
    }
    if (attribute->tiling_mode < TilingMode::Tile || attribute->tiling_mode > TilingMode::Linear) {
        LOG_ERROR(Lib_VideoOut, "Invalid tilingMode = {}",
                  static_cast<u32>(attribute->tiling_mode));
        return ORBIS_VIDEO_OUT_ERROR_INVALID_TILING_MODE;
    }

    LOG_INFO(Lib_VideoOut,
             "attributeIndex = {}, pixelFormat = {}, aspectRatio = {}, "
             "tilingMode = {}, width = {}, height = {}, pitchInPixel = {}, option = {:#x}",
             attributeIndex, GetPixelFormatString(attribute->pixel_format), attribute->aspect_ratio,
             static_cast<u32>(attribute->tiling_mode), attribute->width, attribute->height,
             attribute->pitch_in_pixel, attribute->option);

    std::unique_lock lock{port->port_mutex};
    std::memcpy(&port->groups[attributeIndex].attrib, attribute, sizeof(BufferAttribute));
    return 0;
}

void VideoOutDriver::Flip(const Request& req) {
    // Update HDR status before presenting, then present the frame (gow3: on the swap thread).
    RunPresenter([this, frame = req.frame, hdr = req.port->is_hdr, id = req.latency_id,
                  present = req.present] {
        if (!present) {
            presenter->Discard(frame);
            return;
        }
        presenter->SetHDR(hdr);
        Vulkan::LowLatency::SetNextPresentId(id);
        presenter->Present(frame);
    });
    Vulkan::gow3_flip_count.fetch_add(1, std::memory_order_relaxed);
    Vulkan::FrameCapture::OnFlip(req.index >= 0 ? req.port->buffer_slots[req.index].address_left
                                                : 0);

    // gow3: GOW3_FRAME_STATS=1 prints flip rate and frame time spread every 5 seconds.
    static const bool frame_stats = EmulatorSettingsImpl::Flag("GOW3_FRAME_STATS", false);
    if (frame_stats) {
        using Clock = std::chrono::steady_clock;
        static Clock::time_point window_start = Clock::now(), last = window_start;
        static u32 frames;
        static double worst_ms;
        const auto now = Clock::now();
        const double frame_ms = std::chrono::duration<double, std::milli>(now - last).count();
        worst_ms = std::max(worst_ms, frame_ms);
        static std::vector<double> intervals;
        intervals.push_back(frame_ms);
        last = now;
        // Stall diagnostics: what happened during a long frame.
        static u64 last_gpu_ns, last_images, last_image_bytes, last_buffer_bytes;
        static u64 last_t[6], last_minflt, last_sigf, last_pc, last_pp, last_rc, last_rp;
        const u64 pc = Gow3Stats::protect_calls.load(), pp = Gow3Stats::protect_pages.load(),
                  rc = Gow3Stats::protect_revoke_calls.load(), rp = Gow3Stats::protect_revoke_pages.load();
        const u64 minflt = Gow3Stats::gpu_minor_faults.load(), sigf = Gow3Stats::gpu_signal_faults.load();
        static u64 last_copy_cpu, last_copy_sys, last_copy_flt;
        const u64 copy_cpu = Gow3Stats::t_copy_cpu.load(), copy_sys = Gow3Stats::copy_sys_us.load(),
                  copy_flt = Gow3Stats::copy_minflt.load();
        static u64 last_proc_flt, last_copy_ns, last_copy_bytes, last_rf, last_trf, last_twf;
        const u64 rf = Gow3Stats::read_faults.load(), trf = Gow3Stats::t_read_faults.load(),
                  twf = Gow3Stats::t_write_faults.load();
        // gow3: every frame over 40 ms after the first, at most 10 per 5 s window.
        static bool primed = false;
        static u32 stalls_shown = 0;
        const bool stall = primed && frame_ms > 40.0 && stalls_shown < 10;
        stalls_shown += stall;
        primed = true;
        // Waits and work inside the long frame (window counters are reset every 5 s, so the
        // previous values are reset with them).
        static u64 last_wait[7];
        const u64 wait_now[7] = {Gow3Stats::t_readback_wait.load(), Gow3Stats::tick_wait_ns.load(),
                                 Gow3Stats::sync_recording_ns.load(), Gow3Stats::host_copies_wait_ns.load(),
                                 u64(Vulkan::g_gow3_compile_ns.load()), u64(Vulkan::g_gow3_compiles.load()),
                                 Gow3Stats::t_gc.load()};
        if (stall) {
            std::printf("Stall: %.1f ms frame; waits: readback %.1f ms, GPU ticks %.1f ms, "
                        "recorder %.1f ms, host copies %.1f ms; %llu compiles %.1f ms; GC %.1f ms\n",
                        frame_ms, (wait_now[0] - last_wait[0]) / 1e6, (wait_now[1] - last_wait[1]) / 1e6,
                        (wait_now[2] - last_wait[2]) / 1e6, (wait_now[3] - last_wait[3]) / 1e6,
                        static_cast<unsigned long long>(wait_now[5] - last_wait[5]),
                        (wait_now[4] - last_wait[4]) / 1e6, (wait_now[6] - last_wait[6]) / 1e6);
        }
        std::copy(std::begin(wait_now), std::end(wait_now), std::begin(last_wait));
        if (stall) {
            std::printf("       fault handlers: %llu read faults %.1f ms, write faults %.1f ms\n",
                        static_cast<unsigned long long>(rf - last_rf), (trf - last_trf) / 1e6,
                        (twf - last_twf) / 1e6);
        }
        last_rf = rf;
        last_trf = trf;
        last_twf = twf;
        // Killzone's stream copies (vk_shader_hle.cpp) done on the GPU command thread meanwhile.
        static u64 last_sc, last_sb, last_si, last_sm;
        const u64 sc = Gow3Stats::stream_copies.load(), sb = Gow3Stats::stream_bytes.load(),
                  si = Gow3Stats::t_stream_invalidate.load(), sm = Gow3Stats::t_stream_move.load();
        if (stall) {
            std::printf("       stream copies %llu, %.1f MB: invalidate %.1f ms, move %.1f ms, "
                        "longest %.1f ms\n",
                        static_cast<unsigned long long>(sc - last_sc), (sb - last_sb) / 1e6,
                        (si - last_si) / 1e6, (sm - last_sm) / 1e6,
                        Gow3Stats::stream_worst_ns.load() / 1e6);
        }
        static u64 last_stc, last_stb;
        const u64 stc = Gow3Stats::staging_created.load(), stb = Gow3Stats::staging_created_bytes.load();
        if (stall && stc != last_stc) {
            std::printf("       staging buffers created %llu, %.0f MB\n",
                        static_cast<unsigned long long>(stc - last_stc), (stb - last_stb) / 1e6);
        }
        last_stc = stc;
        last_stb = stb;
        // The longest copy counts from one frame to the next (the GPU thread raises it).
        Gow3Stats::stream_worst_ns.store(0, std::memory_order_relaxed);
        last_sc = sc;
        last_sb = sb;
        last_si = si;
        last_sm = sm;
        const u64 copy_ns = Gow3Stats::t_copy.load(), copy_bytes = Gow3Stats::copy_bytes.load();
        u64 proc_flt = 0;
#ifndef _WIN32
        if (rusage usage{}; getrusage(RUSAGE_SELF, &usage) == 0) {
            proc_flt = usage.ru_minflt;
        }
#endif
        const u64 t_now[6] = {Gow3Stats::t_resident.load(), Gow3Stats::t_protect.load(),
                              Gow3Stats::t_image_create.load(), Gow3Stats::t_refresh.load(),
                              Gow3Stats::t_staging.load(), Gow3Stats::t_host_wait.load()};
        static u64 last_draws, last_dispatches, last_subs, last_sys, last_user, last_invol, last_vol;
        const u64 draws = Gow3Stats::draws.load(), dispatches = Gow3Stats::dispatches.load(),
                  subs = Gow3Stats::submissions.load(), sys_us = Gow3Stats::gpu_sys_us.load(),
                  user_us = Gow3Stats::gpu_user_us.load(), invol = Gow3Stats::gpu_invol_switches.load(),
                  vol = Gow3Stats::gpu_vol_switches.load();
        u64 gpu_ns = 0;
#ifdef _WIN32
        // gow3: Windows has no per-thread clock id; the thread's user + kernel time instead.
        static HANDLE gpu_thread = nullptr;
        if (!gpu_thread) {
            if (const unsigned long id = Gow3Stats::gpu_thread_id.load()) {
                gpu_thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, id);
            }
        }
        if (FILETIME created, exited, kernel, user;
            gpu_thread && GetThreadTimes(gpu_thread, &created, &exited, &kernel, &user)) {
            const auto ns = [](const FILETIME& t) {
                return ((u64(t.dwHighDateTime) << 32) | t.dwLowDateTime) * 100;
            };
            gpu_ns = ns(kernel) + ns(user);
        }
#else
        if (const int clock = Gow3Stats::gpu_thread_clock.load(); clock != -1) {
            timespec ts{};
            clock_gettime(static_cast<clockid_t>(clock), &ts);
            gpu_ns = u64(ts.tv_sec) * 1000000000ull + u64(ts.tv_nsec);
        }
#endif
        const u64 images = Gow3Stats::images_registered.load();
        const u64 image_bytes = Gow3Stats::image_upload_bytes.load();
        const u64 buffer_bytes = Gow3Stats::buffer_upload_bytes.load();
        if (stall) {
            std::printf("       GPU thread on CPU %.1f ms; %llu images registered, "
                        "%.1f MB image uploads, %.1f MB buffer uploads\n",
                        (gpu_ns - last_gpu_ns) / 1e6,
                        static_cast<unsigned long long>(images - last_images),
                        (image_bytes - last_image_bytes) / 1e6,
                        (buffer_bytes - last_buffer_bytes) / 1e6);
            std::printf("       %llu draws, %llu dispatches, %llu submissions; GPU thread user %.1f ms, "
                        "kernel %.1f ms, %llu preempted, %llu waits\n",
                        static_cast<unsigned long long>(draws - last_draws),
                        static_cast<unsigned long long>(dispatches - last_dispatches),
                        static_cast<unsigned long long>(subs - last_subs), (user_us - last_user) / 1e3,
                        (sys_us - last_sys) / 1e3, static_cast<unsigned long long>(invol - last_invol),
                        static_cast<unsigned long long>(vol - last_vol));
        }
        if (stall) {
            std::printf("       ms in: resident %.1f, protect %.1f, image create %.1f, "
                        "image refresh %.1f, staging %.1f, waiting for host copies %.1f\n",
                        (t_now[0] - last_t[0]) / 1e6, (t_now[1] - last_t[1]) / 1e6,
                        (t_now[2] - last_t[2]) / 1e6, (t_now[3] - last_t[3]) / 1e6,
                        (t_now[4] - last_t[4]) / 1e6, (t_now[5] - last_t[5]) / 1e6);
            std::printf("       GPU thread page faults %llu (process %llu), protection faults %llu; "
                        "protect calls %llu (%llu pages), of which write-revoking %llu (%llu pages)\n",
                        static_cast<unsigned long long>(minflt - last_minflt),
                        static_cast<unsigned long long>(proc_flt - last_proc_flt),
                        static_cast<unsigned long long>(sigf - last_sigf),
                        static_cast<unsigned long long>(pc - last_pc),
                        static_cast<unsigned long long>(pp - last_pp),
                        static_cast<unsigned long long>(rc - last_rc),
                        static_cast<unsigned long long>(rp - last_rp));
        }
        last_pc = pc;
        last_pp = pp;
        last_rc = rc;
        last_rp = rp;
        last_minflt = minflt;
        if (stall && copy_ns > last_copy_ns) {
            std::printf("       guest copies %.1f MB in %.1f thread-ms, %.1f ms on CPU (kernel %.1f ms, "
                        "%llu page faults in large copies) (%.2f GB/s per thread)\n",
                        (copy_bytes - last_copy_bytes) / 1e6, (copy_ns - last_copy_ns) / 1e6,
                        (copy_cpu - last_copy_cpu) / 1e6, (copy_sys - last_copy_sys) / 1e3,
                        static_cast<unsigned long long>(copy_flt - last_copy_flt),
                        double(copy_bytes - last_copy_bytes) / double(copy_ns - last_copy_ns));
        }
        last_copy_ns = copy_ns;
        last_copy_cpu = copy_cpu;
        last_copy_sys = copy_sys;
        last_copy_flt = copy_flt;
        last_copy_bytes = copy_bytes;
        last_proc_flt = proc_flt;
        last_sigf = sigf;
        std::copy(std::begin(t_now), std::end(t_now), std::begin(last_t));
        last_draws = draws;
        last_dispatches = dispatches;
        last_subs = subs;
        last_sys = sys_us;
        last_user = user_us;
        last_invol = invol;
        last_vol = vol;
        last_gpu_ns = gpu_ns;
        last_images = images;
        last_image_bytes = image_bytes;
        last_buffer_bytes = buffer_bytes;
        ++frames;
        const double window = std::chrono::duration<double>(now - window_start).count();
        if (window >= 5.0) {
            const u32 compiles = Vulkan::g_gow3_compiles.exchange(0);
            const u64 compile_ns = Vulkan::g_gow3_compile_ns.exchange(0);
            const double capture_ms = Vulkan::g_gow3_capture_ns.exchange(0) / 1e6;
            const double async_ms = Vulkan::g_gow3_async_ns.exchange(0) / 1e6;
            const double wait_ms = Vulkan::g_gow3_compile_wait_ns.exchange(0) / 1e6;
            const double snapshot_ms = Vulkan::g_gow3_snapshot_ns.exchange(0) / 1e6;
            const double guest_wait_ms = Vulkan::g_gow3_guest_wait_ns.exchange(0) / 1e6;
            const u32 pending_draws = Vulkan::g_gow3_pending_draws.exchange(0);
            const u64 direct = Vulkan::Scheduler::direct_recordings.exchange(0);
            const u64 faults = Gow3Stats::tracker_faults.exchange(0);
            // GPU command thread CPU time per draw: comparable between builds even when the scene
            // (and so the frame rate) differs a little.
            static u64 window_draws = 0, window_gpu_us = 0;
            const u64 all_draws = Gow3Stats::draws.load();
            const u64 gpu_us = Gow3Stats::gpu_user_us.load() + Gow3Stats::gpu_sys_us.load();
            const double us_per_draw = all_draws > window_draws
                                           ? double(gpu_us - window_gpu_us) / (all_draws - window_draws)
                                           : 0.0;
            const double draws_per_frame = frames ? double(all_draws - window_draws) / frames : 0.0;
            window_draws = all_draws;
            window_gpu_us = gpu_us;
            std::printf("Frame stats: %.1f FPS, worst frame %.1f ms (vblank %u Hz); "
                        "%u shader/pipeline compiles, %.1f ms; async: capture %.1f ms, workers "
                        "%.1f ms, sync wait %.1f ms, snapshots %.1f ms, GPU capture wait %.1f ms, "
                        "%u pending draws; %llu recorder syncs; "
                        "%.0f write faults/s, %lld hot pages; GPU thread %.2f us/draw, "
                        "%.0f draws/frame, idle %.1f%%; blocked: recorder %.1f%%, host copies "
                        "%.1f%% (%.0f/frame), copy threads %.1f%%, GPU ticks %.1f%%; "
                        "reduced-size draws %.0f/frame of %.0f in the scene\n",
                        frames / window, worst_ms, EmulatorSettings.GetVblankFrequency(), compiles,
                        compile_ns / 1e6, capture_ms, async_ms, wait_ms, snapshot_ms, guest_wait_ms,
                        pending_draws,
                        static_cast<unsigned long long>(direct),
                        faults / window, static_cast<long long>(Gow3Stats::hot_pages.load()),
                        us_per_draw, draws_per_frame,
                        Gow3Stats::gpu_idle_ns.exchange(0) / (window * 1e7),
                        Gow3Stats::sync_recording_ns.exchange(0) / (window * 1e7),
                        Gow3Stats::host_copies_wait_ns.exchange(0) / (window * 1e7),
                        frames ? double(Gow3Stats::host_copy_waits.exchange(0)) / frames : 0.0,
                        Gow3Stats::copy_threads_wait_ns.exchange(0) / (window * 1e7),
                        Gow3Stats::tick_wait_ns.exchange(0) / (window * 1e7),
                        frames ? double(Gow3Stats::reduced_draws.exchange(0)) / frames : 0.0,
                        frames ? double(Gow3Stats::scene_draws.exchange(0)) / frames : 0.0);
            presenter->GetRasterizer().GetPipelineCache().ReportCompilerStats();
            Vulkan::WaitDiagnostics::Report();
            // Frame pacing: spread of the guest flip intervals (judder that the mean hides).
            if (intervals.size() > 2) {
                std::vector<double> sorted = intervals;
                std::sort(sorted.begin(), sorted.end());
                const double median = sorted[sorted.size() / 2];
                double sum = 0, sq = 0;
                u32 spikes = 0;
                for (const double ms : intervals) {
                    sum += ms;
                    sq += ms * ms;
                    spikes += ms > 1.5 * median;
                }
                const double mean = sum / intervals.size();
                std::printf("Frame pacing: median %.2f ms, stddev %.2f ms, p99 %.2f ms, "
                            "%u frames over 1.5x median\n",
                            median, std::sqrt(std::max(0.0, sq / intervals.size() - mean * mean)),
                            sorted[std::min(sorted.size() - 1, sorted.size() * 99 / 100)], spikes);
            }
            intervals.clear();
            window_start = now;
            frames = 0;
            worst_ms = 0;
            stalls_shown = 0;
            std::fill(std::begin(last_wait) + 1, std::begin(last_wait) + 6, 0);
        }
    }

    // Update flip status.
    auto* port = req.port;
    {
        std::unique_lock lock{port->port_mutex};
        auto& flip_status = port->flip_status;
        flip_status.count++;
        flip_status.process_time = Libraries::Kernel::sceKernelGetProcessTime();
        flip_status.tsc = Libraries::Kernel::sceKernelReadTsc();
        flip_status.flip_arg = req.flip_arg;
        flip_status.current_buffer = req.index;
        if (req.eop) {
            --flip_status.gc_queue_num;
        }
        --flip_status.flip_pending_num;
    }

    // Trigger flip events for the port.
    for (auto event : port->flip_events) {
        auto equeue = Kernel::GetEqueue(event);
        if (equeue != nullptr) {
            equeue->TriggerEvent(
                static_cast<u64>(OrbisVideoOutInternalEventId::Flip),
                Kernel::OrbisKernelEvent::Filter::VideoOut,
                reinterpret_cast<void*>(static_cast<u64>(OrbisVideoOutInternalEventId::Flip) |
                                        (req.flip_arg << 16)));
        }
    }

    // Reset prev flip label
    if (port->prev_index != -1) {
        port->buffer_labels[port->prev_index] = 0;
        port->SignalVoLabel();
    }
    // save to prev buf index
    port->prev_index = req.index;
}

void VideoOutDriver::DrawBlankFrame() {
    RunPresenter([this] {
        const auto empty_frame = presenter->PrepareBlankFrame(true);
        presenter->Present(empty_frame, false, false);
    }, true);
}

void VideoOutDriver::DrawLastFrame() {
    RunPresenter([this] {
        const auto frame = presenter->PrepareLastFrame();
        if (frame != nullptr) {
            presenter->Present(frame, true);
        }
    }, true);
}

bool VideoOutDriver::SubmitFlip(VideoOutPort* port, s32 index, s64 flip_arg,
                                bool is_eop /*= false*/) {
    {
        std::unique_lock lock{port->port_mutex};
        if (index != -1 && port->flip_status.flip_pending_num > 16) {
            LOG_ERROR(Lib_VideoOut, "Flip queue is full");
            return false;
        }

        if (is_eop) {
            ++port->flip_status.gc_queue_num;
        }
        ++port->flip_status.flip_pending_num; // integral GPU and CPU pending flips counter
        port->flip_status.submit_tsc = Libraries::Kernel::sceKernelReadTsc();
    }

    if (!is_eop) {
        // Non EOP flips can arrive from any thread so ask GPU thread to perform them
        liverpool->SendCommand([=, this]() { SubmitFlipInternal(port, index, flip_arg, is_eop); });
    } else {
        SubmitFlipInternal(port, index, flip_arg, is_eop);
    }

    return true;
}

void VideoOutDriver::SubmitFlipInternal(VideoOutPort* port, s32 index, s64 flip_arg, bool is_eop) {
    Vulkan::Frame* frame;
    if (index == -1) {
        frame = presenter->PrepareBlankFrame(false);
    } else {
        const auto& buffer = port->buffer_slots[index];
        ASSERT_MSG(buffer.group_index >= 0, "Trying to flip an unregistered buffer!");
        const auto& group = port->groups[buffer.group_index];
        frame = presenter->PrepareFrame(group, buffer.address_left);
    }

    // gow3: this frame's draw calls (GPU command thread), for the loading detector.
    static u64 draws_before = 0;
    const u64 draws_now = Gow3Stats::draws.load(std::memory_order_relaxed);
    const u32 frame_draws = u32(std::min<u64>(draws_now - draws_before, UINT32_MAX));
    draws_before = draws_now;

    {
        std::scoped_lock lock{mutex};
        requests.push({
            .frame = frame,
            .port = port,
            .flip_arg = flip_arg,
            .index = index,
            .eop = is_eop,
            .latency_id = Vulkan::LowLatency::OnFlipSubmitted(),
            .arrival = std::chrono::steady_clock::now(),
            .draws = frame_draws,
        });
    }
    request_cv.notify_one();
}

void VideoOutDriver::PresentThread(std::stop_token token) {
    const std::chrono::nanoseconds vblank_period(1000000000 /
                                                 EmulatorSettings.GetVblankFrequency());

    Common::SetCurrentThreadName("shadPS4:PresentThread");
    Common::SetCurrentThreadRealtime(vblank_period);

    Common::AccurateTimer timer{vblank_period};

    // gow3: frame limit (see EmulatorSettings::GetFrameLimit). A request waits in the queue
    // until its slot; slots advance by one period (no drift) but never lag behind by more.
    // gow3: the in-game menu changes the limit live (Gow3Settings::fps_limit); GOW3_FPS_LIMIT
    // and the uncapped presets keep their fixed limit.
    // gow3: an uncapped session (vblank 480: the launcher's 120 / 144 / 240 / unlimited) follows the
    // menu's limit live as well, without the engine ceiling (Killzone times its frames with the
    // guest TSC). It used to keep its startup limit: 60 in the menu stayed unlimited.
    const bool uncapped = EmulatorSettings.GetVblankFrequency() == 480;
    const bool fixed_limit = std::getenv("GOW3_FPS_LIMIT") && !uncapped;
    const int startup_menu_limit = Gow3Settings::Get().fps_limit;
    // gow3: with frame generation the FPS limit counts the frames SHOWN (generated ones included,
    // like NVIDIA's own frame rate limiter), so the game itself runs at limit / frames per game
    // frame: a 60 FPS limit with 2x is 30 game frames and 60 shown. The game's frames are also
    // capped so that they and the generated ones fit the display (a little under its refresh
    // rate, as Reflex does with DLSS Frame Generation): faster, the display drops frames unevenly
    // and it feels like the base rate (issue #106). Unlimited: that display cap alone.
    // A frame generation that makes no frames (no memory for them, the game's HDR picture) counts
    // as off here (frame_gen_live, set by the presenter): it used to halve the game's FPS.
    const auto frame_gen_shown = [] -> u32 {
        const auto& s = Gow3Settings::Get();
        return Gow3FrameGen::ShownPerGameFrame(
            s.frame_gen != Gow3Settings::FrameGenOff,
            s.frame_gen_live.load(std::memory_order_relaxed),
            s.frame_gen == Gow3Settings::FrameGenDlss, s.frame_gen_multiplier.load(),
            s.dlssg_max_multiplier.load());
    };
    const auto frame_gen_cap = [&] -> u32 {
        if (frame_gen_shown() == 1) {
            return 0;
        }
        const double hz = Gow3DisplayRefreshHz();
        return u32(std::max(30.0, (hz - hz * hz / 3600.0) / frame_gen_shown()));
    };
    const auto current_limit = [&] {
        const auto& s = Gow3Settings::Get();
        u32 limit;
        if (uncapped) {
            const int menu = s.fps_limit;
            limit = menu == startup_menu_limit ? EmulatorSettings.GetFrameLimit() : u32(std::max(menu, 0));
        } else {
            limit = fixed_limit ? EmulatorSettings.GetFrameLimit()
                                : u32(Gow3Graphics::PresentLimit(s.fps_limit));
        }
        const u32 cap = frame_gen_cap();
        if (!cap) {
            return limit;
        }
        const u32 game_limit = limit ? std::max<u32>(limit / frame_gen_shown(), 1) : 0;
        return !game_limit || game_limit > cap ? cap : game_limit;
    };
    u32 frame_limit = current_limit();
    auto frame_period = frame_limit ? std::chrono::nanoseconds(1000000000 / frame_limit)
                                    : std::chrono::nanoseconds(0);
    auto next_flip = std::chrono::steady_clock::now();
    Vulkan::LowLatency::SetFrameLimit(frame_limit);
    std::printf("VideoOut: vblank %u Hz, frame limit %u FPS\n",
                EmulatorSettings.GetVblankFrequency(), frame_limit);
    if (frame_gen_cap()) {
        std::printf("Frame generation: the FPS limit counts shown frames: the game runs at the "
                    "limit / %u (display cap %u game FPS)\n", frame_gen_shown(), frame_gen_cap());
    }

    const auto receive_request = [this] -> Request {
        std::scoped_lock lk{mutex};
        if (!requests.empty()) {
            const auto request = requests.front();
            requests.pop();
            return request;
        }
        return {};
    };

    // gow3 (OWL 1.1): the flip pacer, the loading detector and the "Pacing:" line (gow3_pacing.h).
    Gow3Pacing::FlipPacer pacer;
    Gow3Pacing::LoadingDetector loading;
    Gow3Pacing::Intervals flips;
    loading.max_draws = u32(EmulatorSettingsImpl::Number("GOW3_LOADING_DRAWS", loading.max_draws));
    const double loading_mbps = double(EmulatorSettingsImpl::Number("GOW3_LOADING_MBPS", 12));
    loading.enter_bytes_per_s = loading_mbps * 1e6;
    loading.stay_bytes_per_s = loading_mbps * 0.25e6;
    const double refresh_hz = Gow3DisplayRefreshHz();
    const auto max_hold = std::chrono::nanoseconds(u64(1e9 / refresh_hz));
    auto loading_present = std::chrono::steady_clock::time_point{};
    auto pacing_report = std::chrono::steady_clock::now();
    u64 report_draws = 0, report_frames = 0;
    u64 report_bytes = runtime_file_bytes_read();
    bool was_uncapped = false;
    bool awaiting_scene = false; // a loading screen started and no 3D scene came since
    auto scene_at = std::chrono::steady_clock::time_point{}; // the last flip with a 3D scene

    // A request is about to be flipped: loading detection, statistics, then the flip.
    const auto show = [&](Request request) {
        const auto now = std::chrono::steady_clock::now();
        const u64 bytes = runtime_file_bytes_read();
        const bool fast_loading = Gow3Settings::Get().fast_loading;
        using Change = Gow3Pacing::LoadingDetector::Change;
        const auto change = loading.Flip(now, request.draws, bytes);
        if (change == Change::Started) {
            if (fast_loading) {
                std::printf("Loading screen: cap lifted (%u draws in this frame)\n", request.draws);
            } else {
                std::printf("Loading screen: detected, cap kept (fast_loading=off; %u draws in "
                            "this frame)\n", request.draws);
            }
        } else if (change == Change::Ended) {
            std::printf("Loading screen: %s after %.1f s (%u frames, %.0f MB read, %s)\n",
                        fast_loading ? "cap restored" : "ended, cap kept", loading.seconds,
                        loading.frames, loading.megabytes,
                        loading.by_scene ? "3D scene back" : "disk quiet");
        }
        Gow3Pacing::loading_uncapped = loading.Active() && fast_loading;
        if (change == Change::Started) {
            awaiting_scene = true;
        }
        if (request.draws >= loading.max_draws) {
            awaiting_scene = false;
            scene_at = now;
        }
        Gow3Pacing::scene_free_flips.store(
            awaiting_scene ? Gow3Pacing::scene_free_flips.load(std::memory_order_relaxed) + 1 : 0,
            std::memory_order_relaxed);
        Gow3Pacing::flips.fetch_add(1, std::memory_order_relaxed);
        pacer.Released(request.arrival, now, frame_period);
        if (Gow3Pacing::loading_uncapped) {
            // Shown at most 60 times a second: VSync and the display do not hold the game.
            request.present = now - loading_present >= std::chrono::microseconds(16000);
            if (request.present) {
                loading_present = now;
            }
            flips.Break();
            Gow3Pacing::presents.Break();
        } else {
            flips.Add(now);
        }
        report_draws += request.draws;
        ++report_frames;
        Flip(request);
        FRAME_END;

        const double seconds = std::chrono::duration<double>(now - pacing_report).count();
        if (seconds < 5.0) {
            return;
        }
        const auto f = flips.Take();
        const auto p = Gow3Pacing::presents.Take();
        // With frame generation on: how many frames reach the screen per game frame (2.00 = every
        // game frame has its generated frame; 1.00 = none are shown).
        char shown[48] = "";
        if (Gow3Settings::Get().frame_gen != Gow3Settings::FrameGenOff && f.count) {
            std::snprintf(shown, sizeof(shown), " (%.2f shown per game frame)",
                          double(p.count) / double(f.count));
        }
        std::printf("Pacing: pacer %s, limit %u FPS; flips %zu: mean %.2f ms, stdev %.2f, p99 "
                    "%.2f, max %.2f; presents %zu: mean %.2f ms, stdev %.2f, p99 %.2f, max %.2f%s; "
                    "%.0f draws/frame, disk %.1f MB/s%s\n",
                    Gow3Settings::Get().frame_pacer ? "on" : "off", frame_limit, f.count, f.mean,
                    f.stdev, f.p99, f.max, p.count, p.mean, p.stdev, p.p99, p.max, shown,
                    double(report_draws) / double(report_frames),
                    double(bytes - report_bytes) / 1e6 / seconds,
                    loading.Active() ? " (loading screen)" : "");
        std::fflush(stdout);
        pacing_report = now;
        report_bytes = bytes;
        report_draws = report_frames = 0;
    };

    // gow3: with a frame limit (uncapped presets) a queued flip is presented as soon as it
    // arrives and its slot allows, between vblanks, instead of on the next vblank tick.
    bool immediate_flips = frame_limit != 0;

    // gow3 (OWL 1.3): while a game menu is open (main menu, pause menu, their Settings / Options
    // and OWL tab: game_menu_open, src/probe.c) a session above 60 FPS runs the game at 60: faster,
    // the game's tab strip hides or clips the labels of its tabs. The cap counts game frames, so
    // frame generation still adds its frames; a lower limit and loading screens are left alone,
    // and the player's limit (the menu's live one included) is back the moment the menu closes.
    // Only with a 3D scene in the last second: every menu draws one (the main menu's backdrop, the
    // paused level), while the game also flags its prerendered movies (the chapter 1 intro, a
    // few draws a frame) as a menu view; those keep the player's limit.
    constexpr u32 menu_fps = Gow3Graphics::EngineFps;
    const auto menu_capped = [&] {
        const auto& s = Gow3Settings::Get();
        return uncapped && s.cap_menu_fps.load(std::memory_order_relaxed) != 0 &&
               s.game_menu_open.load(std::memory_order_relaxed) && !loading.Active() &&
               std::chrono::steady_clock::now() - scene_at < std::chrono::seconds(1);
    };
    bool was_menu_capped = false;

    while (!token.stop_requested()) {
        const bool lifted = Gow3Pacing::loading_uncapped;
        const bool menu_cap = !lifted && menu_capped();
        u32 wanted_limit = lifted ? 0 : current_limit();
        if (menu_cap && (wanted_limit == 0 || wanted_limit > menu_fps)) {
            wanted_limit = menu_fps;
        }
        if (menu_cap != was_menu_capped) {
            was_menu_capped = menu_cap;
            std::printf("Menu FPS cap: %s\n", menu_cap ? "on (a game menu is open: the game runs at 60 FPS)"
                                                       : "off (the player's frame limit)");
        }
        if (const u32 limit = wanted_limit; limit != frame_limit || lifted != was_uncapped) {
            frame_limit = limit;
            was_uncapped = lifted;
            Vulkan::LowLatency::SetFrameLimit(frame_limit);
            frame_period = limit ? std::chrono::nanoseconds(1000000000 / limit) : std::chrono::nanoseconds(0);
            immediate_flips = limit != 0;
            next_flip = std::chrono::steady_clock::now();
            pacer.Reset();
            std::printf("VideoOut: frame limit %u FPS\n", limit);
        }
        // gow3: paced flips leave the vblank grid (a game flip rate keeps it).
        const bool paced = !lifted && Gow3Settings::Get().frame_pacer &&
                           (frame_limit != 0 || uncapped) && main_port.flip_rate == 0;
        const bool off_grid = paced || lifted;
        timer.Start();
        const auto tick_deadline = std::chrono::steady_clock::now() + vblank_period;

        if (DebugState.IsGuestThreadsPaused()) {
            DrawLastFrame();
            timer.End();
            continue;
        }

        // Check if it's time to take a request.
        auto& vblank_status = main_port.vblank_status;
        const auto now = std::chrono::steady_clock::now();
        const bool flip_slot = !frame_limit || now >= next_flip;
        const bool grid_slot = flip_slot && vblank_status.count % (main_port.flip_rate + 1) == 0;
        bool waiting = false; // gow3: a paced flip is queued, taken below
        if (off_grid) {
            std::scoped_lock lock{mutex};
            waiting = !requests.empty();
        }
        if (!waiting && (off_grid || grid_slot)) {
            const auto request = off_grid ? Request{} : receive_request();
            if (request && frame_limit) {
                next_flip = std::max(next_flip + frame_period, now - frame_period);
            }
            if (!request) {
                if (timer.GetTotalWait().count() < 0) { // Dont draw too fast
                    if (!main_port.is_open) {
                        DrawBlankFrame();
                    } else if (ImGui::Core::MustKeepDrawing()) {
                        DrawLastFrame();
                    }
                }
            } else {
                show(request);
            }
        }

        {
            // Needs lock here as can be concurrently read by `sceVideoOutGetVblankStatus`
            std::scoped_lock lock{main_port.vo_mutex};

            // Trigger flip events for the port
            for (auto event : main_port.vblank_events) {
                auto equeue = Kernel::GetEqueue(event);
                if (equeue != nullptr) {
                    equeue->TriggerEvent(
                        static_cast<u64>(OrbisVideoOutInternalEventId::Vblank),
                        Kernel::OrbisKernelEvent::Filter::VideoOut,
                        reinterpret_cast<void*>(
                            static_cast<u64>(OrbisVideoOutInternalEventId::Vblank) |
                            (vblank_status.count << 16)));
                }
            }

            // Update vblank status
            vblank_status.count++;
            vblank_status.process_time = Libraries::Kernel::sceKernelGetProcessTime();
            vblank_status.tsc = Libraries::Kernel::sceKernelReadTsc();
            main_port.vblank_cv.notify_all();
        }

        if (!off_grid && (!immediate_flips || main_port.flip_rate != 0)) {
            timer.End();
            continue;
        }
        while (!token.stop_requested()) {
            std::chrono::steady_clock::time_point arrival;
            {
                std::unique_lock lk{mutex};
                if (!request_cv.wait_until(lk, tick_deadline,
                                           [&] { return !requests.empty(); })) {
                    break; // next vblank
                }
                arrival = requests.front().arrival;
            }
            const auto at = lifted  ? arrival
                            : paced ? pacer.ReleaseAt(arrival, frame_period, max_hold)
                                    : next_flip;
            if (std::chrono::steady_clock::now() < at) {
                // gow3: a paced flip due just after the vblank is not worth another sleep.
                if (paced ? at > tick_deadline + std::chrono::milliseconds(1) : at >= tick_deadline) {
                    break;
                }
                Common::PreciseSleepUntil(at); // gow3: even frame-limited flips (#66)
            }
            const auto now = std::chrono::steady_clock::now();
            const auto request = receive_request();
            if (request) {
                next_flip = std::max(next_flip + frame_period, now - frame_period);
                show(request);
                if (Gow3Pacing::loading_uncapped != lifted) {
                    break; // the limits change: from the top
                }
            }
        }
        // gow3: the high-resolution timer sleep (std::this_thread waits for the system tick).
        if (const auto left = tick_deadline - std::chrono::steady_clock::now(); left.count() > 0) {
            Common::AccurateSleep(std::chrono::duration_cast<std::chrono::nanoseconds>(left), nullptr,
                                  false);
        }
    }
}

} // namespace Libraries::VideoOut
