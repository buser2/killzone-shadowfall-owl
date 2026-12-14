// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: NVIDIA Reflex (VK_NV_low_latency2); see vk_low_latency.h.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>

#include "gow3_pacing.h"
#include "gow3_settings.h"
#include "video_core/renderer_vulkan/vk_low_latency.h"

namespace Vulkan::LowLatency {
namespace {

using Clock = std::chrono::steady_clock;

std::mutex mutex;
bool supported = false;
VkDevice device = VK_NULL_HANDLE;
VkSwapchainKHR swapchain = VK_NULL_HANDLE;
VkSemaphore semaphore = VK_NULL_HANDLE; // timeline, signalled by the driver after a sleep
u64 semaphore_value = 0;
u64 frame_id = 1;              // the frame the guest is simulating
std::deque<u64> pending;       // flipped by the guest, not yet submitted by the GPU thread
int applied_mode = -1;         // sleep mode last given to the driver (-1: none yet)
u32 applied_interval_us = ~0u;
std::atomic<u32> frame_limit{0};
std::atomic<u64> next_present_id{0};
Clock::time_point report_at{};
double slept_ms = 0; // guest time in Reflex sleeps since the last report
u32 sleeps = 0;

const auto& Dispatch() {
    return VULKAN_HPP_DEFAULT_DISPATCHER;
}

void Marker(u64 id, VkLatencyMarkerNV marker) {
    if (!swapchain || !id) {
        return;
    }
    const VkSetLatencyMarkerInfoNV info{.sType = VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV,
                                        .presentID = id,
                                        .marker = marker};
    Dispatch().vkSetLatencyMarkerNV(device, swapchain, &info);
}

int WantedMode() {
    return std::clamp(Gow3Settings::Get().reflex.load(), 0, 2);
}

/// Caller holds mutex.
void ApplyMode() {
    // Off while a loading screen is uncapped: most of its frames are not presented, so the
    // driver would not end the sleeps.
    const int mode = Gow3Pacing::loading_uncapped ? 0 : WantedMode();
    const u32 fps = frame_limit.load(std::memory_order_relaxed);
    // GOW3_REFLEX_LIMIT=0: Reflex does not pace frames itself (the present thread's limiter only).
    static const bool own_limit = [] {
        const char* env = std::getenv("GOW3_REFLEX_LIMIT");
        return !(env && env[0] == '0');
    }();
    const u32 interval = mode && fps && own_limit ? 1000000u / fps : 0u;
    if (!swapchain || (mode == applied_mode && interval == applied_interval_us)) {
        return;
    }
    const VkLatencySleepModeInfoNV info{.sType = VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV,
                                        .lowLatencyMode = mode != 0,
                                        .lowLatencyBoost = mode == 2,
                                        .minimumIntervalUs = interval};
    const VkResult result = Dispatch().vkSetLatencySleepModeNV(device, swapchain, &info);
    std::printf("Reflex: %s%s, frame limit %u FPS (result %d)\n", mode ? "on" : "off",
                mode == 2 ? " with boost" : "", interval ? fps : 0u, int(result));
    applied_mode = mode;
    applied_interval_us = interval;
}

/// Caller holds mutex. The driver's timings of recent frames, averaged, every 5 s.
void Report() {
    static const bool log = [] {
        const char* env = std::getenv("GOW3_REFLEX_LOG");
        return env && env[0] == '1';
    }();
    const auto now = Clock::now();
    if (!log || now < report_at) {
        return;
    }
    report_at = now + std::chrono::seconds(5);
    static std::array<VkLatencyTimingsFrameReportNV, 64> timings;
    for (auto& t : timings) {
        t = {.sType = VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV};
    }
    VkGetLatencyMarkerInfoNV info{.sType = VK_STRUCTURE_TYPE_GET_LATENCY_MARKER_INFO_NV,
                                  .timingCount = u32(timings.size()),
                                  .pTimings = timings.data()};
    Dispatch().vkGetLatencyTimingsNV(device, swapchain, &info);
    double total = 0, sim = 0, queued = 0, gpu = 0, worst = 0;
    u32 n = 0;
    for (u32 i = 0; i < std::min<u32>(info.timingCount, u32(timings.size())); ++i) {
        const auto& t = timings[i];
        if (!t.simStartTimeUs || !t.gpuRenderEndTimeUs || t.gpuRenderEndTimeUs < t.simStartTimeUs ||
            t.simEndTimeUs < t.simStartTimeUs || t.gpuRenderStartTimeUs < t.renderSubmitStartTimeUs) {
            continue;
        }
        const double ms = double(t.gpuRenderEndTimeUs - t.simStartTimeUs) / 1000.0;
        total += ms;
        worst = std::max(worst, ms);
        sim += double(t.simEndTimeUs - t.simStartTimeUs) / 1000.0;
        queued += double(t.gpuRenderStartTimeUs - t.renderSubmitStartTimeUs) / 1000.0;
        gpu += double(t.gpuRenderEndTimeUs - t.gpuRenderStartTimeUs) / 1000.0;
        ++n;
    }
    if (n) {
        std::printf("Reflex: %s, %u frames: latency %.2f ms avg (simulation start to GPU end), "
                    "%.2f worst; simulation %.2f ms, submit to GPU start %.2f ms, GPU %.2f ms; "
                    "slept %.2f ms per frame over %u sleeps\n",
                    applied_mode > 0 ? "on" : "off", n, total / n, worst, sim / n, queued / n,
                    gpu / n, sleeps ? slept_ms / sleeps : 0.0, sleeps);
        slept_ms = 0;
        sleeps = 0;
    } else {
        std::printf("Reflex: %s, no complete frame timings (%u reported)\n",
                    applied_mode > 0 ? "on" : "off", info.timingCount);
    }
    std::fflush(stdout);
}

} // namespace

void SetSupported(vk::Device dev) {
    std::scoped_lock lock{mutex};
    supported = true;
    device = static_cast<VkDevice>(dev);
    const VkSemaphoreTypeCreateInfo type{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
                                         .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE,
                                         .initialValue = 0};
    const VkSemaphoreCreateInfo info{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &type};
    if (Dispatch().vkCreateSemaphore(device, &info, nullptr, &semaphore) != VK_SUCCESS) {
        semaphore = VK_NULL_HANDLE;
        supported = false;
    }
    Gow3Settings::Get().reflex_supported = supported;
    std::printf("Reflex: %s (VK_NV_low_latency2)\n", supported ? "available" : "unavailable");
}

bool Supported() {
    return supported;
}

void OnSwapchainCreated(vk::SwapchainKHR chain) {
    std::scoped_lock lock{mutex};
    if (!supported) {
        return;
    }
    swapchain = static_cast<VkSwapchainKHR>(chain);
    applied_mode = -1;
    ApplyMode();
    Marker(frame_id, VK_LATENCY_MARKER_SIMULATION_START_NV);
}

void OnSwapchainDestroyed() {
    std::scoped_lock lock{mutex};
    swapchain = VK_NULL_HANDLE;
}

void SetFrameLimit(u32 fps) {
    frame_limit.store(fps, std::memory_order_relaxed);
}

void BeginGuestFlip() {
    if (!supported) {
        return;
    }
    std::scoped_lock lock{mutex};
    const u64 id = frame_id;
    Marker(id, VK_LATENCY_MARKER_SIMULATION_END_NV);
    Marker(id, VK_LATENCY_MARKER_RENDERSUBMIT_START_NV);
    if (pending.size() >= 16) {
        pending.pop_front();
    }
    pending.push_back(id);
}

void EndGuestFlip(bool ok) {
    if (!supported) {
        return;
    }
    u64 wait_value = 0;
    {
        std::scoped_lock lock{mutex};
        if (!ok) {
            // Not handed over: the frame goes on (its id stays the current one).
            if (!pending.empty() && pending.back() == frame_id) {
                pending.pop_back();
            }
            return;
        }
        ApplyMode();
        if (swapchain && applied_mode > 0) {
            wait_value = ++semaphore_value;
            const VkLatencySleepInfoNV info{.sType = VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV,
                                            .signalSemaphore = semaphore,
                                            .value = wait_value};
            if (Dispatch().vkLatencySleepNV(device, swapchain, &info) != VK_SUCCESS) {
                wait_value = 0;
            }
        }
    }
    if (wait_value) {
        // A swapchain rebuilt meanwhile may never signal: wait at most 100 ms.
        const VkSemaphoreWaitInfo info{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
                                       .semaphoreCount = 1,
                                       .pSemaphores = &semaphore,
                                       .pValues = &wait_value};
        const auto start = Clock::now();
        Dispatch().vkWaitSemaphores(device, &info, 100'000'000);
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        std::scoped_lock lock{mutex};
        slept_ms += ms;
        ++sleeps;
    }
    std::scoped_lock lock{mutex};
    ++frame_id;
    Marker(frame_id, VK_LATENCY_MARKER_SIMULATION_START_NV);
    if (swapchain) {
        Report();
    }
}

u64 OnFlipSubmitted() {
    if (!supported) {
        return 0;
    }
    std::scoped_lock lock{mutex};
    if (pending.empty()) {
        return 0;
    }
    const u64 id = pending.front();
    pending.pop_front();
    Marker(id, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV);
    return id;
}

u64 SubmissionFrameId() {
    if (!supported) {
        return 0;
    }
    std::scoped_lock lock{mutex};
    return pending.empty() ? frame_id : pending.front();
}

void SetNextPresentId(u64 id) {
    next_present_id.store(id, std::memory_order_relaxed);
}

u64 TakePresentId() {
    return supported ? next_present_id.exchange(0, std::memory_order_relaxed) : 0;
}

void PresentMarker(u64 id, bool end) {
    std::scoped_lock lock{mutex};
    Marker(id, end ? VK_LATENCY_MARKER_PRESENT_END_NV : VK_LATENCY_MARKER_PRESENT_START_NV);
}

} // namespace Vulkan::LowLatency
