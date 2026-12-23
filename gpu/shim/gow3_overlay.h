// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: in-game settings menu (Dear ImGui), drawn by the presenter into the swapchain image
// after the game frame, at display resolution. Insert (keyboard) or R3+L2 (gamepad) opens it;
// while it is open the game gets no pad/keyboard input. Settings live in gow3_settings.h.

#pragma once

#include <string>
#include <vector>
#include "common/types.h"
#include "gow3_png.h"
#include "video_core/renderer_vulkan/vk_common.h"

union SDL_Event;
struct SDL_Window;

namespace Vulkan {
class Instance;
}

namespace Gow3Overlay {

/// Present thread, once: the ImGui context and its Vulkan backend.
void Init(const Vulkan::Instance& instance, vk::Format format, u32 image_count);

/// Window thread, for every SDL event: true when the menu consumed it.
bool HandleEvent(const SDL_Event& event);
/// Turns SDL text input on while the menu edits a value (window thread, once per poll).
void UpdateTextInput(SDL_Window* window);

/// Start-up loading screen (pipeline cache warm-up): `total` 0 shows no count.
void SetLoading(bool active, u32 done, u32 total);
/// What the loading screen is doing now (a string literal); null: the default title.
void SetLoadingStage(const char* stage);
/// Background cache warm-up: a small corner note while the game runs; `total` 0 hides it.
void SetBackgroundLoading(u32 done, u32 total);

/// Whether anything is drawn this frame (menu open or FPS counter on).
bool Visible();

/// Any thread: a short message in the lower right corner (a saved screenshot).
void ShowNotice(const std::string& text, int milliseconds = 3000);

/// Present thread: draws into `view` (layout ColorAttachmentOptimal).
void Render(vk::CommandBuffer cmdbuf, vk::ImageView view, vk::Extent2D extent);
/// The swapchain's format changed (HDR output on/off): the overlay pipeline is rebuilt. Call
/// with the device idle, on the thread that calls Render.
void SetSurfaceFormat(vk::Format format);
/// HDR10 output of an SDR picture: overlay colors go out PQ-encoded at this paper white
/// (nits); 0 = SDR output.
void SetHdrPaperWhite(float nits);

/// The menu is open or a text entry is shown: the game's input is held neutral.
bool CapturesInput();

/// Game thread (runtime_pad.c, Select/Back/Share held): opens the quick menu.
void OpenQuickMenu();
/// OWL in the game's Options (src/runtime_owl_menu.c): the game opened its OWL page; the overlay
/// draws the OWL page over it (0 settings, 1 Check my setup) until the player goes back.
void OpenOwlPage(int page);
/// runtime_pad.c, every pad sample: true while the game should see Circle held (the OWL page was
/// closed; the game's own page under it goes back to Options).
bool TakeOwlBackTap();
void OwlPadFile(int bits);
/// Loader (src/probe.c FOV hook): the float the FOV setting writes; set right away.
void SetFovCell(float* cell);
/// Loader (src/probe.c LOD distance hook): the float the LOD distance setting writes.
void SetLodCell(float* cell);
/// Loader (src/probe.c camera shake hook): the int the camera shake setting writes.
void SetShakeCell(int* cell);
/// Issue #4: the game's settings object pointer slot and the music volume's offset in it.
void SetMusicSlot(uintptr_t* slot, unsigned offset);
/// Loader (src/probe.c scene resolution): the scene size the quality mode setting writes live.
void SetSceneSizeCell(uint32_t* cell);

/// Window thread: the game's text dialog (sceImeDialog). Shown as a box on screen until
/// `active` is false; typing goes to the window (sdl_window), the box only displays it.
void SetTextEntry(bool active, const std::string& prompt, const std::string& text);

/// The game's save list: shown until the player chooses (arrows/D-pad, Enter/Cross) or
/// cancels (Esc/Circle). `pictures`: one per item (empty = none), drawn beside its text.
/// PollChoice: -1 while open, -2 cancelled, else the chosen index.
void BeginChoice(const std::string& title, const std::vector<std::string>& items,
                 std::vector<Gow3Png::Image> pictures, int focus);
int PollChoice();

} // namespace Gow3Overlay
