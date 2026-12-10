// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: NVIDIA Reflex (VK_NV_low_latency2). Written from the Vulkan specification.
//
// Frame ids follow the guest's flips. Frame N's simulation starts when the guest's previous flip
// returns and ends at its own flip (the guest thread); its render submission ends when the GPU
// thread has recorded and submitted everything up to that flip; it is presented with present id
// N. With Reflex on, the guest thread sleeps in its flip call (vkLatencySleepNV) until the driver
// says the next frame should start, so it no longer runs ahead of the GPU and input is read later.
// GOW3_REFLEX / reflex in settings.ini: 0 off, 1 on, 2 on with boost (GPU clocks kept up).
// GOW3_REFLEX_LOG=1: the driver's per-frame timings every 5 s ("Reflex:" lines in game.log),
// whether Reflex is on or off, for comparisons. GOW3_REFLEX_LIMIT=0: Reflex without its own
// frame limiter (then it never sleeps here: measured 2026-12-09).

#pragma once

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Vulkan::LowLatency {

/// Instance: VK_NV_low_latency2 and VK_KHR_present_id (with presentId) are enabled.
void SetSupported(vk::Device device);
bool Supported();
/// Swapchain: created with latency mode enabled / about to be destroyed.
void OnSwapchainCreated(vk::SwapchainKHR swapchain);
void OnSwapchainDestroyed();
/// Present thread: the frame limit now in force (0 = none), used as Reflex's own limiter.
void SetFrameLimit(u32 fps);

/// Guest thread, at each flip, before handing it over: ends the current frame's simulation.
void BeginGuestFlip();
/// Guest thread, after the flip was handed over (ok: it was accepted): sleeps (Reflex on) and
/// starts the next frame.
void EndGuestFlip(bool ok);
/// GPU thread: the oldest pending flip's commands were submitted. Returns its frame id (0 none).
u64 OnFlipSubmitted();
/// Frame id of the work the GPU thread is submitting now (for queue submissions; 0 none).
u64 SubmissionFrameId();

/// Swap thread: present id for the next present of a game frame (0 none).
void SetNextPresentId(u64 id);
u64 TakePresentId();
void PresentMarker(u64 id, bool end);

} // namespace Vulkan::LowLatency
