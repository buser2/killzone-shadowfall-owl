// SPDX-License-Identifier: GPL-2.0-or-later
#include "gow3_overlay.h"

#include <algorithm>
#include <unordered_map>
#include <array>
#include <atomic>
#include <cfloat>
#include <cstdarg>
#include <functional>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <mutex>
#include <vector>

#include <SDL3/SDL.h>
#include "gow3_settings.h"
#include "gow3_bindings.h"
#include "gow3_graphics.h"
#include "gow3_perf_stats.h"
#include "gow3_trophy.h"

extern "C" void runtime_restart(void); // src/probe.c: starts run.py again, ends this process
#include "common/elf_info.h"
#include "imgui.h"
#include "imgui_internal.h" // RegisterUserTexture (save pictures)
#include "imgui_impl_vulkan.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_frame_capture.h"
#include "video_core/renderdoc.h"

// DejaVu Sans (Cyrillic), embedded (third_party/fonts, Bitstream Vera license).
#ifdef _WIN32
asm(".section .rdata,\"dr\"\n"
    ".balign 16\n"
    ".global gow3_font_ttf\n"
    "gow3_font_ttf:\n"
    ".incbin \"" GOW3_FONT_PATH "\"\n"
    ".global gow3_font_ttf_end\n"
    "gow3_font_ttf_end:\n"
    // Killzone: Noto Sans (SIL OFL, as shadPS4) stands in for the PS4 system font sets
    // (src/runtime_font.c); with DejaVu Sans letters went missing from the game's text.
    ".balign 16\n"
    ".global gow3_system_font_ttf\n"
    "gow3_system_font_ttf:\n"
    ".incbin \"" GOW3_SYSTEM_FONT_PATH "\"\n"
    ".global gow3_system_font_ttf_end\n"
    "gow3_system_font_ttf_end:\n"
    ".text\n");
#else
asm(".section .rodata\n"
    ".balign 16\n"
    ".hidden gow3_font_ttf\n"
    ".global gow3_font_ttf\n"
    "gow3_font_ttf:\n"
    ".incbin \"" GOW3_FONT_PATH "\"\n"
    ".hidden gow3_font_ttf_end\n"
    ".global gow3_font_ttf_end\n"
    "gow3_font_ttf_end:\n"
    ".previous\n");
#endif
extern "C" const unsigned char gow3_font_ttf[];
extern "C" const unsigned char gow3_font_ttf_end[];
#ifdef _WIN32
extern "C" const unsigned char gow3_system_font_ttf[];
extern "C" const unsigned char gow3_system_font_ttf_end[];
#endif

namespace Gow3Overlay {

namespace {

std::mutex imgui_mutex; // the ImGui context: window thread (input) and present thread
bool initialized = false;
VkFormat overlay_format = VK_FORMAT_UNDEFINED; // the format the ImGui pipeline was made for
std::atomic<float> hdr_paper_white{0.0f};       // > 0: HDR10 output, colors PQ-encoded
std::atomic<bool> menu_open{false};
bool r3_down = false, l2_down = false;
// Controller shortcut of the menu (menu_combo, issue #63): 0 R3+L2, 1 L3+R3, 2 Back+Start,
// 3 none (Insert only). The other buttons are tracked for combos 1 and 2.
bool l3_down = false, back_down = false, start_down = false;
// Quick menu (hold Select/Back/Share, runtime_pad.c): Resume / Settings / Exit game.
std::atomic<bool> quick_open{false};
// The FOV hook's float (src/probe.c), rewritten when the FOV changes; null without the hook.
std::atomic<float*> fov_cell{nullptr};
// The LOD distance hook's float (src/probe.c), the setting / 100; null without the hook.
std::atomic<float*> lod_cell{nullptr};
// The camera shake hook's int (src/probe.c), kept equal to the setting; null without the hook.
std::atomic<int*> shake_cell{nullptr};
std::atomic<uintptr_t*> music_slot{nullptr};  // set once the hook is ready; probe.c writes the value
// The upscaler quality modes' scene size (src/scene_res_hook.h Gow3SceneSize: requested width and
// height, then the applied ones); null when the game started with the native scene size.
std::atomic<uint32_t*> scene_size_cell{nullptr};
// Startup reminder of the quick menu: shown for a few seconds once the game runs.
std::chrono::steady_clock::time_point hint_start{};
std::atomic<bool> hint_done{false};
std::atomic<bool> loading{false};
std::atomic<u32> loading_done{0}, loading_total{0};
std::atomic<const char*> loading_stage{nullptr};
std::atomic<u32> background_done{0}, background_total{0};
// A short message in a corner (saved screenshot), shown until notice_until.
std::mutex notice_mutex;
std::string notice_text;
std::atomic<s64> notice_until{0}; // steady_clock milliseconds
bool dirty = false; // settings changed while open: saved on close
int requested_tab = -1; // switch on the next frame (L1/R1, Q/E, menu opened)
// OWL: the action whose key the next key or mouse button sets (HandleCaptureEvent), -1 none, and
// why the last one was refused. Guarded by imgui_mutex.
int capture_action = -1;
bool capture_refused = false;
// The game's text dialog (SetTextEntry), guarded by imgui_mutex.
bool text_entry_active = false;
std::string text_entry_prompt, text_entry_text;
// The game's save list (sceSaveDataDialog): a choice made with the arrows/D-pad.
std::atomic<bool> choice_active{false};
std::string choice_title;
std::vector<std::string> choice_items;
int choice_index = 0;
std::atomic<int> choice_result{-1}; // -1 open, -2 cancelled, else the chosen index
// Save pictures: decoded by BeginChoice, made textures on the present thread (null = none).
// Closed lists' textures wait in choice_retired until the backend has destroyed them.
std::vector<Gow3Png::Image> choice_pictures;
std::vector<ImTextureData*> choice_textures, choice_retired;
std::atomic<bool> choice_retiring{false};
float base_scale = 1.0f;
// OWL trophies: icon textures by trophy id (null: no usable icon), made on the present thread from what
// gow3_trophy.h decoded, and the pop-up being shown (toast_id -1: none; toast_start 0: waiting for its icon).
std::unordered_map<int, ImTextureData*> trophy_textures;
int toast_id = -1;
s64 toast_start = 0, toast_icon_wait = 0; // steady_clock milliseconds
bool toast_expects_icon = false;
std::atomic<bool> toast_active{false};

// Present rate for the FPS counter.
std::chrono::steady_clock::time_point last_present{};
float frame_ms_avg = 0.0f;

void SetOpen(bool value) {
    if (menu_open.exchange(value) == value) {
        return;
    }
    ImGui::GetIO().MouseDrawCursor = value;
    capture_action = -1;
    if (value) {
        requested_tab = Gow3Settings::Get().menu_tab;
    }
    if (!value && dirty) {
        dirty = false;
        Gow3Settings::Save();
    }
}

void SetQuickOpen(bool value) {
    if (quick_open.exchange(value) == value) {
        return;
    }
    if (!value && dirty && !menu_open) {
        dirty = false;
        Gow3Settings::Save();
    }
}

// The LOD distance hook's factor: the game divides the LOD switch distances by its multiplier
// (1.2 brings detail changes closer), so the setting (percent of the distance) is its inverse.
float LodScale() {
    return 100.0f / float(std::max(Gow3Settings::Get().lod_distance.load(), 1));
}

// pi/180 times the FOV scale: the hook multiplies the game's FOV (degrees) by it.
void ApplyFov() {
    if (float* cell = fov_cell.load()) {
        *cell = 0.017453292f * float(Gow3Settings::Get().fov.load()) / 100.0f;
    }
}

// Same path as closing the window (logs and cleanup).
void ExitGame() {
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&quit);
}

ImGuiKey KeyFromSdl(SDL_Keycode key) {
    switch (key) {
    case SDLK_TAB: return ImGuiKey_Tab;
    case SDLK_LEFT: return ImGuiKey_LeftArrow;
    case SDLK_RIGHT: return ImGuiKey_RightArrow;
    case SDLK_UP: return ImGuiKey_UpArrow;
    case SDLK_DOWN: return ImGuiKey_DownArrow;
    case SDLK_PAGEUP: return ImGuiKey_PageUp;
    case SDLK_PAGEDOWN: return ImGuiKey_PageDown;
    case SDLK_HOME: return ImGuiKey_Home;
    case SDLK_END: return ImGuiKey_End;
    case SDLK_DELETE: return ImGuiKey_Delete;
    case SDLK_BACKSPACE: return ImGuiKey_Backspace;
    case SDLK_SPACE: return ImGuiKey_Space;
    case SDLK_RETURN: return ImGuiKey_Enter;
    case SDLK_KP_ENTER: return ImGuiKey_KeypadEnter;
    case SDLK_ESCAPE: return ImGuiKey_Escape;
    case SDLK_Q: return ImGuiKey_Q;
    case SDLK_E: return ImGuiKey_E;
    case SDLK_LCTRL: return ImGuiKey_LeftCtrl;
    case SDLK_RCTRL: return ImGuiKey_RightCtrl;
    case SDLK_LSHIFT: return ImGuiKey_LeftShift;
    case SDLK_RSHIFT: return ImGuiKey_RightShift;
    case SDLK_LALT: return ImGuiKey_LeftAlt;
    case SDLK_RALT: return ImGuiKey_RightAlt;
    default: return ImGuiKey_None;
    }
}

ImGuiKey KeyFromGamepad(u8 button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return ImGuiKey_GamepadFaceDown;
    case SDL_GAMEPAD_BUTTON_EAST: return ImGuiKey_GamepadFaceRight;
    case SDL_GAMEPAD_BUTTON_WEST: return ImGuiKey_GamepadFaceLeft;
    case SDL_GAMEPAD_BUTTON_NORTH: return ImGuiKey_GamepadFaceUp;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return ImGuiKey_GamepadDpadUp;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return ImGuiKey_GamepadDpadDown;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return ImGuiKey_GamepadDpadLeft;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return ImGuiKey_GamepadDpadRight;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return ImGuiKey_GamepadL1;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return ImGuiKey_GamepadR1;
    case SDL_GAMEPAD_BUTTON_START: return ImGuiKey_GamepadStart;
    case SDL_GAMEPAD_BUTTON_BACK: return ImGuiKey_GamepadBack;
    default: return ImGuiKey_None;
    }
}

float PixelDensity(SDL_WindowID id) {
    SDL_Window* window = SDL_GetWindowFromID(id);
    const float density = window ? SDL_GetWindowPixelDensity(window) : 1.0f;
    return density > 0.0f ? density : 1.0f;
}

// Marks the settings dirty when a widget changed them.
template <typename T>
void Store(std::atomic<T>& target, T value, bool changed) {
    if (changed) {
        target = value;
        dirty = true;
    }
}

void Checkbox(const char* label, std::atomic<bool>& value) {
    bool v = value;
    const bool changed = ImGui::Checkbox(label, &v);
    Store(value, v, changed);
}

// A combo over `count` labels storing an index or a value from `values`.
void Choice(const char* label, std::atomic<int>& target, const char* const* labels, const int* values,
            int count) {
    int current = 0;
    for (int i = 0; i < count; ++i) {
        if ((values ? values[i] : i) == target.load()) current = i;
    }
    if (ImGui::Combo(label, &current, labels, count)) {
        Store(target, values ? values[current] : current, true);
    }
}

// Controller button names in the help text follow GOW3_GLYPHS (run.py sets xbox or nintendo when
// the glyph feature is on); unset is PlayStation. Read once: the environment is fixed for a run.
static const char* PadText(const char* playstation, const char* xbox, const char* nintendo) {
    static const char* style = std::getenv("GOW3_GLYPHS");
    if (!style) return playstation;
    return !std::strcmp(style, "xbox") ? xbox : !std::strcmp(style, "nintendo") ? nintendo : playstation;
}

// The note for the item under the mouse or the gamepad/keyboard focus, shown in the footer.
const char* footer_help = nullptr;

void Help(const char* text) {
    if (text && (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) || ImGui::IsItemFocused())) {
        footer_help = text;
    }
}

// Two-column rows: the name on the left, the control on the right.
bool BeginRows(const char* id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) {
        return false;
    }
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.52f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.48f);
    return true;
}

void Row(const char* label) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::PushID(label);
}

void CheckRow(const char* label, std::atomic<bool>& value, const char* help = nullptr) {
    Row(label);
    Checkbox("##value", value);
    Help(help);
    ImGui::PopID();
}

/// Texture pack folders (texpack\<name>\index.txt next to settings.ini, or GOW3_TEXPACK_ROOT),
/// sorted by name as vk_texture_pack.cpp numbers them; looked up once.
const std::vector<std::string>& TexturePackNames() {
    static const std::vector<std::string> names = [] {
        std::filesystem::path root;
        if (const char* env = std::getenv("GOW3_TEXPACK_ROOT"); env && *env) {
            root = env;
        } else if (const char* config = std::getenv("GOW3_CONFIG"); config && *config) {
            root = std::filesystem::path(config).parent_path() / "texpack";
        } else {
            root = "texpack";
        }
        std::vector<std::string> out;
        std::error_code ec;
        for (const auto& item : std::filesystem::directory_iterator(root, ec)) {
            if (item.is_directory(ec) && std::filesystem::exists(item.path() / "index.txt", ec)) {
                out.push_back(item.path().filename().string());
            }
        }
        std::sort(out.begin(), out.end());
        return out;
    }();
    return names;
}

void ChoiceRow(const char* label, std::atomic<int>& target, const char* const* labels, const int* values,
               int count, const char* help = nullptr) {
    Row(label);
    Choice("##value", target, labels, values, count);
    Help(help);
    ImGui::PopID();
}

void InfoRow(const char* label, const char* text) {
    Row(label);
    ImGui::TextDisabled("%s", text);
    ImGui::PopID();
}

void SliderRow(const char* label, std::atomic<int>& value, int lo, int hi, const char* format, const char* help) {
    Row(label);
    int v = value;
    if (ImGui::SliderInt("##value", &v, lo, hi, format, ImGuiSliderFlags_AlwaysClamp)) {
        Store(value, std::clamp(v, lo, hi), true);
    }
    Help(help);
    ImGui::PopID();
}

const char* UpscalerLabel(int upscaler) {
    switch (upscaler) {
    case Gow3Settings::UpscalerFsr3: return "FSR 3.1";
    case Gow3Settings::UpscalerFsr4: return "FSR 4";
    case Gow3Settings::UpscalerFsr411: return "FSR 4.1.1";
    case Gow3Settings::UpscalerTaa: return "TAA";
    case Gow3Settings::UpscalerDlss: return "DLSS";
    case Gow3Settings::UpscalerXess: return "XeSS";
    default: return "";
    }
}

const Vulkan::Instance* overlay_instance = nullptr; // for the overlay's measurements

// The performance overlay's text with the current settings (also the menu's preview).
std::string OverlayText() {
    namespace P = Gow3PerfStats;
    const auto& s = Gow3Settings::Get();
    const unsigned items = s.overlay_items;
    if ((items & (P::Gpu | P::Cpu | P::Ram | P::Vram)) && overlay_instance) {
        P::Start(*overlay_instance);
    }
    P::Sample sample = P::Latest();
    sample.fps = frame_ms_avg > 0.0f ? 1000.0f / frame_ms_avg : 0.0f;
    sample.frame_ms = frame_ms_avg;
    sample.upscaler = UpscalerLabel(s.upscaler);
    return P::Format(sample, items, s.overlay_layout == 0);
}

constexpr const char* Unsupported = "Unavailable: game version or code signature mismatch.";

void FloatSliderRow(const char* label, std::atomic<float>& value, float lo, float hi, const char* format,
                    const char* help) {
    Row(label);
    float v = value;
    if (ImGui::SliderFloat("##value", &v, lo, hi, format, ImGuiSliderFlags_AlwaysClamp)) {
        Store(value, std::clamp(v, lo, hi), true);
    }
    Help(help);
    ImGui::PopID();
}

// Killzone's cheats (src/cheat_hook.h): the game's own debug switches, which only change the player,
// and the free camera (src/free_camera_hook.h). All apply at once.
void CheatsTab() {
    auto& s = Gow3Settings::Get();
    const auto row = [&](unsigned cheat, const char* label, const char* help) {
        const bool available = (s.cheats_supported.load() & (1u << cheat)) != 0;
        ImGui::BeginDisabled(!available);
        CheckRow(label, s.cheats[cheat], available ? help : Unsupported);
        ImGui::EndDisabled();
    };
    ImGui::SeparatorText("Cheats");
    if (BeginRows("##cheats")) {
        row(GOW3_CHEAT_GOD, "God mode", "The player takes no damage. Enemies and allies are unchanged.");
        row(GOW3_CHEAT_AMMO, "Infinite ammo", "Your reserve ammo and grenades are never used up.");
        row(GOW3_CHEAT_NO_RELOAD, "No reload", "The magazine never empties, so weapons never reload.");
        row(GOW3_CHEAT_SPRINT, "Unlimited sprint", "Stamina refills while you sprint.");
        row(GOW3_CHEAT_ECHO, "Continuous Tactical Echo",
            "An OWL scan keeps pulsing. Use the Tactical Echo once after each load; cooldowns stay.");
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Debug");
    if (BeginRows("##debug")) {
        row(GOW3_CHEAT_CHAPTERS, "Unlock all chapters",
            "Every chapter and section in Chapter Select, at any difficulty. Your save's progress is unchanged.");
        row(GOW3_CHEAT_FREE_CAMERA, "Free camera",
            "F9 toggles, F10 returns to the player. WASD move, Q / E down / up, mouse or arrows look, "
            "Shift faster, Ctrl slower. Gamepad: sticks, L1 / R1 down / up, R2 faster, L2 slower. "
            "The player stands still meanwhile.");
        ImGui::EndTable();
    }
}

// OWL 1.1: the controls, split by device; the sound rows have a tab of their own.
void SoundTab() {
    auto& s = Gow3Settings::Get();
    ImGui::SeparatorText("Sound");
    if (BeginRows("##sound")) {
        if (music_slot.load())
            SliderRow("Music", s.music_volume, 0, 100, "%d%%",
                      "Below 100%, replaces the game's own music volume (its menu stops at 50%). 0% mutes the music.");
        static const char* const sound_labels[] = {"Auto", "Stereo", "7.1 surround"};
        ChoiceRow("Sound output", s.sound_output, sound_labels, nullptr, 3,
                  "Auto: all channels to surround speakers, else stereo. 7.1 surround: for spatial sound on "
                  "headphones; turn on Windows Sonic, Dolby Atmos or DTS Headphone:X in Windows' sound settings "
                  "(without it, stereo). Changes at once.");
        SliderRow("Controller speaker", s.pad_speaker, 0, 100, "%d%%",
                  "Sounds the PS4 sends to the controller's speaker; here they play on your speakers.");
        ImGui::EndTable();
    }
}

void StoreBindings(bool pad, const Gow3Bindings::Values& values) {
    Gow3Settings::SetButtonSpec(pad, Gow3Bindings::Spec(values, pad));
    dirty = true;
}

// The action list with each one's key (GOW3_KEY_MAP): a click waits for the new key or mouse
// button (HandleCaptureEvent). The maps apply at the next pad sample.
void KeyBindings() {
    namespace B = Gow3Bindings;
    static const bool mouse_look = [] {
        const char* env = std::getenv("GOW3_MOUSE_LOOK");
        return env && env[0] == '1';
    }();
    ImGui::SeparatorText("Key bindings");
    ImGui::TextDisabled("Choose an action, then press a key, a mouse button or turn the wheel. Esc cancels.");
    if (capture_refused) {
        ImGui::TextColored(ImVec4(0.85f, 0.72f, 0.45f, 1.0f),
                           "That key is used by the game or the port: press another one.");
    }
    const std::string spec = Gow3Settings::ButtonSpec(false);
    const B::Values values = B::Parse(spec, false);
    for (const B::Group& group : B::Groups) {
        ImGui::TextDisabled("%s", group.title);
        if (!BeginRows(group.title)) {
            continue;
        }
        for (int i = group.first; i < group.first + group.count; ++i) {
            const B::Action& action = B::Actions[i];
            std::string value = values[i];
            // L2 / R2 are on the mouse only with mouse look (runtime_pad.c).
            if (!mouse_look && action.fixed_pad && value == action.key && value.rfind("Mouse", 0) == 0) {
                value.clear();
            }
            Row(action.label);
            const std::string text = " " + (capture_action == i ? std::string("Press a key...  (Esc cancels)")
                                            : value.empty()     ? std::string("-")
                                                                : value) + " ###key";
            if (ImGui::Button(text.c_str(), ImVec2(-FLT_MIN, 0.0f))) {
                capture_action = i;
                capture_refused = false;
            }
            Help("Takes effect at once and is saved for the launcher too. A key used elsewhere swaps places. "
                 "The game's own on-screen key icons may show the old keys until a restart.");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (ImGui::Button("Reset keys to defaults")) {
        capture_action = -1;
        Gow3Settings::SetButtonSpec(false, "");
        dirty = true;
        std::puts("Controls: keys reset to defaults");
    }
    Help("Every key back to its default.");
}

void MouseKeyboardTab() {
    auto& s = Gow3Settings::Get();
    ImGui::SeparatorText("Mouse look");
    if (BeginRows("##mouse")) {
        FloatSliderRow("Sensitivity", s.mouse_sens, 0.2f, 10.0f, "%.1f",
                       "How far the camera turns for the mouse's motion (about 1 is recommended).");
        SliderRow("Fast turns", s.mouse_turn_boost, 1, 12, "x%d",
                  "Raises the game's turn speed limit while the mouse moves (x6 by default).");
        CheckRow("Invert Y axis", s.mouse_invert, "Moving the mouse up looks down.");
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Aiming");
    if (BeginRows("##mouse_aim")) {
        CheckRow("Turn smoothing", s.mouse_look_ramp,
                 "The game eases every turn in, like a thumbstick, so quick flicks turn less. "
                 "Off (default): the view follows the mouse 1:1.");
        CheckRow("Aim assist", s.mouse_aim_assist,
                 "The game slows the view and follows enemies near the crosshair. Off by default for the mouse.");
        SliderRow("Aim-down-sights sensitivity", s.mouse_ads, 20, 300, "%d%%",
                  "Mouse sensitivity while aiming down sights, against Sensitivity. 100% by default.");
        SliderRow("Sprint turn speed", s.mouse_sprint_turn, 100, 500, "%d%%",
                  "Turning while sprinting. 100%: the game's own, slower turns.");
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Mouse look on or off: in the launcher (Controls).");
    ImGui::TextDisabled("OWL drone: hold Delete and move the mouse (a finger on the touchpad).");
    KeyBindings();
}

// The controller button of each action (GOW3_PAD_MAP), as the launcher's lists.
void PadMapping() {
    namespace B = Gow3Bindings;
    static const std::array<const char*, B::PadButtonCount> labels = [] {
        std::array<const char*, B::PadButtonCount> out{};
        for (int i = 0; i < B::PadButtonCount; ++i) out[i] = B::PadButtons[i].label;
        return out;
    }();
    ImGui::SeparatorText("Button mapping");
    B::Values values = B::Parse(Gow3Settings::ButtonSpec(true), true);
    if (BeginRows("##pad_map")) {
        for (int i = 0; i < B::ActionCount; ++i) {
            const B::Action& action = B::Actions[i];
            if (action.fixed_pad) {
                continue; // the triggers and the left stick
            }
            int current = -1;
            for (int b = 0; b < B::PadButtonCount; ++b) {
                if (values[i] == B::PadButtons[b].value) current = b;
            }
            Row(action.label);
            if (ImGui::BeginCombo("##value", current >= 0 ? labels[current] : values[i].c_str())) {
                for (int b = 0; b < B::PadButtonCount; ++b) {
                    if (ImGui::Selectable(labels[b], b == current) && b != current) {
                        values[i] = B::PadButtons[b].value;
                        StoreBindings(true, values);
                        std::printf("Controls: controller %s = %s\n", action.name, B::PadButtons[b].value);
                    }
                }
                ImGui::EndCombo();
            }
            Help("The controller button that does this. Takes effect at once; saved for the launcher too.");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (ImGui::Button("Reset buttons to defaults")) {
        Gow3Settings::SetButtonSpec(true, "");
        dirty = true;
        std::puts("Controls: controller buttons reset to defaults");
    }
    Help("Every controller button back to its default.");
}

// OWL, DualSense (src/runtime_pad_ds5.c): the triggers' feel and the player lights. Rows of the
// "Vibration and triggers" table.
void DualSenseRows() {
    auto& s = Gow3Settings::Get();
    static const char* const style_labels[] = {"Even (every weapon)", "Per weapon"};
    ImGui::BeginDisabled(s.adaptive_triggers.load() <= 0);
    ChoiceRow("Trigger feel", s.adaptive_trigger_style, style_labels, nullptr, Gow3Settings::TriggerStyleCount,
              "Even: the same smooth pull on L2 and R2. Per weapon: R2 follows your gun (a break for single "
              "shots, a heavy wall for shotguns and launchers, a buzz with an automatic's shots) and L2 pulls "
              "lightly for aiming. A new gun's feel starts with its first shot.");
    ImGui::EndDisabled();
    static const char* const light_labels[] = {"Player number", "Ammo", "Health"};
    ChoiceRow("Player lights", s.player_lights, light_labels, nullptr, Gow3Settings::PlayerLightsCount,
              "DualSense: the five small lights under the touchpad. Player number: as usual. Ammo: the "
              "magazine, full = five. Health: what the light bar shows (green to red), full = five.");
}

void LightStripRows() {
    auto& s = Gow3Settings::Get();
    ImGui::SeparatorText("Light strip");
    if (!BeginRows("##light")) {
        return;
    }
    static const char* const mode_labels[] = {"Game colours", "Custom colour", "Off"};
    ChoiceRow("Light strip", s.light_strip, mode_labels, nullptr, Gow3Settings::LightStripCount,
              "DualSense, DualShock 4. Game colours: what the game sends. Custom colour: always yours. "
              "Off: dark. Changes at once.");
    ImGui::BeginDisabled(s.light_strip != Gow3Settings::LightStripCustom);
    const uint32_t stored = s.light_strip_color.load();
    float color[3] = {float(stored >> 16 & 0xff) / 255.0f, float(stored >> 8 & 0xff) / 255.0f,
                      float(stored & 0xff) / 255.0f};
    Row("Colour");
    if (ImGui::ColorEdit3("##value", color, ImGuiColorEditFlags_Uint8)) {
        const auto byte = [](float v) { return uint32_t(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        Store(s.light_strip_color, byte(color[0]) << 16 | byte(color[1]) << 8 | byte(color[2]), true);
    }
    Help("The light strip's colour with Custom colour. A darker colour is a dimmer light.");
    ImGui::PopID();
    Row("Presets");
    static constexpr struct { const char* name; uint32_t color; } presets[] = {
        {"Helghast red", Gow3Settings::LightStripDefaultColor}, {"VSA blue", 0x005AFF}, {"White", 0xFFFFFF}};
    for (int i = 0; i < 3; ++i) {
        if (i) {
            ImGui::SameLine();
        }
        if (ImGui::Button(presets[i].name)) {
            Store(s.light_strip_color, presets[i].color, true);
        }
        Help("The light strip's colour with Custom colour.");
    }
    ImGui::PopID();
    ImGui::EndDisabled();
    ImGui::EndTable();
}

void ControllerTab() {
    auto& s = Gow3Settings::Get();
    ImGui::SeparatorText("Sticks");
    if (BeginRows("##sticks")) {
        CheckRow("OWL stick aiming", s.pad_look,
                 "Right stick turns in step with how far you push it (like the mouse). Off: the game's own curve, "
                 "slow until the stick reaches its edge.");
        ImGui::BeginDisabled(!s.pad_look.load());
        SliderRow("Stick sensitivity", s.pad_look_sens, 20, 400, "%d%%", "How fast the view turns at full deflection.");
        SliderRow("Stick response curve", s.pad_look_curve, 10, 30, "%d",
                  "10: linear. Higher: finer aim near the centre, faster at the edge. 16 by default.");
        ImGui::EndDisabled();
        SliderRow("Stick dead zone", s.pad_dead_zone, 0, 30, "%d%%",
                  "Raise it if the camera or character moves on its own (worn stick).");
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Aiming");
    if (BeginRows("##pad_aim")) {
        CheckRow("Turn smoothing", s.pad_look_ramp,
                 "The game eases every turn in. On (default): as on PS4. Off: the view answers the stick at once.");
        CheckRow("Aim assist", s.pad_aim_assist,
                 "The game slows the view and follows enemies near the crosshair. On by default for the controller.");
        SliderRow("Aim-down-sights sensitivity", s.pad_ads, 20, 300, "%d%%",
                  "Stick sensitivity while aiming down sights (L2). 100% by default. Needs OWL stick aiming.");
        SliderRow("Sprint turn speed", s.pad_sprint_turn, 100, 500, "%d%%",
                  "Turning while sprinting. 100%: the game's own, slower turns.");
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Vibration and triggers");
    if (BeginRows("##rumble")) {
        SliderRow("Vibration", s.vibration, 0, 100, "%d%%", "0% turns vibration off.");
        static const char* const trigger_labels[] = {"Off", "Light", "Medium", "Strong"};
        ChoiceRow("Adaptive triggers", s.adaptive_triggers, trigger_labels, nullptr, 4,
                  "OWL, DualSense: resistance on L2 and R2, and how strong it is. Off by default.");
        DualSenseRows();
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Gyro");
    if (BeginRows("##gyro")) {
        static const char* const gyro_labels[] = {"Off", "While aiming (L2)", "Always"};
        ChoiceRow("Gyro aiming", s.gyro_aim, gyro_labels, nullptr, 3,
                  "OWL: turn the controller to aim (DualSense, DualShock 4). Needs mouse look on "
                  "in the launcher (it uses the same direct aim).");
        FloatSliderRow("Gyro sensitivity", s.gyro_sens, 0.2f, 4.0f, "%.1f",
                       "How far the camera turns for the controller's turn.");
        CheckRow("Invert gyro up/down", s.gyro_invert, "Tilting the controller up looks down.");
        ImGui::EndTable();
    }
    LightStripRows();
    PadMapping();
    ImGui::SeparatorText("Port menu");
    if (BeginRows("##port_menu")) {
        CheckRow(PadText("Hold Share for the quick menu", "Hold View for the quick menu",
                         "Hold - for the quick menu"),
                 s.quick_menu,
                 "Holding it about a second opens Resume / Settings / Exit game; a short press still "
                 "clicks the touchpad.");
        static const char* const combo_labels[] = {"R3 + L2", "L3 + R3", "Share + Options", "None (Insert only)"};
        ChoiceRow("Menu shortcut", s.menu_combo, combo_labels, nullptr, 4,
                  "Controller buttons that open this menu.");
        CheckRow("Tips at startup", s.quick_menu_hint,
                 "A short note when the game starts: the OWL (hold Delete and move the mouse) and the quick menu.");
        ImGui::EndTable();
    }
}

// Field of view, camera shake and the button icons of the HUD (Image tab).
void CameraAndHudRows() {
    auto& s = Gow3Settings::Get();
    ImGui::SeparatorText("Camera");
    if (BeginRows("##camera")) {
        const bool fov_ready = fov_cell.load() != nullptr;
        ImGui::BeginDisabled(!fov_ready);
        Row("Field of view (FOV)");
        int fov = s.fov;
        if (ImGui::SliderInt("##value", &fov, 80, 200, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
            fov = std::clamp((fov + 2) / 5 * 5, 80, 200);
            Store(s.fov, fov, fov != s.fov.load());
            ApplyFov();
        }
        Help(fov_ready ? "Percent of the game's horizontal field of view (100% = as on PS4); aiming zoom "
                         "widens in the same proportion."
                       : "Unavailable: the game's camera code was not found in this eboot.bin.");
        ImGui::PopID();
        ImGui::EndDisabled();
        const bool shake_ready = shake_cell.load() != nullptr;
        ImGui::BeginDisabled(!shake_ready);
        CheckRow("Camera shake", s.camera_shake,
                 shake_ready ? "Shaking from explosions, hits and the like. Weapon recoil stays."
                             : "Unavailable: the game's camera code was not found in this eboot.bin.");
        ImGui::EndDisabled();
        ImGui::EndTable();
    }
    ImGui::SeparatorText("HUD");
    if (BeginRows("##prompts")) {
        static const char* const prompt_labels[] = {"Automatic", "Keyboard and mouse", "PS4", "Xbox",
                                                    "DualSense (PS5)", "Nintendo"};
        ChoiceRow("Button prompts", s.prompt_style, prompt_labels, nullptr, 6,
                  "Gameplay button icons: the keys bound to them (Mouse & keyboard tab), or your "
                  "controller's buttons. Automatic follows the last device used: DualShock 4 shows PS4, "
                  "DualSense PS5, Nintendo controllers their letters (A right, B bottom), Xbox, Steam and "
                  "any other one Xbox. Sticks keep their PS4 icons.");
        ImGui::EndTable();
    }
}

// Upscaler quality modes: the scene size of a mode at the output the launcher started FSR / DLSS
// at (GOW3_OUTPUT_RES), as the launcher's table.
Gow3Settings::SceneSize QualitySceneSize(int quality) {
    static const std::array<int, 2> output = [] {
        int w = 1920, h = 1080;
        if (const char* env = std::getenv("GOW3_OUTPUT_RES")) std::sscanf(env, "%dx%d", &w, &h);
        return std::array<int, 2>{w, h};
    }();
    return Gow3Settings::UpscaleSceneSize(quality, output[0], output[1]);
}

bool ReducedScene(Gow3Settings::SceneSize size) {
    return size.width < 1920 || size.height < 1080;
}

// A reduced scene size switches live once the game started with one (the cell exists); Native
// and a first reduced size need the launcher (GOW3_RENDER_RES), so a restart.
bool QualityNeedsRestart() {
    const auto& s = Gow3Settings::Get();
    const auto size = QualitySceneSize(s.upscale_quality);
    const auto startup = QualitySceneSize(s.startup_upscale_quality);
    const bool same = size.width == startup.width && size.height == startup.height;
    return !same && !(scene_size_cell.load() && ReducedScene(size));
    // (Full resolution, like Native, takes a restart: above 1080p the loader grows the game's
    // video memory at start; back to the size this launch started at switches at once.)
}

void QualityRow() {
    auto& s = Gow3Settings::Get();
    static const std::array<std::string, Gow3Settings::UpscaleQualityCount> names = [] {
        static const char* const base[] = {"Native", "Quality", "Balanced", "Performance", "Ultra performance",
                                           "Full resolution (DLAA)"};
        std::array<std::string, Gow3Settings::UpscaleQualityCount> out;
        for (int q = 0; q < Gow3Settings::UpscaleQualityCount; ++q) {
            const auto size = QualitySceneSize(q);
            out[q] = std::string(base[q]) + " (" + std::to_string(size.width) + "x" + std::to_string(size.height) + ")";
        }
        return out;
    }();
    static const std::array<const char*, Gow3Settings::UpscaleQualityCount> labels = [] {
        std::array<const char*, Gow3Settings::UpscaleQualityCount> out;
        for (int q = 0; q < Gow3Settings::UpscaleQualityCount; ++q) out[q] = names[q].c_str();
        return out;
    }();
    ChoiceRow("Upscaling quality", s.upscale_quality, labels.data(), nullptr, Gow3Settings::UpscaleQualityCount,
              scene_size_cell.load()
                  ? "The 3D scene drawn smaller, rebuilt by FSR / DLSS: more FPS when the graphics card is "
                    "the limit, a softer image. Between the reduced modes it switches at once; Native "
                    "needs a restart."
                  : "The 3D scene drawn smaller, rebuilt by FSR / DLSS: more FPS when the graphics card is "
                    "the limit, a softer image. Applied on restart (this launch started at Native); "
                    "after that the reduced modes switch at once.");
}

// Killzone: upscaler and frame generation. Inside an upscaler session (the launcher started the
// game through FSR / DLSS) both switch live; frame generation turned on from off needs a restart
// (the swapchain is made for it). The launcher adopts the choice (upscaling_from_menu).
void UpscalingSection() {
    auto& s = Gow3Settings::Get();
    static const bool session = [] {
        const char* output = std::getenv("GOW3_OUTPUT_RES");
        const char* upscaler = std::getenv("GOW3_UPSCALER");
        return output && *output && upscaler && std::strcmp(upscaler, "none") != 0 &&
               std::strcmp(upscaler, "off") != 0;
    }();
    ImGui::SeparatorText("Upscaling and frame generation");
    if (!BeginRows("##upscaling")) {
        return;
    }
    if (session) {
        // FSR 4 (v07 INT8 model) when the card runs it; its shaders come from the launcher download
        // (fsr4_shaders) and a missing file falls back to FSR 3.1 (fsr4_problem says why).
        const bool dlss = s.dlss_supported.load();
        const char* labels[4] = {"FSR 3.1"};
        int values[4] = {Gow3Settings::UpscalerFsr3};
        int count = 1;
        if (s.fsr4_supported.load()) {
            labels[count] = "FSR 4";
            values[count++] = Gow3Settings::UpscalerFsr4;
        }
        if (dlss) {
            labels[count] = "DLSS";
            values[count++] = Gow3Settings::UpscalerDlss;
        }
        // OWL: XeSS only in a session the launcher started with it (its libxess.dll folder).
        if (s.xess_supported.load()) {
            labels[count] = "XeSS";
            values[count++] = Gow3Settings::UpscalerXess;
        }
        const int before = s.upscaler;
        ChoiceRow("Upscaler", s.upscaler, labels, values, count,
                  dlss ? "Switches at once." : "DLSS needs an NVIDIA RTX card and its files.");
        if (s.upscaler != before) {
            s.upscaling_from_menu = true;
        }
        if (const char* problem = s.fsr4_problem.load()) {
            InfoRow("", problem);
        }
        if (const char* problem = s.xess_problem.load()) {
            InfoRow("", problem);
        }
        if (dlss && s.upscaler == Gow3Settings::UpscalerDlss) {
            static const char* const preset_labels[] = {"Driver default", "J", "K", "L", "M"};
            static const int preset_values[] = {0, 10, 11, 12, 13};
            ChoiceRow("DLSS preset", s.dlss_preset, preset_labels, preset_values, 5,
                      "OWL: which DLSS model to use. K: sharpest detail, costs more. J: like K, "
                      "can flicker more. L and M: newest models. Switches at once.");
        }
        QualityRow();
    } else {
        InfoRow("Upscaler", "Off (1080p): choose FSR or DLSS in the launcher");
    }
    const bool dlssg = s.dlssg_max_multiplier.load() >= 2;
    const char* const fg_labels[] = {"Off", "FSR 3.1", "DLSS"};
    const int fg_values[] = {Gow3Settings::FrameGenOff, Gow3Settings::FrameGenFsr3, Gow3Settings::FrameGenDlss};
    const int before = s.frame_gen;
    ChoiceRow("Frame generation", s.frame_gen, fg_labels, fg_values, dlssg ? 3 : 2,
              s.startup_frame_gen == Gow3Settings::FrameGenOff
                  ? "Turning it on needs a restart. Doubles the frames shown; best above 60 FPS. "
                    "The frame rate limit counts the frames shown. HDR output is off with it."
                  : "Switches at once. Doubles the frames shown; best above 60 FPS. The frame rate "
                    "limit counts the frames shown. HDR output is off with it.");
    if (s.frame_gen != before) {
        s.upscaling_from_menu = true;
    }
    if (s.frame_gen == Gow3Settings::FrameGenDlss && dlssg) {
        // DLSS multi frame generation (GeForce RTX 50) makes up to three frames per game frame;
        // RTX 40 makes one. Only the GPU's own choices are offered; with one the row is greyed.
        const int most = std::clamp(s.dlssg_max_multiplier.load(), 2, 4);
        static const char* const multiplier_labels[] = {"2x", "3x", "4x"};
        static const int multiplier_values[] = {2, 3, 4};
        const int multiplier_before = s.frame_gen_multiplier;
        ImGui::BeginDisabled(most <= 2);
        ChoiceRow("Frames generated", s.frame_gen_multiplier, multiplier_labels, multiplier_values,
                  most - 1,
                  most > 2 ? "How many frames are shown per game frame: 2x makes one, 3x two, 4x "
                             "three. More is smoother but adds a little delay; the frame rate limit "
                             "counts the frames shown. Switches at once."
                           : "Only 2x on this card: 3x and 4x (DLSS multi frame generation) need a "
                             "GeForce RTX 50.");
        ImGui::EndDisabled();
        if (s.frame_gen_multiplier != multiplier_before) {
            s.upscaling_from_menu = true;
        }
    }
    if (const char* problem = s.frame_gen_problem.load()) {
        InfoRow("", problem);
    }
    ImGui::EndTable();
}

void ImageTab() {
    namespace G = Gow3Graphics;
    auto& s = Gow3Settings::Get();
    ImGui::SeparatorText("Display");
    if (BeginRows("##display")) {
        ChoiceRow("Display mode", s.display_mode, G::DisplayModeNames.data(), nullptr, G::DisplayModeCount,
                  "Windowed, borderless window or exclusive fullscreen.");
        // Read before the combo: a pick made now is applied by the swapchain at the next frame.
        const int present = s.present_mode, present_used = s.present_mode_used;
        static const char* const present_labels[] = {"Auto", "VSync (FIFO)", "Mailbox", "Immediate"};
        ChoiceRow("Present mode", s.present_mode, present_labels, nullptr, Gow3Settings::PresentModeCount,
                  "How frames reach the screen. Auto follows VSync below. FIFO: VSync. Mailbox: no "
                  "tearing, less delay. Immediate: least delay, can tear (usual with G-Sync / FreeSync "
                  "and a frame limit).");
        if (present != Gow3Settings::PresentAuto && present_used != Gow3Settings::PresentAuto &&
            present_used != present) {
            InfoRow("", present_used == Gow3Settings::PresentMailbox
                            ? "Not offered by this display: using Mailbox."
                            : "Not offered by this display: using VSync (FIFO).");
        }
        ImGui::BeginDisabled(present != Gow3Settings::PresentAuto);
        CheckRow("VSync", s.vsync,
                 present != Gow3Settings::PresentAuto
                     ? "Not used: Present mode decides. Set it to Auto to use this."
                     : "Waits for the monitor: no tearing, a little more input delay.");
        ImGui::EndDisabled();
        CheckRow("Frame pacer", s.frame_pacer,
                 "Shows frames at an even rhythm instead of as soon as they are ready: less judder, "
                 "up to one monitor refresh of extra delay.");
        CheckRow("Fast loading", s.fast_loading,
                 "No frame limit on loading screens, so they finish sooner.");
        if (s.reflex_supported) {
            static const char* const reflex_labels[] = {"Off", "On", "On + Boost"};
            ChoiceRow("NVIDIA Reflex", s.reflex, reflex_labels, nullptr, 3,
                      "Lower input delay when the frame limit is reached (at 60 FPS about 54 -> 31 ms); "
                      "frames can be slightly less even. No effect while the GPU limits the frame "
                      "rate. Boost also keeps the GPU clocks up (more power).");
        }
        if (s.hdr_available) {
            CheckRow("HDR output", s.hdr_output,
                     "Sends the game's picture to an HDR display (HDR10): white at the paper white "
                     "level below, deeper blacks than Windows' own SDR-in-HDR. Turn HDR on in "
                     "Windows display settings first. While frame generation is on, HDR output is off.");
            ImGui::BeginDisabled(!s.hdr_output);
            SliderRow("HDR paper white", s.hdr_paper_white, 80, 500, "%d nits",
                      "Brightness of white text and the sky's ordinary brightness: raise it in a bright room.");
            SliderRow("HDR highlight boost", s.hdr_boost, 0, 100, "%d%%",
                      "Stretches the brightest parts toward the peak below. With DLSS or FSR the "
                      "HUD stays at paper white; without an upscaler its whites get brighter "
                      "too. 0% = the picture as in SDR, at paper white.");
            ImGui::BeginDisabled(s.hdr_boost == 0);
            SliderRow("HDR peak brightness", s.hdr_peak, 400, 4000, "%d nits",
                      "Your display's peak brightness (e.g. 1000): where boosted highlights end.");
            ImGui::EndDisabled();
            ImGui::EndDisabled();
        }
        ImGui::EndTable();
    }
    CameraAndHudRows();
    const int iw = s.image_width, ih = s.image_height, ww = s.window_width, wh = s.window_height;
    const bool downscaling = iw > ww || ih > wh;
    const bool rcas_blocked = s.rcas && !s.rcas_applied;
    ImGui::SeparatorText("Sharpening");
    if (BeginRows("##scaling")) {
        CheckRow("Upscaling (FSR 1)", s.fsr1,
                 "AMD FSR 1 when the window is larger than the game's 1080p image (1440p, 4K): "
                 "sharper than plain stretching. No effect at 1080p.");
        ImGui::BeginDisabled(rcas_blocked);
        CheckRow("Sharpening (RCAS)", s.rcas,
                 rcas_blocked && downscaling ? "No effect: the game's image is larger than the window."
                 : rcas_blocked              ? "No effect: the game's image is smaller than the window."
                                             : "Sharpens the final image.");
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!s.rcas || rcas_blocked);
        SliderRow("Sharpening strength", s.rcas_strength, 0, 100, "%d%%", "How strong the sharpening is.");
        ImGui::EndDisabled();
        const bool smaa_blocked = s.smaa && !s.smaa_applied;
        CheckRow("Anti-aliasing (SMAA)", s.smaa,
                 smaa_blocked ? "No effect: DLSS or FSR already smooths edges."
                              : "Smooths jagged edges of the game's picture (SMAA 1x). For play "
                                "without DLSS or FSR; costs well under 1 ms.");
        ImGui::EndTable();
    }
    UpscalingSection();
    ImGui::SeparatorText("Textures");
    if (BeginRows("##texture_live")) {
        // The launcher's steps (MIP_BIASES), so both show the same value.
        static constexpr float biases[] = {-2.0f, -1.0f, -0.5f, 0.0f, 0.5f, 1.0f, 2.0f};
        static const char* const labels[] = {"Sharpest (-2.0)", "Sharper (-1.0)", "Sharp (-0.5)",
                                             "Game default (0)", "Soft (+0.5)", "Softer (+1.0)",
                                             "Softest (+2.0)"};
        int current = 0;
        for (int i = 1; i < 7; ++i) {
            if (std::abs(biases[i] - s.mip_lod_bias) < std::abs(biases[current] - s.mip_lod_bias)) current = i;
        }
        Row("Texture sharpness (LOD bias)");
        if (ImGui::Combo("##value", &current, labels, 7)) {
            Store(s.mip_lod_bias, biases[current], true);
        }
        Help("Sharper: crisper textures at a distance, a little more shimmer. Softer: smoother.");
        ImGui::PopID();
        const auto& packs = TexturePackNames();
        std::vector<const char*> pack_labels{"Off"};
        for (const auto& name : packs) pack_labels.push_back(name.c_str());
        int pack = std::clamp(s.texture_pack.load(), 0, int(packs.size()));
        Row("Texture pack");
        ImGui::BeginDisabled(packs.empty());
        if (ImGui::Combo("##value", &pack, pack_labels.data(), int(pack_labels.size()))) {
            Store(s.texture_pack, pack, true);
        }
        ImGui::EndDisabled();
        Help(packs.empty() ? "No pack installed: packs go in the texpack folder next to "
                             "settings.ini (one folder per pack, with its index.txt)."
                           : "Higher-resolution textures (AI upscaled colour textures) in place "
                             "of the game's. Switches at once; loads in the background.");
        ImGui::PopID();
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Level of detail");
    if (BeginRows("##lod_live")) {
        ImGui::BeginDisabled(lod_cell.load() == nullptr);
        Row("Detail distance (LOD)");
        int lod = s.lod_distance;
        if (ImGui::SliderInt("##value", &lod, 50, 300, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
            lod = std::clamp((lod + 5) / 10 * 10, 50, 300);
            Store(s.lod_distance, lod, lod != s.lod_distance.load());
        }
        Help(lod_cell.load() ? "How far models keep their detailed versions (100% = as on PS4). Higher: "
                               "less pop-in of characters and objects, more GPU and CPU work. Lower: "
                               "faster, detail drops sooner."
                             : "Unavailable: the game's LOD code was not found in this eboot.bin.");
        ImGui::PopID();
        ImGui::EndDisabled();
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Effects (applied on restart)");
    if (BeginRows("##effects")) {
        CheckRow("Motion blur", s.motion_blur, "Blur of fast camera and object motion.");
        CheckRow("Depth of field", s.depth_of_field,
                 "Out-of-focus background when aiming and in cutscenes.");
        CheckRow("Bloom", s.bloom, "Glow around bright lights.");
        CheckRow("Film grain", s.film_grain, "The game's grain over the image.");
        ImGui::EndTable();
    }
    // The launcher's graphics presets (kzsf_launcher.py PRESET_VALUES), applied in one click.
    ImGui::SeparatorText("Graphics preset");
    if (BeginRows("##preset")) {
        Row("Apply");
        static const char* const names[] = {"Low", "Medium", "High", "Ultra"};
        static const int quality[] = {3, 2, 1, 5};  // performance, balanced, quality, full
        static const int aniso[] = {4, 8, 16, 16};
        static const int lod[] = {75, 100, 150, 300};
        for (int i = 0; i < 4; ++i) {
            if (i) {
                ImGui::SameLine();
            }
            if (ImGui::Button(names[i])) {
                Store(s.upscale_quality, quality[i], true);
                Store(s.anisotropy, aniso[i], true);
                Store(s.mip_lod_bias, 0.0f, true);
                Store(s.lod_distance, lod[i], true);
            }
        }
        Help("The launcher's presets: FSR / DLSS quality, anisotropic filtering, texture sharpness "
             "and detail distance. Ultra renders the scene at full resolution (DLAA). Some changes "
             "apply on restart.");
        ImGui::PopID();
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Textures (applied on restart)");
    if (BeginRows("##textures")) {
        static const char* const anisotropy_labels[] = {"Game default", "2x", "4x", "8x", "16x"};
        ChoiceRow("Anisotropic filtering", s.anisotropy, anisotropy_labels, G::Anisotropies.data(),
                  int(G::Anisotropies.size()),
                  "Sharper floors and walls seen at an angle. Little cost on most GPUs.");
        ImGui::EndTable();
    }
    ImGui::TextDisabled("F12 saves a screenshot to the screenshots folder.");
    ImGui::SeparatorText("Information");
    if (BeginRows("##image_info")) {
        char text[96];
        std::snprintf(text, sizeof(text), "%d x %d", iw, ih);
        InfoRow("Game image", text);
        std::snprintf(text, sizeof(text), "%d x %d", ww, wh);
        InfoRow("Window", text);
        InfoRow("Sharpening", s.rcas_applied ? "applied" : "not applied");
        ImGui::EndTable();
    }
}

void PerformanceTab() {
    namespace G = Gow3Graphics;
    auto& s = Gow3Settings::Get();
    ImGui::SeparatorText("Live");
    if (BeginRows("##live")) {
        static const char* const fps_labels[] = {"30", "60", "120", "144", "240", "Unlimited"};
        ChoiceRow("Frame rate limit", s.fps_limit, fps_labels, G::FpsLimits.data(), int(G::FpsLimits.size()),
                  s.frame_gen != Gow3Settings::FrameGenOff
                      ? "Caps the frames shown, generated ones included: the game itself runs at "
                        "half of it with 2x frame generation (a third with 3x, a quarter with 4x)."
                      : "Caps the frame rate.");
        // gow3: a vblank-paced session (launcher 30 / 60) cannot go above 60 live.
        static const bool vblank_paced = [] {
            const char* v = std::getenv("GOW3_VBLANK_HZ");
            return !v || std::atoi(v) > 0;
        }();
        if (vblank_paced && (s.fps_limit == 0 || s.fps_limit > 60)) {
            InfoRow("Effective limit", "60 FPS: choose 120 / 144 / 240 / Unlimited in the launcher");
        }
        static const char* const queued_labels[] = {"1 (lowest latency)", "2", "Unlimited"};
        ChoiceRow("Frames queued", s.frames_queued, queued_labels, G::FramesQueued.data(),
                  int(G::FramesQueued.size()), "More frames queued: steadier FPS, slower response to input.");
        CheckRow("Compile new shaders in the background", s.async_shaders,
                 "Fewer stutters in new areas; an object or effect may appear a moment later.");
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Applied on restart");
    if (BeginRows("##restart")) {
        static const bool game_patches = [] {
            const char* env = std::getenv("GOW3_PATCHES_ONLY");
            return env && env[0] == '1';
        }();
        if (game_patches) {
        // Killzone: above 1080p the launcher's new method has the port draw at GOW3_OUTPUT_RES while
        // the game stays at 1080p; the patch's row would wrongly read "Native" and mix both methods.
        static const char* const port_output = [] {
            const char* env = std::getenv("GOW3_OUTPUT_RES");
            return env && *env && std::strcmp(env, "1920x1080") != 0 ? env : nullptr;
        }();
        // Upscaler quality modes: the 3D scene at GOW3_RENDER_RES (src/scene_res_hook.h).
        static const char* const scene_size = [] {
            const char* env = std::getenv("GOW3_RENDER_RES");
            return env && *env && std::strcmp(env, "1920x1080") != 0 ? env : nullptr;
        }();
        if (port_output || scene_size) {
            char text[128];
            int w = 0, h = 0, sw = 0, sh = 0;
            std::sscanf(port_output ? port_output : "1920x1080", "%dx%d", &w, &h);
            if (scene_size && std::sscanf(scene_size, "%dx%d", &sw, &sh) == 2) {
                // The size the upscaler gets now (the quality mode can change it live).
                sw = s.active_render_width.load();
                sh = s.active_render_height.load();
                std::snprintf(text, sizeof(text), "%d x %d scene, %d x %d output (quality mode)", sw, sh, w, h);
            } else {
                std::snprintf(text, sizeof(text), "%d x %d (port; change it in the launcher)", w, h);
            }
            InfoRow("Render resolution", text);
        } else {
        // The 720p patch (run.py sets GOW3_GAME_720P) is the only classic game resolution left:
        // sizes above 1080p go through the launcher (output resolution + FSR / DLSS quality).
        const char* game_720p = std::getenv("GOW3_GAME_720P");
        if (game_720p && game_720p[0] == '1') {
            InfoRow("Render resolution", "1280 x 720 (low-end GPUs; change it in the launcher)");
        } else {
            InfoRow("Render resolution", "1920 x 1080 (higher: launcher > Graphics)");
        }
        }
        }
        CheckRow("Game reads GPU data without waiting", s.stale_readback,
                 "Big FPS gain. Switch it off if lighting or objects look wrong.");
        CheckRow("Deferred GPU readbacks", s.deferred_readback,
                 "Fewer waits for the GPU. Switch it off if textures or shadows look wrong.");
        ImGui::EndTable();
    }
}

void OverlayTab() {
    namespace P = Gow3PerfStats;
    auto& s = Gow3Settings::Get();
    if (BeginRows("##overlay_on")) {
        CheckRow("Show overlay", s.show_fps, "The performance overlay in a corner of the screen.");
        static const char* const owl_labels[] = {"Off", "On (experimental)"};
        ChoiceRow("OWL tab in the game's Options", s.owl_menu, owl_labels, nullptr, 2,
                  "Experimental: an OWL tab in the game's own Options (pause menu and main menu Settings) "
                  "with the launcher's settings (grouped as in the launcher) and Check my setup. Applies on the next launch.");
        ImGui::EndTable();
    }
    ImGui::BeginDisabled(!s.show_fps);
    ImGui::SeparatorText("What to show");
    if (ImGui::BeginTable("##overlay_items", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableNextColumn();
        static const char* const names[] = {"FPS", "Frametime", "Upscaler", "GPU (name and use)", "CPU (game)",
                                            "RAM (game / total)", "VRAM (used / available)"};
        for (unsigned item = 0; item < 7; ++item) {
            const unsigned bit = 1u << item;
            bool on = (s.overlay_items & bit) != 0;
            if (ImGui::Checkbox(names[item], &on)) {
                s.overlay_items = on ? (s.overlay_items | bit) : (s.overlay_items & ~bit);
                dirty = true;
            }
        }
        ImGui::TableNextColumn();
        ImGui::TextDisabled("Preview");
        ImGui::BeginChild("##preview", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        ImGui::SetWindowFontScale(s.overlay_scale / 100.0f);
        const std::string text = OverlayText();
        ImGui::TextUnformatted(text.empty() ? "(nothing selected)" : text.c_str());
        ImGui::SetWindowFontScale(1.0f);
        ImGui::EndChild();
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Appearance");
    if (BeginRows("##appearance")) {
        SliderRow("Font size", s.overlay_scale, 50, 300, "%d%%", "Size of the overlay text.");
        static const char* const corners[] = {"Top left", "Top right", "Bottom left", "Bottom right"};
        ChoiceRow("Corner", s.overlay_corner, corners, nullptr, 4, "Where the overlay sits.");
        SliderRow("Background opacity", s.overlay_opacity, 0, 100, "%d%%", "0% is no background.");
        static const char* const layouts[] = {"One line", "One item per line"};
        ChoiceRow("Layout", s.overlay_layout, layouts, nullptr, 2, "Items side by side or stacked.");
        ImGui::EndTable();
    }
    ImGui::EndDisabled();
    ImGui::SeparatorText("About");
    if (BeginRows("##about")) {
        const auto& elf = Common::ElfInfo::Instance();
        char text[160];
        std::snprintf(text, sizeof(text), "%.*s v%.*s", int(elf.GameSerial().size()), elf.GameSerial().data(),
                      int(elf.AppVer().size()), elf.AppVer().data());
        InfoRow("Game", text);
        const u32 total = background_total;
        if (total) {
            std::snprintf(text, sizeof(text), "loading %u%%", u32(u64(background_done) * 100 / total));
        } else {
            std::snprintf(text, sizeof(text), "ready");
        }
        InfoRow("Shader cache", text);
        std::string hooks;
        const auto add = [&](bool on, const char* name) {
            if (on) {
                hooks += hooks.empty() ? name : std::string(", ") + name;
            }
        };
        add(s.cheats_supported.load() != 0, "cheats");
        InfoRow("Game hooks", hooks.empty() ? "none" : hooks.c_str());
        ImGui::EndTable();
    }
}

// A small trophy cup drawn with ImGui shapes (no artwork): bronze, silver, gold or platinum
// ('?': grade unknown, grey), `size` pixels square with its top left at `origin`.
void DrawCup(ImDrawList* draw, ImVec2 origin, float size, char grade) {
    ImU32 body = IM_COL32(150, 150, 156, 255), shade = IM_COL32(104, 104, 110, 255), shine = IM_COL32(210, 210, 214, 255);
    switch (grade) {
    case 'B': body = IM_COL32(205, 127, 50, 255); shade = IM_COL32(150, 86, 30, 255); shine = IM_COL32(240, 176, 110, 255); break;
    case 'S': body = IM_COL32(196, 200, 210, 255); shade = IM_COL32(128, 132, 146, 255); shine = IM_COL32(244, 246, 250, 255); break;
    case 'G': body = IM_COL32(242, 190, 48, 255); shade = IM_COL32(184, 134, 18, 255); shine = IM_COL32(255, 232, 140, 255); break;
    case 'P': body = IM_COL32(150, 214, 240, 255); shade = IM_COL32(86, 150, 196, 255); shine = IM_COL32(236, 250, 255, 255); break;
    default: break;
    }
    const auto at = [&](float x, float y) { return ImVec2(origin.x + x * size, origin.y + y * size); };
    const float thick = std::max(1.0f, size * 0.07f);
    // handles
    draw->PathArcTo(at(0.2f, 0.27f), size * 0.13f, IM_PI * 0.5f, IM_PI * 1.5f, 10);
    draw->PathStroke(shade, 0, thick);
    draw->PathArcTo(at(0.8f, 0.27f), size * 0.13f, -IM_PI * 0.5f, IM_PI * 0.5f, 10);
    draw->PathStroke(shade, 0, thick);
    // bowl
    draw->PathLineTo(at(0.2f, 0.08f));
    draw->PathLineTo(at(0.8f, 0.08f));
    draw->PathArcTo(at(0.5f, 0.38f), size * 0.3f, 0.0f, IM_PI, 14);
    draw->PathFillConvex(body);
    draw->AddRectFilled(at(0.3f, 0.12f), at(0.4f, 0.4f), shine, size * 0.04f);
    // stem and base
    draw->AddRectFilled(at(0.44f, 0.66f), at(0.56f, 0.82f), shade);
    draw->AddRectFilled(at(0.28f, 0.82f), at(0.72f, 0.94f), body, size * 0.04f);
    draw->AddRectFilled(at(0.28f, 0.89f), at(0.72f, 0.94f), shade, size * 0.04f);
}

// The cup of a grade as an inline item in a line of text.
void CupItem(char grade, float size) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    DrawCup(ImGui::GetWindowDrawList(), origin, size, grade);
    ImGui::Dummy(ImVec2(size, size));
}

const char* GradeName(char grade) {
    switch (grade) {
    case 'P': return "Platinum";
    case 'G': return "Gold";
    case 'S': return "Silver";
    case 'B': return "Bronze";
    default: return "";
    }
}

// The Trophies page with the player's key: platinum first, then the others by number, each with its
// icon, name, description and cup; hidden ones stay hidden until earned.
void NamedTrophyList(const Gow3Trophy::View& view) {
    const Gow3Trophy::Names& names = *view.names;
    int earned = 0;
    int have[4] = {}, total[4] = {};
    constexpr char kGrades[4] = {'P', 'G', 'S', 'B'};
    for (const Gow3Trophy::Trophy& trophy : names.trophies) {
        const bool got = view.unlocked[trophy.id] != 0;
        earned += got;
        for (int g = 0; g < 4; ++g) {
            if (trophy.grade == kGrades[g]) {
                ++total[g];
                have[g] += got;
            }
        }
    }
    ImGui::Text("%d of %d earned", earned, int(names.trophies.size()));
    const float cup = ImGui::GetTextLineHeight();
    for (int g = 0; g < 4; ++g) {
        if (!total[g]) {
            continue;
        }
        ImGui::SameLine(0.0f, 14.0f * base_scale);
        CupItem(kGrades[g], cup);
        ImGui::SameLine(0.0f, 3.0f * base_scale);
        ImGui::Text("%d / %d", have[g], total[g]);
    }
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("Names in %s, read from your own trophy file with your key. Nothing is saved from it.",
                       names.language.c_str());
    ImGui::PopStyleColor();
    ImGui::Spacing();

    std::vector<const Gow3Trophy::Trophy*> order;
    for (const Gow3Trophy::Trophy& trophy : names.trophies) {
        if (std::find(view.ids.begin(), view.ids.end(), trophy.id) != view.ids.end()) {
            order.push_back(&trophy);
        }
    }
    std::stable_sort(order.begin(), order.end(), [](const Gow3Trophy::Trophy* a, const Gow3Trophy::Trophy* b) {
        return (a->grade == 'P') > (b->grade == 'P');
    });
    static std::string cell_help;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float font_size = ImGui::GetFontSize(), line = ImGui::GetTextLineHeight();
    const float icon = 56.0f * base_scale, pad = 6.0f * base_scale;
    for (const Gow3Trophy::Trophy* trophy : order) {
        const int id = trophy->id;
        const bool got = view.unlocked[id] != 0;
        const bool secret = trophy->hidden && !got;
        const std::string date = Gow3Trophy::FormatDate(view.unlocked[id]);
        const std::string name = secret ? "Hidden trophy" : trophy->name.empty() ? "Trophy #" + std::to_string(id) : trophy->name;
        const std::string detail = secret ? "Keep playing to find out how to earn it." : trophy->detail;
        const float width = ImGui::GetContentRegionAvail().x;
        const float cup_size = icon * 0.6f;
        const float text_width = std::max(60.0f, width - icon - cup_size - pad * 4.0f);
        const ImVec2 detail_size = detail.empty() ? ImVec2(0, 0)
                                                  : font->CalcTextSizeA(font_size, FLT_MAX, text_width, detail.c_str());
        const float height = std::max(icon, line + detail_size.y + (date.empty() ? 0.0f : line)) + pad * 2.0f;
        ImGui::PushID(id);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::Selectable("##row", false, 0, ImVec2(width, height));
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) || ImGui::IsItemFocused()) {
            cell_help = secret ? "A hidden trophy." : (got ? (date.empty() ? "Earned." : "Earned " + date + ".") : "Not earned yet.");
            footer_help = cell_help.c_str();
        }
        const ImVec2 a(origin.x + pad, origin.y + pad), b(a.x + icon, a.y + icon);
        const auto found = trophy_textures.find(id);
        if (!secret && found != trophy_textures.end() && found->second) {
            draw->AddImage(found->second->GetTexRef(), a, b, ImVec2(0, 0), ImVec2(1, 1),
                           got ? IM_COL32_WHITE : IM_COL32(150, 150, 150, 255));
            if (!got) {
                draw->AddRectFilled(a, b, IM_COL32(30, 30, 30, 150));
            }
        } else {
            draw->AddRectFilled(a, b, IM_COL32(60, 60, 64, 255), 4.0f * base_scale);
            if (secret) {
                draw->AddText(font, font_size * 1.6f, ImVec2(a.x + icon * 0.38f, a.y + icon * 0.22f), IM_COL32(150, 150, 156, 255), "?");
            }
        }
        const float text_x = b.x + pad * 2.0f;
        const ImU32 main_color = ImGui::GetColorU32(got || secret ? ImGuiCol_Text : ImGuiCol_TextDisabled);
        draw->AddText(font, font_size, ImVec2(text_x, origin.y + pad), main_color, name.c_str());
        float y = origin.y + pad + line;
        if (!detail.empty()) {
            draw->AddText(font, font_size, ImVec2(text_x, y), ImGui::GetColorU32(ImGuiCol_TextDisabled), detail.c_str(),
                          nullptr, text_width);
            y += detail_size.y;
        }
        if (!date.empty()) {
            draw->AddText(font, font_size, ImVec2(text_x, y), IM_COL32(217, 184, 115, 255), date.c_str());
        }
        DrawCup(draw, ImVec2(origin.x + width - cup_size - pad, origin.y + (height - cup_size) * 0.5f), cup_size,
                trophy->grade);
        ImGui::PopID();
    }
}

// OWL 1.2: the trophies of the game, from the icons in the player's own trophy file. The names are
// encrypted in that file: without the player's key (user/ps4/trophy/key.txt) a trophy is shown by its
// number; with it, by its real name, description and grade (NamedTrophyList).
void TrophiesTab() {
    auto& s = Gow3Settings::Get();
    ImGui::SeparatorText("Pop-ups");
    if (BeginRows("##trophy_popups")) {
        CheckRow("Trophy pop-ups", s.trophy_popups,
                 "A small notice in the top right corner when you earn a trophy. They are listed here either way.");
        ImGui::EndTable();
    }
    ImGui::SeparatorText("Trophies");
    const Gow3Trophy::View view = Gow3Trophy::Snapshot();
    if (!view.has_file) {
        ImGui::TextWrapped("Trophies need the game's own trophy file (sce_sys/trophy/trophy00.trp), which was not "
                           "found in the game folder.");
        return;
    }
    Gow3Trophy::RequestAllIcons();
    if (view.names) {
        NamedTrophyList(view);
        return;
    }
    int earned = 0;
    for (const int id : view.ids) {
        earned += view.unlocked[id] != 0;
    }
    ImGui::Text("%d of %d earned", earned, int(view.ids.size()));
    ImGui::TextDisabled("Names, descriptions, grades and the platinum need your own trophy key: add it in the launcher (Trophy key).");
    ImGui::Spacing();

    static const char* const widest_date = "0000-00-00";
    const float icon = 72.0f * base_scale, pad = 6.0f * base_scale;
    const float line = ImGui::GetTextLineHeight();
    const ImVec2 cell(std::max(icon, ImGui::CalcTextSize(widest_date).x) + pad * 2.0f,
                      pad + icon + pad * 0.5f + line * 2.0f + pad);
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const int columns = std::max(1, int((ImGui::GetContentRegionAvail().x + spacing) / (cell.x + spacing)));
    static std::string cell_help;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    int index = 0;
    for (const int id : view.ids) {
        if (index++ % columns) {
            ImGui::SameLine();
        }
        ImGui::PushID(id);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        // A Selectable makes the cell reachable with the arrows / D-pad and shows the focus.
        ImGui::Selectable("##cell", false, 0, cell);
        const bool earned_one = view.unlocked[id] != 0;
        const std::string date = Gow3Trophy::FormatDate(view.unlocked[id]);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) || ImGui::IsItemFocused()) {
            cell_help = "Trophy #" + std::to_string(id) + (earned_one ? (date.empty() ? ": earned." : ": earned " + date + ".")
                                                                      : ": not earned yet.");
            footer_help = cell_help.c_str();
        }
        const ImVec2 a(origin.x + (cell.x - icon) * 0.5f, origin.y + pad), b(a.x + icon, a.y + icon);
        const auto found = trophy_textures.find(id);
        if (found != trophy_textures.end() && found->second) {
            draw->AddImage(found->second->GetTexRef(), a, b, ImVec2(0, 0), ImVec2(1, 1),
                           earned_one ? IM_COL32_WHITE : IM_COL32(150, 150, 150, 255));
        } else {
            draw->AddRectFilled(a, b, IM_COL32(60, 60, 60, 255), 4.0f * base_scale);
        }
        if (!earned_one) {
            draw->AddRectFilled(a, b, IM_COL32(30, 30, 30, 150)); // locked: greyed
        }
        const auto centered = [&](float y, ImU32 color, const char* text) {
            draw->AddText(ImVec2(origin.x + (cell.x - ImGui::CalcTextSize(text).x) * 0.5f, y), color, text);
        };
        char number[16];
        std::snprintf(number, sizeof(number), "#%d", id);
        const float text_y = origin.y + pad + icon + pad * 0.5f;
        centered(text_y, ImGui::GetColorU32(earned_one ? ImGuiCol_Text : ImGuiCol_TextDisabled), number);
        if (!date.empty()) {
            centered(text_y + line, IM_COL32(217, 184, 115, 255), date.c_str());
        }
        ImGui::PopID();
    }
}

// Startup options changed since this launch (applied by "Apply and restart").
int RestartChanges() {
    const auto& s = Gow3Settings::Get();
    return (s.render_resolution != s.startup_render_resolution) +
           (s.deferred_readback != s.startup_deferred_readback) + (s.stale_readback != s.startup_stale_readback) +
           (s.anisotropy != s.startup_anisotropy) + (s.motion_blur != s.startup_motion_blur) +
           (s.depth_of_field != s.startup_depth_of_field) + (s.bloom != s.startup_bloom) +
           (s.film_grain != s.startup_film_grain) + QualityNeedsRestart() +
           // Frame generation turned on in a launch that started without it (UpscalingSection).
           (s.startup_frame_gen == Gow3Settings::FrameGenOff && s.frame_gen != Gow3Settings::FrameGenOff);
}

// Hold Select/Back/Share (runtime_pad.c): a small menu a controller alone can use.
void QuickMenu() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                       ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    bool close = false;
    if (ImGui::Begin("##quick_menu", nullptr, flags)) {
        const std::string_view title = Common::ElfInfo::Instance().Title();
        ImGui::TextUnformatted(title.empty() ? "Game" : std::string(title).c_str());
        ImGui::Separator();
        const ImVec2 size(280.0f * base_scale, 0.0f);
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        if (ImGui::Button("Resume", size)) {
            close = true;
        }
        if (ImGui::Button("Settings", size)) {
            SetQuickOpen(false);
            SetOpen(true);
        }
        if (ImGui::Button("Exit game", size)) {
            Gow3Settings::Save();
            ExitGame();
        }
        ImGui::TextDisabled("%s", PadText("Cross: choose    Circle: back", "A: choose    B: back",
                                          "B: choose    A: back"));
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            close = true;
        }
    }
    ImGui::End();
    if (close) {
        SetQuickOpen(false);
    }
}

// Startup tips (quick_menu_hint): for a few seconds once the game runs, a small non-blocking note
// at the bottom: the OWL on keyboard and mouse (players keep asking) and, with a controller, the
// quick menu shortcut. Fades out.
constexpr float HintSeconds = 10.0f;

// " / R3+L2" for the heading: the controller shortcut menu_combo sets, in this pad's names.
std::string MenuComboText() {
    switch (Gow3Settings::Get().menu_combo.load()) {
    case 0:
        return PadText(" / R3+L2", " / RS+LT", " / RS+ZL");
    case 1:
        return PadText(" / L3+R3", " / LS+RS", " / LS+RS");
    case 2:
        return PadText(" / Share+Options", " / View+Menu", " / -+(+)");
    default:
        return "";
    }
}

bool HintActive() {
    const auto& s = Gow3Settings::Get();
    return !hint_done.load() && s.quick_menu_hint.load() && !loading.load();
}

void QuickHint() {
    if (!HintActive()) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (hint_start == std::chrono::steady_clock::time_point{}) {
        hint_start = now;
    }
    const float t = std::chrono::duration<float>(now - hint_start).count();
    if (t > HintSeconds) {
        hint_done = true;
        return;
    }
    const float alpha = t < HintSeconds - 1.0f ? 1.0f : HintSeconds - t;
    const char* lines[2];
    int count = 0;
    lines[count++] = "OWL drone: hold Delete and move the mouse   |   Insert: settings";
    if (Gow3Settings::Get().quick_menu.load() && SDL_HasGamepad()) {
        lines[count++] = PadText("Hold Share for the game menu", "Hold View for the game menu",
                                 "Hold - for the game menu");
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float pad = 10.0f * base_scale, line = ImGui::GetTextLineHeightWithSpacing();
    float width = 0.0f;
    for (int i = 0; i < count; ++i) {
        width = std::max(width, ImGui::CalcTextSize(lines[i]).x);
    }
    const float top = viewport->WorkPos.y + viewport->WorkSize.y * 0.86f;
    const float left = viewport->WorkPos.x + (viewport->WorkSize.x - width) * 0.5f;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled(ImVec2(left - pad, top - pad * 0.6f), ImVec2(left + width + pad, top + line * count + pad * 0.3f),
                        IM_COL32(0, 0, 0, int(150 * alpha)), 6.0f * base_scale);
    for (int i = 0; i < count; ++i) {
        const float x = viewport->WorkPos.x + (viewport->WorkSize.x - ImGui::CalcTextSize(lines[i]).x) * 0.5f;
        draw->AddText(ImVec2(x, top + line * i), IM_COL32(255, 255, 255, int(235 * alpha)), lines[i]);
    }
}

void Menu() {
    auto& s = Gow3Settings::Get();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(800.0f * base_scale, viewport->WorkSize.x * 0.95f),
                                    std::min(680.0f * base_scale, viewport->WorkSize.y * 0.9f)),
                             ImGuiCond_Appearing);
    bool keep_open = true;
    // gow3: the game's own title (param.sfo), not a fixed one.
    static const std::string heading = [] {
        const std::string_view title = Common::ElfInfo::Instance().Title();
        return std::string(title.empty() ? "Killzone Shadow Fall" : title);
    }();
    const std::string heading_text = heading + "  (Insert" + MenuComboText() + ")###menu";
    if (!ImGui::Begin(heading_text.c_str(), &keep_open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    footer_help = nullptr;
    enum Tab { Image, Sound, MouseKeyboard, Controller, Performance, Overlay, Cheats, Trophies, TabCount };
    const ImGuiIO& io = ImGui::GetIO();
    if (!io.WantTextInput) {
        const int step = ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_E, false) ? 1
                         : ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_Q, false)
                             ? -1
                             : 0;
        if (step) {
            requested_tab = (s.menu_tab + step + TabCount) % TabCount;
        }
    }
    const float footer = ImGui::GetFrameHeightWithSpacing() * 2.0f + ImGui::GetTextLineHeightWithSpacing() * 2.0f;
    if (ImGui::BeginTabBar("##tabs")) {
        static const char* const tab_names[TabCount] = {"Image",       "Sound",   "Mouse & keyboard", "Controller",
                                                        "Performance", "Overlay", "Cheats",
                                                        "Trophies"};
        for (int tab = 0; tab < TabCount; ++tab) {
            const ImGuiTabItemFlags flags = requested_tab == tab ? ImGuiTabItemFlags_SetSelected : 0;
            if (!ImGui::BeginTabItem(tab_names[tab], nullptr, flags)) {
                continue;
            }
            if (s.menu_tab != tab && requested_tab < 0) {
                s.menu_tab = tab;
                dirty = true;
            }
            if (tab != MouseKeyboard) {
                capture_action = -1; // nothing waits for a key while the key list is not shown
            }
            if (ImGui::BeginChild("##body", ImVec2(0, -footer))) {
                switch (tab) {
                case Image: ImageTab(); break;
                case Sound: SoundTab(); break;
                case MouseKeyboard: MouseKeyboardTab(); break;
                case Controller: ControllerTab(); break;
                case Performance: PerformanceTab(); break;
                case Overlay: OverlayTab(); break;
                case Cheats: CheatsTab(); break;
                case Trophies: TrophiesTab(); break;
                }
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (requested_tab >= 0) {
            s.menu_tab = requested_tab;
            dirty = true;
            requested_tab = -1;
        }
        ImGui::EndTabBar();
    }

    ImGui::Separator();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("%s", footer_help ? footer_help : PadText("L1 / R1 or Q / E: switch tabs. Settings are saved automatically.", "LB / RB or Q / E: switch tabs. Settings are saved automatically.", "L / R or Q / E: switch tabs. Settings are saved automatically."));
    ImGui::PopTextWrapPos();
    if (const int changes = RestartChanges()) {
        ImGui::TextColored(ImVec4(0.85f, 0.72f, 0.45f, 1.0f), "%d change%s need%s a restart (unsaved progress is lost).",
                           changes, changes == 1 ? "" : "s", changes == 1 ? "s" : "");
        ImGui::SameLine();
        ImGui::BeginDisabled(!std::getenv("GOW3_RESTART_COMMAND"));
        if (ImGui::Button("Apply and restart")) {
            // The new launch confirms the options once the game shows; run.py restores the
            // previous ones if it never does (restart_unconfirmed).
            s.restart_unconfirmed = true;
            Gow3Settings::Save();
            runtime_restart();
        }
        ImGui::EndDisabled();
    } else {
        ImGui::NewLine();
    }
    if (ImGui::Button("Exit game")) {
        Gow3Settings::Save();
        ExitGame();
    }
    ImGui::SameLine();
    const float close_width = ImGui::CalcTextSize("Close").x + ImGui::GetStyle().FramePadding.x * 2;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - close_width);
    if (ImGui::Button("Close")) {
        keep_open = false;
    }
    ImGui::End();
    if (!keep_open) {
        SetOpen(false);
    }
}

// ---------------------------------------------------------------------------------------------
// OWL pages: opened from the OWL tab that src/runtime_owl_menu.c adds to the game's own
// Options menus (owl_menu=1 / GOW3_OWL_MENU=1). The game shows its own blurred page under it; this
// draws the OWL settings over it in the game's menu style (Killzone's 1920x1080 layout, its colours
// sampled from the main menu: cyan focus bar with dark text, slate rows, thin grey anchor lines),
// driven by the D-pad / left stick / arrows, Cross / Enter, Circle / Esc, and the mouse. Leaving it
// taps Circle for the game (TakeOwlBackTap) so its page goes back to Options.

ImFont* owl_font = nullptr;                // Noto Sans (Windows), else the menu font
std::atomic<int> owl_page{-1};              // -1 closed, else OwlPageId (100 Check my setup)
std::atomic<s64> owl_back_tap_until{0};    // steady ms: the game sees Circle until then
int owl_focus = 0;                          // index into the page's rows (a selectable one)
float owl_scroll = 0.0f;                    // first row shown, in rows (smoothed)
s64 owl_opened_ms = 0;
bool owl_last_pad = false;                  // the last input came from a controller (legend glyphs)
int owl_stick_x = 0, owl_stick_y = 0;       // left stick as D-pad presses while the page is open

s64 OwlNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool OwlSpanish() {
    static const bool spanish = [] {
        const char* v = std::getenv("GOW3_LANGUAGE");
        const int id = v ? std::atoi(v) : 1;
        return id == 3 || id == 20;
    }();
    return spanish;
}
const char* T(const char* en, const char* es) {
    return OwlSpanish() ? es : en;
}

void CloseOwlPage() {
    if (owl_page.exchange(-1) < 0) {
        return;
    }
    if (dirty) {
        dirty = false;
        Gow3Settings::Save();
    }
    // A short Circle press for the game: its OWL page (under this one) goes back to Options.
    owl_back_tap_until = OwlNowMs() + 120;
    ImGui::GetIO().MouseDrawCursor = false;
    std::puts("OWL menu: OWL page closed (back to the game's Options)");
    std::fflush(stdout);
}

// The game's colours (sampled from its main menu at 4K).
namespace OwlColor {
constexpr ImU32 Cyan = IM_COL32(118, 245, 251, 255);      // focus bar
constexpr ImU32 CyanText = IM_COL32(147, 255, 255, 255);  // captions, titles
constexpr ImU32 FocusText = IM_COL32(14, 58, 62, 255);    // text on the focus bar
constexpr ImU32 Slate = IM_COL32(49, 61, 64, 235);        // caption button
constexpr ImU32 Header = IM_COL32(63, 68, 70, 235);       // panel header
constexpr ImU32 Panel = IM_COL32(24, 30, 36, 215);        // box_bg
constexpr ImU32 Line = IM_COL32(112, 121, 120, 255);      // anchor lines
constexpr ImU32 White = IM_COL32(255, 255, 255, 255);
constexpr ImU32 Grey = IM_COL32(170, 178, 178, 255);
constexpr ImU32 Amber = IM_COL32(236, 182, 96, 255);      // applies next launch (changed)
constexpr ImU32 Dim = IM_COL32(120, 128, 128, 255);
} // namespace OwlColor

ImU32 WithAlpha(ImU32 color, float alpha) {
    const int a = int(((color >> IM_COL32_A_SHIFT) & 0xff) * std::clamp(alpha, 0.0f, 1.0f));
    return (color & ~IM_COL32_A_MASK) | (ImU32(a) << IM_COL32_A_SHIFT);
}

enum class OwlStatus { None, Live, NextLaunch, Pending, Unavailable, Launcher };

struct OwlRow {
    enum Kind { Header, Choice, Action, Info } kind = Info;
    std::string label, value, help;
    std::vector<std::string> options;
    int index = 0;
    std::function<void(int)> set;   // Choice: apply option `index`
    std::function<void()> act;      // Action
    OwlStatus status = OwlStatus::None;
    bool enabled = true;
};

const char* StatusText(OwlStatus status) {
    switch (status) {
    case OwlStatus::Live: return T("Live", "Al momento");
    case OwlStatus::NextLaunch: return T("Applies next launch", "Al reiniciar");
    case OwlStatus::Pending: return T("Changed: applies next launch", "Cambiado: al reiniciar");
    case OwlStatus::Unavailable: return T("Unavailable", "No disponible");
    case OwlStatus::Launcher: return T("Set in the launcher", "Se cambia en el launcher");
    default: return "";
    }
}

std::string Fmt(const char* format, ...) __attribute__((format(printf, 1, 2)));
std::string Fmt(const char* format, ...) {
    char text[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return text;
}

// A launcher key of settings.ini the game does not keep in Values (vram_budget): read on open.
std::string IniValue(const char* key) {
    const char* path = std::getenv("GOW3_CONFIG");
    FILE* file = std::fopen(path && *path ? path : "gow3.ini", "r");
    if (!file) {
        return "";
    }
    std::string found;
    char line[4096];
    const size_t n = std::strlen(key);
    while (std::fgets(line, sizeof(line), file)) {
        if (!std::strncmp(line, key, n) && line[n] == '=') {
            found = line + n + 1;
            found.erase(found.find_last_not_of(" \t\r\n") + 1);
        }
    }
    std::fclose(file);
    return found;
}

// The OWL pages of the OWL tab (src/runtime_owl_menu.c lists them in the game's own list, in this
// order: owl/p<n>_<count>.gum). Every launcher setting that can change in game is on one of them,
// with the launcher's settings.ini key and values (INGAME-OWL-MENU.md has the table).
enum OwlPageId {
    OwlPageDisplay,
    OwlPageGraphics,
    OwlPageUpscaling,
    OwlPagePerformance,
    OwlPageKeyboard,
    OwlPageController,
    OwlPageInterface,
    OwlPageCheats,
    OwlSettingsPages,
    OwlPageSetup = 100,
};

const char* OwlPageTitle(int page) {
    switch (page) {
    case OwlPageDisplay: return T("Display", "Pantalla");
    case OwlPageGraphics: return T("Graphics", "Gr\xc3\xa1""ficos");
    case OwlPageUpscaling: return T("Upscaling and frame generation", "Escalado y generaci\xc3\xb3n de fotogramas");
    case OwlPagePerformance: return T("Performance", "Rendimiento");
    case OwlPageKeyboard: return T("Keyboard and mouse", "Teclado y mouse");
    case OwlPageController: return T("Controller and DualSense", "Mando y DualSense");
    case OwlPageInterface: return T("Interface and sound", "Interfaz y sonido");
    case OwlPageCheats: return T("Cheats", "Trucos");
    case OwlPageSetup: return T("Check my setup", "Revisar mi equipo");
    default: return "";
    }
}

using OwlIni = std::map<std::string, std::string>;
struct OwlOption {
    std::string value, label;
};

// "on" / "true" read as "1", "off" / "false" as "0" (settings.ini holds both spellings).
std::string OwlNormal(std::string v) {
    v.erase(0, v.find_first_not_of(" \t"));
    v.erase(v.find_last_not_of(" \t") + 1);
    if (v == "on" || v == "true" || v == "True") return "1";
    if (v == "off" || v == "false" || v == "False") return "0";
    return v;
}

bool OwlNumber(const std::string& text, double& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return end && *end == 0;
}

bool OwlSame(const std::string& a, const std::string& b) {
    const std::string x = OwlNormal(a), y = OwlNormal(b);
    double dx = 0, dy = 0;
    return x == y || (OwlNumber(x, dx) && OwlNumber(y, dy) && std::abs(dx - dy) < 1e-4);
}

// The option the value is (or, for numbers between the steps, the nearest one).
int OwlMatch(const std::vector<OwlOption>& options, const std::string& value) {
    for (size_t i = 0; i < options.size(); ++i) {
        if (OwlSame(options[i].value, value)) return int(i);
    }
    double v = 0;
    int best = 0;
    if (OwlNumber(OwlNormal(value), v)) {
        double gap = 1e30;
        for (size_t i = 0; i < options.size(); ++i) {
            double o = 0;
            if (OwlNumber(options[i].value, o) && std::abs(o - v) < gap) {
                gap = std::abs(o - v);
                best = int(i);
            }
        }
    }
    return best;
}

// A launcher slider as steps: values lo, lo + step, ... hi; `label` has one %s for the value.
std::vector<OwlOption> OwlSteps(double lo, double hi, double step, int decimals, const char* label) {
    std::vector<OwlOption> out;
    for (int i = 0;; ++i) {
        const double v = lo + i * step;
        if (v > hi + step * 1e-3) break;
        const std::string text = decimals ? Fmt("%.*f", decimals, v) : Fmt("%d", int(std::lround(v)));
        out.push_back({text, Fmt(label, text.c_str())});
    }
    return out;
}

std::vector<OwlOption> OwlOnOff() {
    return {{"0", T("Off", "No")}, {"1", T("On", "S\xc3\xad")}};
}

std::vector<OwlRow> OwlSettingsRows(int page, const OwlIni& ini) {
    namespace G = Gow3Graphics;
    auto& s = Gow3Settings::Get();
    const OwlIni& startup = Gow3Settings::StartupTexts();
    std::vector<OwlRow> rows;
    const auto header = [&](const char* text) {
        OwlRow r;
        r.kind = OwlRow::Header;
        r.label = text;
        rows.push_back(r);
    };
    const auto choice = [&](std::string label, std::vector<std::string> options, int index,
                            std::function<void(int)> set, OwlStatus status, std::string help) {
        OwlRow r;
        r.kind = OwlRow::Choice;
        r.label = std::move(label);
        r.options = std::move(options);
        r.index = std::clamp(index, 0, int(r.options.size()) - 1);
        r.set = std::move(set);
        r.status = status;
        r.help = std::move(help);
        rows.push_back(std::move(r));
    };
    const auto info = [&](std::string label, std::string value, OwlStatus status, std::string help) {
        OwlRow r;
        r.kind = OwlRow::Info;
        r.label = std::move(label);
        r.value = std::move(value);
        r.status = status;
        r.help = std::move(help);
        rows.push_back(std::move(r));
    };
    const auto index_of = [](const auto& values, int value) {
        for (size_t i = 0; i < values.size(); ++i) {
            if (values[i] == value) return int(i);
        }
        return 0;
    };
    // A settings.ini key: `fallback` when the file does not hold it yet (the launcher's default).
    const auto text_of = [&](const OwlIni& from, const char* key, const char* fallback) {
        const auto it = from.find(key);
        return it != from.end() ? it->second : std::string(fallback);
    };
    // One launcher setting. Live: applied at once. Restart: the game (or the launcher, for its own
    // keys) reads it when it starts: marked, and counted by "Apply and restart".
    enum class When { Live, Restart };
    const auto setting = [&](const char* key, const char* fallback, std::string label, std::vector<OwlOption> options,
                             When when, std::string help) {
        const std::string now = text_of(ini, key, fallback);
        const std::string at_start = text_of(startup, key, fallback);
        std::vector<std::string> labels;
        for (const auto& o : options) labels.push_back(o.label);
        const std::string k = key;
        choice(std::move(label), std::move(labels), OwlMatch(options, now),
               [k, options](int i) {
                   Gow3Settings::SetText(k, options[size_t(i)].value);
                   dirty = true;
               },
               when == When::Live ? OwlStatus::Live
               : OwlSame(now, at_start) ? OwlStatus::NextLaunch
                                        : OwlStatus::Pending,
               std::move(help));
    };
    const auto on_off = [&](const char* key, const char* fallback, std::string label, When when, std::string help) {
        setting(key, fallback, std::move(label), OwlOnOff(), when, std::move(help));
    };
    const std::string by_launcher = T(" The launcher reads it when it starts the game.",
                                      " El launcher lo lee al iniciar el juego.");

    switch (page) {
    case OwlPageDisplay: {
        header(T("SCREEN", "PANTALLA"));
        setting("display_mode", "windowed", T("Display mode", "Modo de pantalla"),
                {{"windowed", T("Windowed", "Ventana")},
                 {"borderless", T("Borderless window", "Ventana sin bordes")},
                 {"fullscreen", T("Fullscreen", "Pantalla completa")}},
                When::Live, T("Windowed, borderless window or exclusive fullscreen.",
                              "Ventana, ventana sin bordes o pantalla completa exclusiva."));
        setting("window_size", "1920x1080", T("Window size", "Tama\xc3\xb1o de ventana"),
                {{"1280x720", "1280 x 720"}, {"1600x900", "1600 x 900"}, {"1920x1080", "1920 x 1080"},
                 {"2560x1440", "2560 x 1440"}, {"3840x2160", "3840 x 2160"}},
                When::Restart, T("The window's size in Windowed mode.", "El tama\xc3\xb1o de la ventana en modo Ventana.") + by_launcher);
        setting("render_resolution", "native", T("Output resolution", "Resoluci\xc3\xb3n de salida"),
                {{"720p", T("720p (low-end GPUs)", "720p (GPU modestas)")}, {"native", T("1080p (as on PS4)", "1080p (como en PS4)")},
                 {"1440p", "1440p"}, {"1800p", "1800p"}, {"4K", "4K"}},
                When::Restart, T("The size of the picture the port sends to the screen.",
                                 "El tama\xc3\xb1o de la imagen que el port env\xc3\xad""a a la pantalla."));
        setting("ultrawide", "off", "Ultrawide (beta)",
                {{"off", T("Off (16:9)", "No (16:9)")}, {"2560x1080", "2560 x 1080  21:9"}, {"3440x1440", "3440 x 1440  21:9"},
                 {"3840x1600", "3840 x 1600  21:9"}, {"5120x1440", "5120 x 1440  32:9"}},
                When::Restart, T("A wider picture for 21:9 and 32:9 monitors.", "Imagen m\xc3\xa1s ancha para monitores 21:9 y 32:9.") + by_launcher);
        {
            std::vector<std::string> labels;
            for (int f = 80; f <= 200; f += 5) labels.push_back(Fmt("%d%%", f));
            const bool hook = fov_cell.load() != nullptr;
            choice(T("Field of view", "Campo de visi\xc3\xb3n"), labels, (std::clamp(s.fov.load(), 80, 200) - 80) / 5,
                   [&s](int i) { Store(s.fov, 80 + i * 5, true); }, hook ? OwlStatus::Live : OwlStatus::Unavailable,
                   hook ? T("Wider or narrower view (100% = as on PS4).", "Vista m\xc3\xa1s amplia o estrecha (100% = como en PS4).")
                        : T("Unavailable: the game's FOV code was not found.",
                            "No disponible: no se encontr\xc3\xb3 el c\xc3\xb3""digo de FOV del juego."));
        }
        header(T("FRAME RATE", "FOTOGRAMAS POR SEGUNDO"));
        {
            static const bool vblank_paced = [] {
                const char* v = std::getenv("GOW3_VBLANK_HZ");
                return !v || std::atoi(v) > 0;
            }();
            const std::vector<std::string> labels = {"30 FPS", "60 FPS", "120 FPS", "144 FPS", "240 FPS",
                                                     T("Unlimited", "Sin l\xc3\xadmite")};
            const int limit = s.fps_limit;
            const bool above = limit == 0 || limit > 60;
            choice(T("Frame rate limit", "L\xc3\xadmite de FPS"), labels, index_of(G::FpsLimits, limit),
                   [&s](int i) { Store(s.fps_limit, G::FpsLimits[size_t(i)], true); },
                   vblank_paced && above ? OwlStatus::Pending : OwlStatus::Live,
                   vblank_paced && above
                       ? T("This launch is paced at 60: above 60 FPS takes effect next launch.",
                           "Esta sesi\xc3\xb3n va a 60: m\xc3\xa1s de 60 FPS se aplica al reiniciar.")
                       : T("Caps the frames shown. With frame generation it counts generated frames too.",
                           "Limita los fotogramas mostrados (con generaci\xc3\xb3n de fotogramas cuenta tambi\xc3\xa9n los generados)."));
        }
        setting("present_mode", "auto", T("Present mode", "Modo de presentaci\xc3\xb3n"),
                {{"auto", "Auto"}, {"fifo", "VSync (FIFO)"}, {"mailbox", "Mailbox"}, {"immediate", "Immediate"}}, When::Live,
                T("How frames reach the screen. Auto follows VSync. Immediate: least delay, can tear.",
                  "C\xc3\xb3mo llegan los fotogramas a la pantalla. Auto sigue a VSync. Immediate: menos retraso, puede cortar la imagen."));
        on_off("vsync", "1", T("VSync", "VSync"), When::Live,
               T("Waits for the monitor: no tearing, a little more input delay (Present mode Auto).",
                 "Espera al monitor: sin cortes, algo m\xc3\xa1s de retraso (Modo de presentaci\xc3\xb3n Auto)."));
        setting("frame_pacer", "on", T("Even frame pacing", "Ritmo de fotogramas parejo"),
                {{"off", T("Off", "No")}, {"on", T("On", "S\xc3\xad")}}, When::Live,
                T("Shows frames at an even rhythm: less judder, up to one refresh of extra delay.",
                  "Muestra los fotogramas a ritmo parejo: menos tirones, hasta un refresco m\xc3\xa1s de retraso."));
        setting("fast_loading", "on", T("Fast loading", "Carga r\xc3\xa1pida"),
                {{"off", T("Off", "No")}, {"on", T("On", "S\xc3\xad")}}, When::Live,
                T("No frame limit on loading screens, so they finish sooner.",
                  "Sin l\xc3\xadmite de FPS en las pantallas de carga: terminan antes."));
        header("HDR");
        if (s.hdr_available) {
            on_off("hdr_output", "0", T("HDR output", "Salida HDR"), When::Live,
                   T("HDR10 to an HDR display (turn HDR on in Windows first). Off while frame generation is on.",
                     "HDR10 a una pantalla HDR (activa HDR en Windows antes). Desactivada con generaci\xc3\xb3n de fotogramas."));
        } else {
            info(T("HDR output", "Salida HDR"), T("display without HDR10", "pantalla sin HDR10"), OwlStatus::Unavailable,
                 T("This display does not offer HDR10 (or HDR is off in Windows).",
                   "Esta pantalla no ofrece HDR10 (o HDR est\xc3\xa1 desactivado en Windows)."));
        }
        setting("hdr_paper_white", "200", T("HDR brightness (paper white)", "Brillo HDR (blanco de papel)"),
                OwlSteps(80, 500, 10, 0, "%s nits"), When::Live,
                T("Brightness of white text and ordinary brightness with HDR output.",
                  "Brillo del texto blanco y del brillo normal con salida HDR."));
        break;
    }
    case OwlPageGraphics: {
        header(T("GRAPHICS PRESET", "AJUSTE DE GR\xc3\x81""FICOS"));
        {
            // The launcher's presets (kzsf_launcher.py PRESET_VALUES): Auto is decided by the launcher.
            struct Preset { const char *key, *quality, *aniso, *lod; };
            static const Preset presets[] = {{"low", "performance", "4", "75"},
                                             {"medium", "balanced", "8", "100"},
                                             {"high", "quality", "16", "150"},
                                             {"ultra", "full", "16", "300"}};
            const std::string now = text_of(ini, "graphics_preset", "custom");
            std::vector<OwlOption> options;
            if (now == "auto") options.push_back({"auto", T("Auto (the launcher's pick)", "Auto (elige el launcher)")});
            options.push_back({"custom", T("Custom", "Personalizado")});
            options.push_back({"low", T("Low", "Bajo")});
            options.push_back({"medium", T("Medium", "Medio")});
            options.push_back({"high", T("High", "Alto")});
            options.push_back({"ultra", "Ultra"});
            std::vector<std::string> labels;
            for (const auto& o : options) labels.push_back(o.label);
            choice(T("Graphics preset", "Ajuste de gr\xc3\xa1""ficos"), labels, OwlMatch(options, now),
                   [options](int i) {
                       const std::string& key = options[size_t(i)].value;
                       Gow3Settings::SetText("graphics_preset", key);
                       for (const auto& p : presets) {
                           if (key == p.key) {
                               Gow3Settings::SetText("upscale_quality", p.quality);
                               Gow3Settings::SetText("anisotropy", p.aniso);
                               Gow3Settings::SetText("mip_lod_bias", "0");
                               Gow3Settings::SetText("lod_distance", p.lod);
                           }
                       }
                       dirty = true;
                   },
                   OwlStatus::Live,
                   T("Sets upscaling quality, anisotropic filtering, texture sharpness and detail distance at once "
                     "(each row shows when it applies). Auto is chosen in the launcher.",
                     "Cambia de una vez calidad de escalado, filtrado anisotr\xc3\xb3pico, nitidez de texturas y distancia "
                     "de detalle (cada fila indica cu\xc3\xa1ndo se aplica). Auto se elige en el launcher."));
        }
        {
            // The launcher greys out budgets above the card's memory: so does this list (the saved
            // one always shows).
            namespace P = Gow3PerfStats;
            const double total_mb = P::Latest().vram_total_gb * 1024.0;
            const std::string now = text_of(ini, "vram_budget", "auto");
            std::vector<OwlOption> options = {{"auto", T("Auto", "Autom\xc3\xa1tico")}};
            static const std::pair<const char*, const char*> budgets[] = {
                {"2048", "2 GB"}, {"3072", "3 GB"}, {"4096", "4 GB"}, {"6144", "6 GB"}, {"8192", "8 GB+"}};
            for (const auto& [mb, label] : budgets) {
                if (total_mb <= 0 || std::atof(mb) <= total_mb + 256 || OwlSame(now, mb)) options.push_back({mb, label});
            }
            setting("vram_budget", "auto", T("Video memory budget", "Presupuesto de VRAM"), options, When::Restart,
                    T("Keeps the game's video memory use under this size (cards with little memory).",
                      "Mantiene el uso de memoria de video del juego bajo este tama\xc3\xb1o (tarjetas con poca memoria)."));
        }
        header(T("TEXTURES AND DETAIL", "TEXTURAS Y DETALLE"));
        setting("anisotropy", "16", T("Anisotropic filtering", "Filtrado anisotr\xc3\xb3pico"),
                {{"0", T("Game default", "Del juego")}, {"2", "2x"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}}, When::Restart,
                T("Sharper floors and walls seen at an angle.", "Suelos y paredes m\xc3\xa1s n\xc3\xadtidos vistos en \xc3\xa1ngulo."));
        setting("mip_lod_bias", "0", T("Distant texture sharpness", "Nitidez de texturas lejanas"),
                {{"-2.0", T("-2 (sharper)", "-2 (m\xc3\xa1s n\xc3\xadtido)")}, {"-1.0", T("-1 (sharper)", "-1 (m\xc3\xa1s n\xc3\xadtido)")},
                 {"-0.5", T("-0.5 (sharper)", "-0.5 (m\xc3\xa1s n\xc3\xadtido)")}, {"0", T("Game default", "Del juego")},
                 {"0.5", T("+0.5 (softer)", "+0.5 (m\xc3\xa1s suave)")}, {"1.0", T("+1 (softer)", "+1 (m\xc3\xa1s suave)")},
                 {"2.0", T("+2 (softer)", "+2 (m\xc3\xa1s suave)")}},
                When::Live, T("Sharper or softer textures in the distance.", "Texturas lejanas m\xc3\xa1s n\xc3\xadtidas o m\xc3\xa1s suaves."));
        setting("lod_distance", "100", T("Detail distance (LOD)", "Distancia de detalle (LOD)"),
                {{"50", T("50% (faster)", "50% (m\xc3\xa1s r\xc3\xa1pido)")}, {"75", "75%"}, {"100", T("100% (as on PS4)", "100% (como en PS4)")},
                 {"150", "150%"}, {"200", "200%"}, {"300", T("300% (less pop-in)", "300% (menos pop-in)")}},
                When::Live, T("How far detailed models are kept.", "Hasta d\xc3\xb3nde se mantienen los modelos detallados."));
        header(T("IMAGE", "IMAGEN"));
        on_off("smaa", "0", T("SMAA edge smoothing", "Suavizado SMAA"), When::Live,
               s.smaa && !s.smaa_applied ? T("No effect: DLSS or FSR already smooths edges.", "Sin efecto: DLSS o FSR ya suavizan los bordes.")
                                         : T("Smooths jagged edges, for play without DLSS or FSR.", "Suaviza los bordes, para jugar sin DLSS ni FSR."));
        on_off("fsr1", "0", T("FSR 1 scaling to the screen", "Escalado FSR 1 a la pantalla"), When::Live,
               T("AMD FSR 1 when the window is larger than the game's image: sharper than plain stretching.",
                 "AMD FSR 1 cuando la ventana es m\xc3\xa1s grande que la imagen del juego: m\xc3\xa1s n\xc3\xadtido que estirarla."));
        {
            static const int strengths[] = {0, 25, 50, 75, 100};
            int index = 0;
            if (s.rcas) {
                index = 1;
                for (int i = 1; i < 5; ++i) {
                    if (std::abs(strengths[i] - s.rcas_strength) < std::abs(strengths[index] - s.rcas_strength)) index = i;
                }
            }
            const bool blocked = s.rcas && !s.rcas_applied;
            choice(T("Sharpening (RCAS)", "Nitidez (RCAS)"), {T("Off", "No"), "25%", "50%", "75%", "100%"}, index,
                   [&s](int i) {
                       Store(s.rcas, i > 0, true);
                       if (i > 0) Store(s.rcas_strength, strengths[i], true);
                   },
                   blocked ? OwlStatus::Unavailable : OwlStatus::Live,
                   blocked ? T("No effect at this output size (the game's image and the window differ).",
                               "Sin efecto con este tama\xc3\xb1o de salida (la imagen del juego y la ventana no coinciden).")
                           : T("RCAS sharpening of the final image and its strength.",
                               "Nitidez RCAS de la imagen final y su intensidad."));
        }
        header(T("EFFECTS", "EFECTOS"));
        on_off("motion_blur", "1", T("Motion blur", "Desenfoque de movimiento"), When::Restart,
               T("Blur of fast camera and object motion.", "Desenfoque de la c\xc3\xa1mara y objetos r\xc3\xa1pidos."));
        on_off("depth_of_field", "1", T("Depth of field", "Profundidad de campo"), When::Restart,
               T("Out-of-focus background when aiming and in cutscenes.", "Fondo desenfocado al apuntar y en cinem\xc3\xa1ticas."));
        on_off("bloom", "1", T("Bloom (glow around lights)", "Bloom (brillo de las luces)"), When::Restart,
               T("Glow around bright lights.", "Brillo alrededor de las luces."));
        on_off("film_grain", "1", T("Film grain", "Grano de pel\xc3\xad""cula"), When::Restart,
               T("The game's grain over the image.", "El grano del juego sobre la imagen."));
        on_off("camera_shake", "1", T("Camera shake", "Temblor de c\xc3\xa1mara"), When::Live,
               T("The camera's shake from explosions and hits.", "El temblor de la c\xc3\xa1mara por explosiones y golpes."));
        header(T("COMPATIBILITY", "COMPATIBILIDAD"));
        on_off("overlays_off", "0", T("Turn off overlays", "Desactivar overlays"), When::Restart,
               T("Starts the game without other programs' Vulkan overlays (ReShade, RivaTuner, recorders).",
                 "Inicia el juego sin los overlays Vulkan de otros programas (ReShade, RivaTuner, grabadores).") + by_launcher);
        break;
    }
    case OwlPageUpscaling: {
        header(T("UPSCALER", "ESCALADO"));
        static const bool session = [] {
            const char* output = std::getenv("GOW3_OUTPUT_RES");
            const char* upscaler = std::getenv("GOW3_UPSCALER");
            return output && *output && upscaler && std::strcmp(upscaler, "none") != 0 &&
                   std::strcmp(upscaler, "off") != 0;
        }();
        if (session) {
            std::vector<std::string> labels = {"FSR 3.1"};
            std::vector<int> values = {Gow3Settings::UpscalerFsr3};
            if (s.fsr4_supported) {
                labels.push_back("FSR 4");
                values.push_back(Gow3Settings::UpscalerFsr4);
            }
            if (s.dlss_supported) {
                labels.push_back("DLSS");
                values.push_back(Gow3Settings::UpscalerDlss);
            }
            choice(T("Upscaler", "Escalado"), labels, index_of(values, s.upscaler),
                   [&s, values](int i) {
                       Store(s.upscaler, values[size_t(i)], true);
                       s.upscaling_from_menu = true;
                   },
                   OwlStatus::Live,
                   s.dlss_supported ? T("Switches at once.", "Cambia al momento.")
                                    : T("Switches at once. DLSS needs an NVIDIA RTX card and its files.",
                                        "Cambia al momento. DLSS necesita una NVIDIA RTX y sus archivos."));
            std::vector<std::string> quality;
            static const char* const names_en[] = {"Native", "Quality", "Balanced", "Performance", "Ultra performance",
                                                   "Full (DLAA)"};
            static const char* const names_es[] = {"Nativo", "Calidad", "Equilibrado", "Rendimiento",
                                                   "Ultra rendimiento", "Completo (DLAA)"};
            for (int q = 0; q < Gow3Settings::UpscaleQualityCount; ++q) {
                const auto size = QualitySceneSize(q);
                quality.push_back(Fmt("%s  %dx%d", OwlSpanish() ? names_es[q] : names_en[q], size.width, size.height));
            }
            choice(T("Upscaling quality", "Calidad de escalado"), quality, s.upscale_quality,
                   [&s](int i) { Store(s.upscale_quality, i, true); },
                   QualityNeedsRestart() ? OwlStatus::Pending : OwlStatus::Live,
                   T("The 3D scene drawn smaller and rebuilt by FSR / DLSS: more FPS, softer image. Between the "
                     "reduced modes it switches at once; Native and Full need a restart.",
                     "La escena 3D m\xc3\xa1s peque\xc3\xb1""a, reconstruida por FSR / DLSS: m\xc3\xa1s FPS, imagen m\xc3\xa1s suave. "
                     "Entre los modos reducidos cambia al momento; Nativo y Completo necesitan reiniciar."));
        } else {
            setting("res_method", "upscale", T("Upscaler", "Escalado"),
                    {{"upscale", "AMD FSR 3.1"}, {"fsr4", T("AMD FSR 4 (Radeon RX 9000)", "AMD FSR 4 (Radeon RX 9000)")},
                     {"dlss", T("NVIDIA DLSS (GeForce RTX)", "NVIDIA DLSS (GeForce RTX)")}, {"xess", "Intel XeSS"}},
                    When::Restart,
                    T("This launch runs without an upscaler: the one chosen here starts with the game, with a quality "
                      "below other than Native.",
                      "Esta sesi\xc3\xb3n va sin escalado: el elegido aqu\xc3\xad arranca con el juego, con una calidad "
                      "distinta de Nativo.") + by_launcher);
            setting("upscale_quality", "native", T("Upscaling quality", "Calidad de escalado"),
                    {{"full", T("Full resolution (DLAA)", "Resoluci\xc3\xb3n completa (DLAA)")},
                     {"native", T("Native (1080p scene)", "Nativo (escena 1080p)")}, {"quality", T("Quality", "Calidad")},
                     {"balanced", T("Balanced", "Equilibrado")}, {"performance", T("Performance", "Rendimiento")},
                     {"ultra", T("Ultra performance", "Ultra rendimiento")}},
                    When::Restart,
                    T("The 3D scene drawn smaller and rebuilt by the upscaler: more FPS, softer image.",
                      "La escena 3D m\xc3\xa1s peque\xc3\xb1""a, reconstruida por el escalado: m\xc3\xa1s FPS, imagen m\xc3\xa1s suave."));
        }
        header(T("FRAME GENERATION", "GENERACI\xc3\x93N DE FOTOGRAMAS"));
        {
            const bool dlssg = s.dlssg_max_multiplier.load() >= 2;
            std::vector<std::string> labels = {T("Off", "No"), "FSR 3.1"};
            std::vector<int> values = {Gow3Settings::FrameGenOff, Gow3Settings::FrameGenFsr3};
            if (dlssg) {
                labels.push_back("DLSS");
                values.push_back(Gow3Settings::FrameGenDlss);
            }
            const bool pending = s.startup_frame_gen == Gow3Settings::FrameGenOff && s.frame_gen != Gow3Settings::FrameGenOff;
            const char* problem = s.frame_gen_problem.load();
            choice(T("Frame generation", "Generaci\xc3\xb3n de fotogramas"), labels, index_of(values, s.frame_gen),
                   [&s, values](int i) {
                       Store(s.frame_gen, values[size_t(i)], true);
                       s.upscaling_from_menu = true;
                   },
                   pending ? OwlStatus::Pending
                   : s.startup_frame_gen == Gow3Settings::FrameGenOff ? OwlStatus::NextLaunch
                                                                      : OwlStatus::Live,
                   problem ? std::string(problem)
                   : s.startup_frame_gen == Gow3Settings::FrameGenOff
                       ? T("This launch started without it: turning it on applies next launch. Best above 60 FPS.",
                           "Esta sesi\xc3\xb3n arranc\xc3\xb3 sin ella: activarla se aplica al reiniciar. Mejor por encima de 60 FPS.")
                       : T("Switches at once. Doubles the frames shown; HDR output is off with it.",
                           "Cambia al momento. Duplica los fotogramas mostrados; sin salida HDR."));
        }
        {
            std::vector<OwlOption> options = {{"2", "2x"}};
            for (int m = 3; m <= std::min(4, s.dlssg_max_multiplier.load()); ++m) options.push_back({Fmt("%d", m), Fmt("%dx", m)});
            setting("frame_gen_multiplier", "2", T("Frames generated", "Fotogramas generados"), options, When::Live,
                    options.size() > 1 ? T("3x and 4x: DLSS frame generation on GeForce RTX 50.",
                                           "3x y 4x: generaci\xc3\xb3n de fotogramas DLSS en GeForce RTX 50.")
                                       : T("FSR 3.1 doubles the frames (2x).", "FSR 3.1 duplica los fotogramas (2x)."));
        }
        header(T("LATENCY", "LATENCIA"));
        if (s.reflex_supported) {
            setting("reflex", "0", "NVIDIA Reflex", {{"0", T("Off", "No")}, {"1", T("On", "S\xc3\xad")}, {"2", T("On + Boost", "S\xc3\xad + Boost")}},
                    When::Live, T("Lower input delay when the frame limit is reached. Boost also keeps the GPU clocks up.",
                                  "Menos retraso cuando se alcanza el l\xc3\xadmite de FPS. Boost tambi\xc3\xa9n mantiene altas las frecuencias de la GPU."));
        } else {
            info("NVIDIA Reflex", T("not supported", "no compatible"), OwlStatus::Unavailable,
                 T("Reflex needs an NVIDIA GeForce card.", "Reflex necesita una tarjeta NVIDIA GeForce."));
        }
        break;
    }
    case OwlPagePerformance: {
        header("SHADERS");
        on_off("precompile", "1", T("Precompile shaders at startup", "Precompilar shaders al iniciar"), When::Restart,
               T("Compiles the shipped shader list while loading: fewer stutters, a longer first load.",
                 "Compila la lista de shaders al cargar: menos tirones, primera carga m\xc3\xa1s larga.") + by_launcher);
        on_off("async_shaders", "1", T("Compile new shaders in the background", "Compilar shaders nuevos en segundo plano"), When::Live,
               T("Fewer stutters in new areas; an object or effect may appear a moment later.",
                 "Menos tirones en zonas nuevas; un objeto o efecto puede aparecer un momento despu\xc3\xa9s."));
        on_off("smart_pending", "1", T("Skip draws while their shader compiles", "Omitir dibujos mientras compila su shader"), When::Restart,
               T("Keeps the frame rate while shaders compile.", "Mantiene los FPS mientras compilan los shaders.") + by_launcher);
        header(T("GPU AND THREADS", "GPU E HILOS"));
        on_off("draw_pipe", "1", T("Parallel drawing", "Dibujo en paralelo"), When::Restart,
               T("The two-stage draw pipeline: more FPS on most PCs.", "El dibujo en dos etapas: m\xc3\xa1s FPS en la mayor\xc3\xad""a de los PC.") + by_launcher);
        on_off("nowait_writes", "1", T("Don't wait for GPU copies", "No esperar copias de la GPU"), When::Restart,
               T("Fewer GPU waits in the game's copy routine.", "Menos esperas de la GPU en la rutina de copia del juego.") + by_launcher);
        on_off("fast_locks", "1", T("Fast thread sync", "Sincronizaci\xc3\xb3n r\xc3\xa1pida de hilos"), When::Restart,
               T("Thread locks split over many locks instead of one.", "Los bloqueos de hilos repartidos en muchos en vez de uno.") + by_launcher);
        on_off("stale_readback", "1", T("Don't wait for GPU results", "No esperar resultados de la GPU"), When::Restart,
               T("Big FPS gain. Switch it off if lighting or objects look wrong.",
                 "Gran mejora de FPS. Desact\xc3\xadvalo si la luz o los objetos se ven mal."));
        on_off("deferred_readback", "1", T("Collect GPU results later", "Recoger resultados de la GPU despu\xc3\xa9s"), When::Restart,
               T("Fewer waits for the GPU. Switch it off if textures or shadows look wrong.",
                 "Menos esperas a la GPU. Desact\xc3\xadvalo si las texturas o sombras se ven mal."));
        setting("frames_queued", "1", T("Frames queued", "Fotogramas en cola"),
                {{"1", T("1 (lowest latency)", "1 (menor latencia)")}, {"2", "2"}, {"0", T("Unlimited", "Sin l\xc3\xadmite")}},
                When::Live, T("More frames queued: steadier FPS, slower response to input.",
                              "M\xc3\xa1s fotogramas en cola: FPS m\xc3\xa1s estables, respuesta m\xc3\xa1s lenta."));
        header(T("PERFORMANCE OVERLAY", "OVERLAY DE RENDIMIENTO"));
        choice(T("Show FPS on screen", "Mostrar FPS en pantalla"), {T("Off", "No"), T("On", "S\xc3\xad")},
               s.show_fps ? 1 : 0, [&s](int i) { Store(s.show_fps, i == 1, true); }, OwlStatus::Live,
               T("FPS, frame time and upscaler in a corner of the screen.",
                 "FPS, tiempo por fotograma y escalado en una esquina de la pantalla."));
        choice(T("Overlay position", "Posici\xc3\xb3n del overlay"),
               {T("Top left", "Arriba izquierda"), T("Top right", "Arriba derecha"),
                T("Bottom left", "Abajo izquierda"), T("Bottom right", "Abajo derecha")},
               s.overlay_corner, [&s](int i) { Store(s.overlay_corner, i, true); }, OwlStatus::Live,
               T("Where the performance overlay sits.", "D\xc3\xb3nde aparece el overlay de rendimiento."));
        break;
    }
    case OwlPageKeyboard: {
        header(T("MOUSE", "MOUSE"));
        on_off("mouse_look", "1", T("Aim with the mouse", "Apuntar con el mouse"), When::Restart,
               T("OWL's direct mouse aiming (off: the game's own camera input).",
                 "El apuntado directo con mouse de OWL (no: la entrada de c\xc3\xa1mara del juego).") + by_launcher);
        setting("mouse_sens", "1.0", T("Sensitivity", "Sensibilidad"), OwlSteps(0.2, 10.0, 0.1, 1, "%s"), When::Live,
                T("How far the view turns per mouse movement.", "Cu\xc3\xa1nto gira la vista por movimiento del mouse."));
        setting("mouse_turn_boost", "6", T("Fast turns", "Giros r\xc3\xa1pidos"), OwlSteps(1, 12, 1, 0, "%s"), When::Live,
                T("Extra turn speed for fast mouse movements.", "Velocidad extra para movimientos r\xc3\xa1pidos del mouse."));
        on_off("mouse_invert", "0", T("Invert Y axis", "Invertir eje Y"), When::Live,
               T("Mouse up looks down.", "Mouse hacia arriba mira hacia abajo."));
        header(T("AIMING", "APUNTADO"));
        on_off("mouse_look_ramp", "0", T("Turn smoothing", "Suavizado de giro"), When::Live,
               T("The game's turn acceleration on the mouse too.", "La aceleraci\xc3\xb3n de giro del juego tambi\xc3\xa9n con el mouse."));
        on_off("mouse_aim_assist", "0", T("Aim assist", "Ayuda de apuntado"), When::Live,
               T("The game's aim assist with the mouse.", "La ayuda de apuntado del juego con el mouse."));
        setting("mouse_ads", "100", T("Aim-down-sights sensitivity", "Sensibilidad al apuntar"), OwlSteps(20, 300, 10, 0, "%s%%"),
                When::Live, T("Sensitivity while aiming down the sights.", "Sensibilidad mientras apuntas con la mira."));
        setting("mouse_sprint_turn", "100", T("Sprint turn speed", "Giro al correr"), OwlSteps(100, 500, 25, 0, "%s%%"),
                When::Live, T("How fast the view turns while sprinting.", "Qu\xc3\xa9 tan r\xc3\xa1pido gira la vista al correr."));
        header(T("BUTTON ICONS", "ICONOS DE BOTONES"));
        setting("prompt_style", "0", T("In-game button icons", "Iconos de botones del juego"),
                {{"0", T("Automatic", "Autom\xc3\xa1tico")}, {"1", T("Keyboard and mouse", "Teclado y mouse")}, {"2", "PS4"},
                 {"3", "Xbox"}, {"4", "DualSense (PS5)"}, {"5", T("Nintendo (A/B, X/Y swapped)", "Nintendo (A/B, X/Y cambiados)")}},
                When::Live, T("Which icons the game shows for buttons. Automatic: the last device used.",
                              "Qu\xc3\xa9 iconos muestra el juego. Autom\xc3\xa1tico: el \xc3\xbaltimo dispositivo usado."));
        info(T("Key bindings", "Asignaci\xc3\xb3n de teclas"), T("Insert menu or launcher", "Men\xc3\xba Insert o launcher"),
             OwlStatus::Launcher, T("Rebinding keys and buttons needs a key capture: use the Insert menu (Controls) or the launcher.",
                                    "Reasignar teclas y botones necesita capturar una tecla: usa el men\xc3\xba Insert (Controles) o el launcher."));
        break;
    }
    case OwlPageController: {
        header(T("STICKS AND AIMING", "STICKS Y APUNTADO"));
        setting("pad_dead_zone", "0", T("Stick dead zone", "Zona muerta del stick"), OwlSteps(0, 30, 1, 0, "%s%%"), When::Live,
                T("Stick movement ignored around the centre (worn sticks).", "Movimiento ignorado alrededor del centro (sticks gastados)."));
        on_off("pad_look", "1", T("OWL stick aiming", "Apuntado con stick de OWL"), When::Live,
               T("OWL's smooth stick aiming (off: the game's own).", "El apuntado suave con stick de OWL (no: el del juego)."));
        setting("pad_look_sens", "100", T("Stick sensitivity", "Sensibilidad del stick"), OwlSteps(20, 400, 10, 0, "%s%%"), When::Live,
                T("How fast the view turns with the stick.", "Qu\xc3\xa9 tan r\xc3\xa1pido gira la vista con el stick."));
        setting("pad_look_curve", "16", T("Stick response curve", "Curva de respuesta del stick"), OwlSteps(10, 30, 1, 0, "%s"),
                When::Live, T("Higher: finer control near the centre.", "M\xc3\xa1s alto: control m\xc3\xa1s fino cerca del centro."));
        on_off("pad_look_ramp", "1", T("Turn smoothing", "Suavizado de giro"), When::Live,
               T("The game's turn acceleration on the stick.", "La aceleraci\xc3\xb3n de giro del juego con el stick."));
        on_off("pad_aim_assist", "1", T("Aim assist", "Ayuda de apuntado"), When::Live,
               T("The game's aim assist with a controller.", "La ayuda de apuntado del juego con mando."));
        setting("pad_ads", "100", T("Aim-down-sights sensitivity", "Sensibilidad al apuntar"), OwlSteps(20, 300, 10, 0, "%s%%"),
                When::Live, T("Sensitivity while aiming down the sights.", "Sensibilidad mientras apuntas con la mira."));
        setting("pad_sprint_turn", "100", T("Sprint turn speed", "Giro al correr"), OwlSteps(100, 500, 25, 0, "%s%%"), When::Live,
                T("How fast the view turns while sprinting.", "Qu\xc3\xa9 tan r\xc3\xa1pido gira la vista al correr."));
        header(T("VIBRATION AND SPEAKER", "VIBRACI\xc3\x93N Y ALTAVOZ"));
        setting("vibration", "100", T("Vibration", "Vibraci\xc3\xb3n"), OwlSteps(0, 100, 5, 0, "%s%%"), When::Live,
                T("Rumble strength (0% = off).", "Fuerza de la vibraci\xc3\xb3n (0% = apagada)."));
        setting("pad_speaker", "100", T("Controller speaker", "Altavoz del mando"), OwlSteps(0, 100, 5, 0, "%s%%"), When::Live,
                T("Sounds the PS4 sends to the controller's speaker; they play on your speakers.",
                  "Sonidos que la PS4 env\xc3\xad""a al altavoz del mando; suenan en tus altavoces."));
        header(T("LIGHT STRIP", "BARRA DE LUZ"));
        setting("light_strip", "game", T("Light strip", "Barra de luz"),
                {{"game", T("Game colours", "Colores del juego")}, {"custom", T("Custom colour", "Color propio")}, {"off", T("Off", "Apagada")}},
                When::Live, T("DualSense and DualShock 4: the game's colours, your colour, or dark.",
                              "DualSense y DualShock 4: los colores del juego, tu color o apagada."));
        {
            const std::string now = text_of(ini, "light_strip_color", "200,30,20");
            std::vector<OwlOption> options = {{"200,30,20", T("Helghast red", "Rojo Helghast")},
                                              {"0,90,255", T("VSA blue", "Azul VSA")},
                                              {"255,255,255", T("White", "Blanco")}};
            bool known = false;
            for (const auto& o : options) known = known || o.value == now;
            if (!known) options.insert(options.begin(), {now, Fmt("RGB %s", now.c_str())});
            setting("light_strip_color", "200,30,20", T("Light strip colour", "Color de la barra de luz"), options, When::Live,
                    T("The colour with Custom colour (any colour: the launcher or the Insert menu).",
                      "El color con Color propio (cualquier color: el launcher o el men\xc3\xba Insert)."));
        }
        header("DUALSENSE");
        setting("adaptive_triggers", "0", T("Adaptive triggers", "Gatillos adaptativos"),
                {{"0", T("Off", "No")}, {"1", T("Light", "Suave")}, {"2", T("Medium", "Medio")}, {"3", T("Strong", "Fuerte")}},
                When::Live, T("Resistance on L2 / R2 while aiming and shooting (DualSense).",
                              "Resistencia en L2 / R2 al apuntar y disparar (DualSense)."));
        setting("adaptive_trigger_style", "even", T("Trigger feel", "Sensaci\xc3\xb3n de los gatillos"),
                {{"even", T("Even (every weapon)", "Pareja (todas las armas)")}, {"weapon", T("Per weapon", "Por arma")}},
                When::Live, T("The same feel for every weapon, or one per weapon.", "La misma sensaci\xc3\xb3n para todas las armas, o una por arma."));
        setting("player_lights", "player", T("Player lights", "Luces de jugador"),
                {{"player", T("Player number", "N\xc3\xbamero de jugador")}, {"ammo", T("Ammo", "Munici\xc3\xb3n")}, {"health", T("Health", "Salud")}},
                When::Live, T("What the DualSense's five lights show.", "Lo que muestran las cinco luces del DualSense."));
        header(T("PORT MENU", "MEN\xc3\x9A DEL PORT"));
        setting("menu_combo", "0", T("Buttons that open the port menu", "Botones que abren el men\xc3\xba del port"),
                {{"0", "R3 + L2"}, {"1", "L3 + R3"}, {"2", "Share + Options"}, {"3", T("None (Insert only)", "Ninguno (solo Insert)")}},
                When::Live, T("The controller buttons for the Insert menu.", "Los botones del mando para el men\xc3\xba Insert."));
        break;
    }
    case OwlPageInterface: {
        header(T("INTERFACE", "INTERFAZ"));
        on_off("quick_menu", "1", T("Hold Select/Share: quick menu", "Mantener Select/Share: men\xc3\xba r\xc3\xa1pido"), When::Live,
               T("A small menu a controller alone can use.", "Un men\xc3\xba peque\xc3\xb1o que se usa solo con el mando."));
        on_off("quick_menu_hint", "1", T("Tips at startup", "Consejos al iniciar"), When::Live,
               T("A short note when the game starts: the Insert menu and the quick menu.",
                 "Una nota corta al iniciar el juego: el men\xc3\xba Insert y el men\xc3\xba r\xc3\xa1pido."));
        on_off("trophy_popups", "1", T("Trophy pop-ups", "Avisos de trofeos"), When::Live,
               T("A notice when a trophy unlocks.", "Un aviso cuando se desbloquea un trofeo."));
        on_off("owl_menu", "1", T("OWL tab in the game's Options", "Pesta\xc3\xb1""a OWL en las Opciones del juego"), When::Restart,
               T("This tab. Off: the game's Options as on PS4 (the Insert menu and the launcher keep every setting).",
                 "Esta pesta\xc3\xb1""a. No: las Opciones del juego como en PS4 (el men\xc3\xba Insert y el launcher tienen todos los ajustes)."));
        on_off("third_person", "0", T("Third-person camera (experimental)", "C\xc3\xa1mara en tercera persona (experimental)"),
               When::Restart, T("An experimental camera behind the player.", "Una c\xc3\xa1mara experimental detr\xc3\xa1s del jugador."));
        header(T("SOUND", "SONIDO"));
        setting("music_volume", "100", T("Music", "M\xc3\xbasica"), OwlSteps(0, 100, 5, 0, "%s%%"),
                music_slot.load() ? When::Live : When::Restart,
                T("Below 100%, replaces the game's own music volume. 0% mutes the music.",
                  "Por debajo de 100%, reemplaza el volumen de m\xc3\xbasica del juego. 0% la silencia."));
        setting("sound_output", "auto", T("Sound output", "Salida de sonido"),
                {{"auto", "Auto"}, {"stereo", T("Stereo", "Est\xc3\xa9reo")}, {"7.1", T("7.1 surround", "7.1 envolvente")}}, When::Live,
                T("7.1 surround: for spatial sound on headphones (Windows Sonic, Dolby Atmos, DTS).",
                  "7.1 envolvente: para sonido espacial en auriculares (Windows Sonic, Dolby Atmos, DTS)."));
        header(T("LANGUAGE AND DISCORD", "IDIOMA Y DISCORD"));
        setting("game_language", "auto", T("Game language", "Idioma del juego"),
                {{"auto", T("Automatic (Windows' language)", "Autom\xc3\xa1tico (idioma de Windows)")},
                 {"english", "English"}, {"french", "Fran\xc3\xa7""ais"}, {"spanish", "Espa\xc3\xb1ol"}, {"german", "Deutsch"},
                 {"italian", "Italiano"}, {"dutch", "Nederlands"}, {"portuguese", "Portugu\xc3\xaas"}, {"russian", "Russkiy"},
                 {"korean", "Korean"}, {"japanese", "Japanese"}, {"finnish", "Suomi"}, {"swedish", "Svenska"}, {"danish", "Dansk"},
                 {"norwegian", "Norsk"}, {"polish", "Polski"}, {"turkish", "T\xc3\xbcrk\xc3\xa7""e"}, {"arabic", "Arabic"}},
                When::Restart, T("The game's text and speech. A language your copy lacks falls back to English.",
                                 "El texto y las voces del juego. Un idioma que tu copia no tiene pasa a ingl\xc3\xa9s.") + by_launcher);
        on_off("discord_rpc", "1", T("Show on Discord that you are playing", "Mostrar en Discord que est\xc3\xa1s jugando"), When::Restart,
               T("Discord's \"Playing Killzone Shadow Fall\".", "El \"Jugando a Killzone Shadow Fall\" de Discord.") + by_launcher);
        {
            OwlRow r;
            r.kind = OwlRow::Action;
            r.label = T("All OWL settings", "Todos los ajustes de OWL");
            r.value = T("The port's own menu (Insert)", "El men\xc3\xba propio del port (Insert)");
            r.help = T("Every OWL setting, the advanced ones too, in the port's own menu.",
                       "Todos los ajustes de OWL, tambi\xc3\xa9n los avanzados, en el men\xc3\xba propio del port.");
            r.act = [] { SetOpen(true); };
            rows.push_back(std::move(r));
        }
        break;
    }
    case OwlPageCheats: {
        header(T("PLAYER", "JUGADOR"));
        on_off("cheat_god", "0", T("God mode", "Modo dios"), When::Live, T("No damage.", "Sin da\xc3\xb1o."));
        on_off("cheat_ammo", "0", T("Infinite ammo", "Munici\xc3\xb3n infinita"), When::Live,
               T("Magazines never run out.", "Los cargadores nunca se acaban."));
        on_off("cheat_no_reload", "0", T("No reload", "Sin recarga"), When::Live,
               T("Shoot without reloading.", "Dispara sin recargar."));
        on_off("cheat_sprint", "0", T("Unlimited sprint", "Sprint ilimitado"), When::Live,
               T("Sprint without tiring.", "Corre sin cansarte."));
        on_off("cheat_echo", "0", T("Continuous Tactical Echo", "Eco t\xc3\xa1""ctico continuo"), When::Live,
               T("The OWL's Tactical Echo stays on.", "El Eco t\xc3\xa1""ctico del OWL queda activo."));
        header(T("CAMPAIGN", "CAMPA\xc3\x91""A"));
        on_off("cheat_chapters", "0", T("Unlock all chapters", "Desbloquear todos los cap\xc3\xadtulos"), When::Live,
               T("Every chapter in the game's chapter select.", "Todos los cap\xc3\xadtulos en la selecci\xc3\xb3n de cap\xc3\xadtulos del juego."));
        break;
    }
    default:
        break;
    }
    return rows;
}

// Changes on every OWL page that take effect on the next start.
int OwlPendingCount(const OwlIni& ini) {
    int pending = 0;
    for (int page = 0; page < OwlSettingsPages; ++page) {
        for (const auto& row : OwlSettingsRows(page, ini)) {
            pending += row.status == OwlStatus::Pending;
        }
    }
    return pending;
}

std::vector<OwlRow> OwlSetupRows() {
    namespace P = Gow3PerfStats;
    auto& s = Gow3Settings::Get();
    if (overlay_instance) {
        P::Start(*overlay_instance);
    }
    const P::Sample sample = P::Latest();
    std::vector<OwlRow> rows;
    const auto header = [&](const char* text) {
        OwlRow r;
        r.kind = OwlRow::Header;
        r.label = text;
        rows.push_back(r);
    };
    const auto info = [&](std::string label, std::string value, std::string help = {}) {
        OwlRow r;
        r.kind = OwlRow::Info;
        r.label = std::move(label);
        r.value = std::move(value);
        r.help = std::move(help);
        rows.push_back(std::move(r));
    };
    header(T("THIS PC", "ESTE PC"));
    info(T("Graphics card", "Tarjeta gr\xc3\xa1""fica"), sample.gpu_name.empty() ? T("measuring...", "midiendo...") : sample.gpu_name);
    info(T("Video memory", "Memoria de v\xc3\xad""deo"),
         sample.vram_total_gb > 0 ? Fmt("%.1f / %.1f GB", sample.vram_used_gb, sample.vram_total_gb) : "n/a");
    info("RAM", sample.ram_total_gb > 0 ? Fmt("%.1f / %.1f GB", sample.ram_used_gb, sample.ram_total_gb) : "n/a");
    header(T("PICTURE", "IMAGEN"));
    info(T("Window", "Ventana"), Fmt("%d x %d", s.window_width.load(), s.window_height.load()));
    info(T("Game image", "Imagen del juego"), Fmt("%d x %d", s.image_width.load(), s.image_height.load()));
    info(T("3D scene", "Escena 3D"), Fmt("%d x %d", s.active_render_width.load(), s.active_render_height.load()));
    {
        const char* name = UpscalerLabel(s.upscaler);
        info(T("Upscaler", "Escalado"), *name ? name : T("Off", "No"));
    }
    info("DLSS", s.dlss_supported ? T("available", "disponible")
                 : s.dlss_problem.load() ? std::string(s.dlss_problem.load())
                                         : std::string(T("not available", "no disponible")));
    info("FSR 4", s.fsr4_supported ? T("available", "disponible")
                  : s.fsr4_problem.load() ? std::string(s.fsr4_problem.load())
                                          : std::string(T("not available", "no disponible")));
    info(T("Frame generation", "Generaci\xc3\xb3n de fotogramas"),
         s.frame_gen_problem.load() ? std::string(s.frame_gen_problem.load())
                                    : std::string(Gow3Settings::FrameGenName(s.frame_gen)));
    header(T("PACING", "RITMO"));
    info("FPS", Fmt("%.0f (%s %s)", frame_ms_avg > 0.0f ? 1000.0f / frame_ms_avg : 0.0f, T("limit", "l\xc3\xadmite"),
                    s.fps_limit ? std::to_string(s.fps_limit.load()).c_str() : T("none", "ninguno")));
    {
        static const char* const modes[] = {"Auto", "VSync (FIFO)", "Mailbox", "Immediate"};
        info(T("Present mode", "Modo de presentaci\xc3\xb3n"), modes[std::clamp(s.present_mode_used.load(), 0, 3)]);
    }
    info("NVIDIA Reflex", s.reflex_supported ? (s.reflex ? T("on", "activado") : T("off", "desactivado"))
                                             : T("not supported", "no compatible"));
    info("HDR", s.hdr_available ? (s.hdr_output ? T("on", "activado") : T("available, off", "disponible, desactivado"))
                                : T("display without HDR10", "pantalla sin HDR10"));
    header(T("FILES", "ARCHIVOS"));
    {
        const char* path = std::getenv("GOW3_CONFIG");
        info(T("Settings file", "Archivo de ajustes"), path && *path ? path : "gow3.ini",
             T("Shared by the launcher and this page.", "Compartido por el launcher y esta p\xc3\xa1gina."));
    }
    return rows;
}

void OwlLegendGlyph(ImDrawList* draw, ImFont* font, ImVec2 at, float u, int which, float alpha) {
    const float fs = 18.0f * u;
    // which: 0 accept, 1 back, 2 change (left/right)
    const ImU32 white = WithAlpha(OwlColor::White, alpha);
    const float r = 15.0f * u;
    const ImVec2 c(at.x + r, at.y + r);
    if (owl_last_pad) {
        static const char* style = std::getenv("GOW3_GLYPHS");
        const bool xbox = style && !std::strcmp(style, "xbox");
        if (which == 2) {  // D-pad left/right
            draw->AddTriangleFilled(ImVec2(c.x - r, c.y), ImVec2(c.x - r * 0.35f, c.y - r * 0.6f),
                                    ImVec2(c.x - r * 0.35f, c.y + r * 0.6f), white);
            draw->AddTriangleFilled(ImVec2(c.x + r, c.y), ImVec2(c.x + r * 0.35f, c.y - r * 0.6f),
                                    ImVec2(c.x + r * 0.35f, c.y + r * 0.6f), white);
            return;
        }
        draw->AddCircle(c, r, white, 32, 2.0f * u);
        if (xbox) {
            const char* letter = which == 0 ? "A" : "B";
            const ImVec2 size = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, letter);
            draw->AddText(font, fs, ImVec2(c.x - size.x * 0.5f, c.y - size.y * 0.5f), white, letter);
        } else if (which == 0) {  // Cross
            const float k = r * 0.45f;
            draw->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), white, 2.5f * u);
            draw->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), white, 2.5f * u);
        } else {  // Circle
            draw->AddCircle(c, r * 0.5f, white, 24, 2.5f * u);
        }
        return;
    }
    // Keyboard: the game's key caps (a white outlined box with the key's name).
    const char* key = which == 0 ? "ENTER" : which == 1 ? "ESC" : "< >";
    const ImVec2 size = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, key);
    const ImVec2 box(std::max(size.x + 16.0f * u, 2.0f * r), 2.0f * r);
    draw->AddRect(at, ImVec2(at.x + box.x, at.y + box.y), white, 2.0f * u, 0, 2.0f * u);
    draw->AddText(font, fs, ImVec2(at.x + (box.x - size.x) * 0.5f, at.y + (box.y - size.y) * 0.5f), white, key);
}

void OwlPage() {
    auto& s = Gow3Settings::Get();
    const int page = owl_page.load();
    const OwlIni ini = page == OwlPageSetup ? OwlIni{} : Gow3Settings::Texts();
    std::vector<OwlRow> rows = page == OwlPageSetup ? OwlSetupRows() : OwlSettingsRows(page, ini);
    if (page != OwlPageSetup) {
        if (const int changes = OwlPendingCount(ini); changes > 0) {
            OwlRow r;
            r.kind = OwlRow::Header;
            r.label = T("CHANGES FOR THE NEXT START", "CAMBIOS PARA EL PR\xc3\x93XIMO INICIO");
            rows.push_back(r);
            r = OwlRow{};
            r.kind = OwlRow::Action;
            r.label = T("Apply and restart", "Aplicar y reiniciar");
            r.value = OwlSpanish() ? Fmt("%d cambio(s): se pierde el progreso sin guardar", changes)
                                   : Fmt("%d change%s: unsaved progress is lost", changes, changes == 1 ? "" : "s");
            r.enabled = std::getenv("GOW3_RESTART_COMMAND") != nullptr;
            r.help = r.enabled ? T("Restarts the game now with every change marked \"applies next launch\" (all OWL pages).",
                                   "Reinicia el juego ahora con todos los cambios marcados \"al reiniciar\" (todas las p\xc3\xa1ginas de OWL).")
                               : T("Start the game from the launcher to restart from here.",
                                   "Inicia el juego desde el launcher para reiniciar desde aqu\xc3\xad.");
            r.act = [&s] {
                s.restart_unconfirmed = true;
                Gow3Settings::Save();
                std::puts("OWL menu: Apply and restart");
                std::fflush(stdout);
                runtime_restart();
            };
            rows.push_back(std::move(r));
        }
    }
    // Focus: a row that is not a header (Info rows can hold it: their help is shown).
    const auto selectable = [&](int i) { return i >= 0 && i < int(rows.size()) && rows[size_t(i)].kind != OwlRow::Header; };
    if (!selectable(owl_focus)) {
        int i = std::clamp(owl_focus, 0, int(rows.size()) - 1);
        while (i < int(rows.size()) && !selectable(i)) ++i;
        if (i >= int(rows.size())) {
            i = 0;
            while (i < int(rows.size()) && !selectable(i)) ++i;
        }
        owl_focus = i;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const auto pressed = [](ImGuiKey a, ImGuiKey b, bool repeat = true) {
        return ImGui::IsKeyPressed(a, repeat) || ImGui::IsKeyPressed(b, repeat);
    };
    const auto move_focus = [&](int step) {
        int i = owl_focus;
        for (int n = 0; n < int(rows.size()); ++n) {
            i += step;
            if (i < 0 || i >= int(rows.size())) return;
            if (selectable(i)) {
                owl_focus = i;
                return;
            }
        }
    };
    const auto change = [&](OwlRow& row, int step) {
        if (row.kind != OwlRow::Choice || !row.set || row.options.empty()) return;
        const int next = std::clamp(row.index + step, 0, int(row.options.size()) - 1);
        if (next != row.index) {
            row.set(next);
            row.index = next;
        }
    };
    bool close = false;
    if (pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow)) move_focus(1);
    if (pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow)) move_focus(-1);
    if (selectable(owl_focus)) {
        OwlRow& row = rows[size_t(owl_focus)];
        if (pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow)) change(row, 1);
        if (pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow)) change(row, -1);
        if (pressed(ImGuiKey_GamepadFaceDown, ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
            if (row.kind == OwlRow::Action && row.enabled && row.act) {
                row.act();
            } else if (row.kind == OwlRow::Choice && !row.options.empty()) {
                change(row, row.index + 1 < int(row.options.size()) ? 1 : -row.index);
            }
        }
    }
    if (pressed(ImGuiKey_GamepadFaceRight, ImGuiKey_Escape, false)) {
        close = true;
    }
    if (io.MouseWheel != 0.0f) move_focus(io.MouseWheel < 0.0f ? 1 : -1);

    // Geometry: Killzone lays its menus out at 1920x1080, centred (letterboxed on other shapes).
    const ImVec2 display = io.DisplaySize;
    const float u = std::min(display.x / 1920.0f, display.y / 1080.0f);
    const ImVec2 origin((display.x - 1920.0f * u) * 0.5f, (display.y - 1080.0f * u) * 0.5f);
    const auto P = [&](float x, float y) { return ImVec2(origin.x + x * u, origin.y + y * u); };
    const float alpha = std::clamp(float(OwlNowMs() - owl_opened_ms) / 150.0f, 0.0f, 1.0f);
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(display);
    ImGui::Begin("##owl_page", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImFont* font = owl_font ? owl_font : ImGui::GetFont();
    const auto text = [&](float x, float y, float size, ImU32 color, const std::string& t, float wrap = 0.0f) {
        draw->AddText(font, size * u, P(x, y), WithAlpha(color, alpha), t.c_str(), nullptr, wrap * u);
    };
    const auto text_width = [&](float size, const std::string& t) {
        return font->CalcTextSizeA(size * u, FLT_MAX, 0.0f, t.c_str()).x / u;
    };
    const auto rect = [&](float x0, float y0, float x1, float y1, ImU32 color) {
        draw->AddRectFilled(P(x0, y0), P(x1, y1), WithAlpha(color, alpha));
    };
    const auto line = [&](float x0, float y0, float x1, float y1, ImU32 color, float width = 1.5f) {
        draw->AddLine(P(x0, y0), P(x1, y1), WithAlpha(color, alpha), width * u);
    };
    // The game's "anchor" lines: a thin top line with short ticks, as on its panels.
    const auto anchors = [&](float x0, float y0, float x1) {
        line(x0, y0, x1, y0, OwlColor::Line);
        line(x0, y0, x0, y0 + 8, OwlColor::Line);
        line(x1, y0, x1, y0 + 8, OwlColor::Line);
    };

    const float left = 420.0f, width = 1080.0f;
    // Title bar (the tab box of the game's Options: 1080 x 92 at y 110).
    rect(left, 110, left + width, 202, OwlColor::Header);
    anchors(left - 10, 104, left + width + 10);
    text(left + 30, 122, 46, OwlColor::CyanText, "OWL");
    text(left + 30 + text_width(46, "OWL") + 18, 140, 26, OwlColor::White,
         OwlPageTitle(page));
    text(left + width - 30 - text_width(20, "Killzone Shadow Fall OWL"), 150, 20, OwlColor::Grey, "Killzone Shadow Fall OWL");

    // Rows: 1080 wide, the caption panel (510) and the value panel (560) as in the game's lists.
    const float top = 222.0f, row_h = 74.0f, header_h = 44.0f, bottom = 870.0f;
    std::vector<float> ys(rows.size());
    float y = 0.0f;
    for (size_t i = 0; i < rows.size(); ++i) {
        ys[i] = y;
        y += rows[i].kind == OwlRow::Header ? header_h : row_h;
    }
    const float total = y, view = bottom - top;
    float want = owl_scroll;
    if (selectable(owl_focus)) {
        const float fy = ys[size_t(owl_focus)];
        if (fy - want < 0.0f) want = fy - (owl_focus > 0 && rows[size_t(owl_focus - 1)].kind == OwlRow::Header ? header_h : 0.0f);
        if (fy + row_h - want > view) want = fy + row_h - view;
    }
    want = std::clamp(want, 0.0f, std::max(0.0f, total - view));
    owl_scroll += (want - owl_scroll) * std::min(1.0f, io.DeltaTime * 18.0f);
    if (std::abs(want - owl_scroll) < 0.5f) owl_scroll = want;
    draw->PushClipRect(P(left - 20, top - 4), P(left + width + 20, bottom), true);
    const ImVec2 mouse = io.MousePos;
    for (size_t i = 0; i < rows.size(); ++i) {
        OwlRow& row = rows[i];
        const float ry = top + ys[i] - owl_scroll;
        if (ry > bottom || ry + row_h < top - 4) continue;
        if (row.kind == OwlRow::Header) {
            text(left + 8, ry + 10, 22, OwlColor::Grey, row.label);
            line(left + 8 + text_width(22, row.label) + 14, ry + 24, left + width, ry + 24, OwlColor::Line, 1.0f);
            continue;
        }
        const bool focused = int(i) == owl_focus;
        // Mouse: hovering a row focuses it; a click on the value's arrows or the caption acts.
        const ImVec2 a = P(left, ry), b = P(left + width, ry + row_h - 6);
        if (mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y && mouse.y < P(0, bottom).y &&
            (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
            owl_focus = int(i);
        }
        if (focused && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && mouse.y >= a.y && mouse.y < b.y) {
            const float mx = (mouse.x - origin.x) / u;
            if (row.kind == OwlRow::Choice && mx >= left + 520) {
                change(row, mx < left + 520 + 280 ? -1 : 1);
            } else if (row.kind == OwlRow::Action && row.enabled && row.act) {
                row.act();
            }
        }
        rect(left, ry, left + width, ry + row_h - 6, OwlColor::Panel);
        anchors(left, ry, left + 510);
        anchors(left + 520, ry, left + width);
        // Caption button (440 x 50): the cyan bar when focused, slate with cyan text otherwise.
        const float bx = left + 14, by = ry + 10, bw = 482, bh = 48;
        const bool active = row.enabled && row.status != OwlStatus::Unavailable;
        if (focused) {
            rect(bx, by, bx + bw, by + bh, OwlColor::Cyan);
            text(bx + 20, by + 9, 27, OwlColor::FocusText, row.label);
        } else {
            rect(bx, by, bx + bw, by + bh, OwlColor::Slate);
            line(bx, by + 4, bx, by + bh - 4, OwlColor::CyanText, 2.0f);
            line(bx + bw, by + 4, bx + bw, by + bh - 4, OwlColor::CyanText, 2.0f);
            text(bx + 20, by + 9, 27, active ? OwlColor::CyanText : OwlColor::Dim, row.label);
        }
        // Value panel (560): "< value >" for choices, text for the others; the status under it.
        const float vx = left + 520, vw = 560;
        std::string value = row.kind == OwlRow::Choice ? row.options[size_t(row.index)] : row.value;
        const float vsize = 25.0f;
        float vwidth = text_width(vsize, value);
        if (row.kind == OwlRow::Choice) {
            const ImU32 arrow = focused ? OwlColor::White : OwlColor::Dim;
            const float cy = ry + 26;
            if (row.index > 0) {
                draw->AddTriangleFilled(P(vx + 24, cy), P(vx + 38, cy - 10), P(vx + 38, cy + 10), WithAlpha(arrow, alpha));
            }
            if (row.index + 1 < int(row.options.size())) {
                draw->AddTriangleFilled(P(vx + vw - 24, cy), P(vx + vw - 38, cy - 10), P(vx + vw - 38, cy + 10),
                                        WithAlpha(arrow, alpha));
            }
            text(vx + (vw - vwidth) * 0.5f, ry + 11, vsize, active ? OwlColor::White : OwlColor::Dim, value);
        } else {
            const float max_w = vw - 30;
            while (vwidth > max_w && value.size() > 4) {  // long paths: keep the end
                value = "..." + value.substr(std::min(value.size(), size_t(8)));
                vwidth = text_width(vsize - 3, value);
            }
            text(vx + 14, ry + 11, row.kind == OwlRow::Action ? 21.0f : vsize - 3,
                 row.kind == OwlRow::Action ? OwlColor::Grey : OwlColor::White, value);
        }
        if (const char* status = StatusText(row.status); *status) {
            const ImU32 color = row.status == OwlStatus::Pending ? OwlColor::Amber
                                : row.status == OwlStatus::Live ? WithAlpha(OwlColor::CyanText, 0.7f)
                                                                : OwlColor::Dim;
            const float sw = text_width(17, status);
            text(row.kind == OwlRow::Choice ? vx + (vw - sw) * 0.5f : vx + 14, ry + 42, 17, color, status);
        }
    }
    draw->PopClipRect();
    // Scroll hints.
    if (owl_scroll > 1.0f) {
        draw->AddTriangleFilled(P(960, top - 12), P(950, top - 2), P(970, top - 2), WithAlpha(OwlColor::Line, alpha));
    }
    if (owl_scroll + view < total - 1.0f) {
        draw->AddTriangleFilled(P(960, bottom + 12), P(950, bottom + 2), P(970, bottom + 2), WithAlpha(OwlColor::Line, alpha));
    }
    // Help of the focused row (the game shows descriptions in the panel beside the caption).
    rect(left, 888, left + width, 968, OwlColor::Panel);
    anchors(left, 888, left + width);
    if (selectable(owl_focus)) {
        text(left + 20, 900, 21, OwlColor::White, rows[size_t(owl_focus)].help, width - 40);
    }
    // Legend bar (bottom line and button prompts, as on every page of the game).
    line(60, 1000, 1860, 1000, OwlColor::Line, 1.5f);
    float lx = 1860;
    const auto legend = [&](int which, const char* label) {
        const float lw = text_width(24, label);
        lx -= lw;
        text(lx, 1020, 24, OwlColor::White, label);
        float glyph_w = 30;
        if (!owl_last_pad) {
            const char* key = which == 0 ? "ENTER" : which == 1 ? "ESC" : "< >";
            glyph_w = std::max(text_width(18, key) + 16, 30.0f);
        }
        lx -= glyph_w + 12;
        OwlLegendGlyph(draw, font, P(lx, 1017), u, which, alpha);
        lx -= 40;
    };
    legend(1, T("Back", "Atr\xc3\xa1s"));
    if (page != OwlPageSetup) {
        legend(2, T("Change", "Cambiar"));
    }
    if (selectable(owl_focus) && rows[size_t(owl_focus)].kind == OwlRow::Action) {
        legend(0, T("Select", "Seleccionar"));
    }
    ImGui::End();
    (void)s;
    if (close) {
        CloseOwlPage();
    }
}

// The game's text dialog: what is typed, and how to finish (keyboard or controller).
void TextEntryBox() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.42f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(viewport->WorkSize.x * 0.32f, 0.0f),
                                        ImVec2(viewport->WorkSize.x * 0.8f, FLT_MAX));
    ImGui::SetNextWindowBgAlpha(0.92f);
    ImGui::Begin("##text_entry", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::TextColored(ImVec4(0.85f, 0.72f, 0.45f, 1.0f), "%s", text_entry_prompt.c_str());
    ImGui::Separator();
    ImGui::SetWindowFontScale(1.4f);
    ImGui::Text("%s_", text_entry_text.c_str());
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();
    ImGui::TextDisabled("Keyboard: type, Backspace to erase, Enter = OK, Esc = cancel");
    ImGui::TextDisabled("%s", PadText("Controller: Cross (A) = OK, Circle (B) = cancel", "Controller: A = OK, B = cancel", "Controller: B = OK, A = cancel"));
    ImGui::End();
}

void ChoiceBox() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(viewport->WorkSize.x * 0.36f, 0.0f),
                                        ImVec2(viewport->WorkSize.x * 0.8f, viewport->WorkSize.y * 0.8f));
    ImGui::SetNextWindowBgAlpha(0.94f);
    ImGui::Begin("##choice", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::TextColored(ImVec4(0.85f, 0.72f, 0.45f, 1.0f), "%s", choice_title.c_str());
    ImGui::Separator();
    // Save pictures are 228x128; rows without one keep the text aligned when others have one.
    const bool pictures = std::any_of(choice_textures.begin(), choice_textures.end(),
                                      [](ImTextureData* tex) { return tex != nullptr; });
    const ImVec2 picture_size(228.0f * base_scale, 128.0f * base_scale);
    for (int i = 0; i < int(choice_items.size()); ++i) {
        const bool selected = i == choice_index;
        ImGui::BeginGroup();
        ImTextureData* tex = i < int(choice_textures.size()) ? choice_textures[i] : nullptr;
        if (tex) {
            ImGui::Image(tex->GetTexRef(), picture_size);
        } else if (pictures) {
            ImGui::Dummy(picture_size);
        }
        if (pictures) {
            ImGui::SameLine();
        }
        if (selected) {
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.55f, 1.0f), "> %s", choice_items[i].c_str());
        } else {
            ImGui::Text("  %s", choice_items[i].c_str());
        }
        ImGui::EndGroup();
        if (selected) {
            if (pictures) {
                const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                const float pad = 3.0f * base_scale;
                ImGui::GetWindowDrawList()->AddRect(ImVec2(min.x - pad, min.y - pad),
                                                    ImVec2(max.x + pad, max.y + pad),
                                                    IM_COL32(255, 230, 140, 255), 0.0f, 0,
                                                    2.0f * base_scale);
            }
            ImGui::SetScrollHereY();
        }
    }
    ImGui::Separator();
    ImGui::TextDisabled("%s", PadText("Up/Down or D-pad: choose   Enter or Cross (A): OK   Esc or Circle (B): cancel", "Up/Down or D-pad: choose   Enter or A: OK   Esc or B: cancel", "Up/Down or D-pad: choose   Enter or B: OK   Esc or A: cancel"));
    ImGui::End();
}

void LoadingScreen() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x * 0.4f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);
    ImGui::Begin("##loading", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
    const u32 done = loading_done, total = loading_total;
    ImGui::SetWindowFontScale(1.6f);
    ImGui::TextUnformatted(total ? "Loading shader cache..." : "Preparing graphics...");
    ImGui::SetWindowFontScale(1.0f);
    if (const char* stage = loading_stage) {
        ImGui::TextUnformatted(stage);
    }
    if (total) {
        char count[64];
        std::snprintf(count, sizeof(count), "%u / %u (%u%%)", done, total,
                      u32(u64(done) * 100 / total));
        ImGui::ProgressBar(float(done) / float(total), ImVec2(-1.0f, 0.0f), count);
    }
    ImGui::TextDisabled("The first start after an update takes longer.");
    ImGui::End();
}

void FpsCounter() {
    const auto& s = Gow3Settings::Get();
    const std::string text = OverlayText();
    if (text.empty()) {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float pad = 12.0f * base_scale;
    const int corner = s.overlay_corner;
    const bool right = corner == 1 || corner == 3, bottom = corner >= 2;
    ImGui::SetNextWindowPos(ImVec2(right ? viewport->WorkPos.x + viewport->WorkSize.x - pad : viewport->WorkPos.x + pad,
                                   bottom ? viewport->WorkPos.y + viewport->WorkSize.y - pad : viewport->WorkPos.y + pad),
                            ImGuiCond_Always, ImVec2(right ? 1.0f : 0.0f, bottom ? 1.0f : 0.0f));
    ImGui::SetNextWindowBgAlpha(s.overlay_opacity / 100.0f);
    ImGui::Begin("##fps", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::SetWindowFontScale(s.overlay_scale / 100.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::End();
}

void BackgroundLoading() {
    const u32 done = background_done, total = std::max(background_total.load(), 1u);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float pad = 12.0f * base_scale;
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + pad,
                                   viewport->WorkPos.y + viewport->WorkSize.y - pad),
                            ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.35f);
    ImGui::Begin("##background_loading", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::TextDisabled("Loading shader cache %u%%", u32(u64(done) * 100 / total));
    ImGui::End();
}

s64 NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool NoticeActive() {
    return notice_until.load(std::memory_order_relaxed) > NowMs();
}

void Notice() {
    std::string text;
    {
        std::scoped_lock lock{notice_mutex};
        text = notice_text;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float pad = 12.0f * base_scale;
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - pad,
                                   viewport->WorkPos.y + viewport->WorkSize.y - pad),
                            ImGuiCond_Always, ImVec2(1.0f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::Begin("##notice", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::TextUnformatted(text.c_str());
    ImGui::End();
}

// A short two-note chime made here (no sound file), played on its own SDL stream while a trophy pop-up
// shows. Only when the game's audio is up already (SDL audio is initialised by the runtime, which may
// restart it: the stream is opened per pop-up and closed with it) and the "Trophy pop-ups" setting is on.
SDL_AudioStream* chime_stream = nullptr;

void StopChime() {
    if (chime_stream) {
        SDL_DestroyAudioStream(chime_stream);
        chime_stream = nullptr;
    }
}

void StartChime() {
    StopChime();
    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO)) {
        return;
    }
    constexpr int kRate = 48000;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, kRate};
    chime_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!chime_stream) {
        return;
    }
    // E6 then B6 (a fifth up), each a soft sine with a quick attack and a long fade; 0.9 s.
    std::vector<float> samples(size_t(kRate) * 9 / 10 * 2, 0.0f);
    const float notes[2] = {1318.5f, 1975.5f};
    for (int n = 0; n < 2; ++n) {
        const size_t begin = size_t(n) * kRate * 12 / 100, length = size_t(kRate) * 7 / 10;
        for (size_t i = 0; i < length && begin + i < samples.size() / 2; ++i) {
            const float t = float(i) / float(kRate);
            const float attack = std::min(1.0f, t / 0.004f);
            const float tone = std::sin(2.0f * IM_PI * notes[n] * t) + 0.25f * std::sin(4.0f * IM_PI * notes[n] * t);
            const float sample = 0.09f * attack * std::exp(-t * 5.5f) * tone;
            samples[(begin + i) * 2] += sample;
            samples[(begin + i) * 2 + 1] += sample;
        }
    }
    SDL_PutAudioStreamData(chime_stream, samples.data(), int(samples.size() * sizeof(float)));
    SDL_FlushAudioStream(chime_stream);
    SDL_ResumeAudioStreamDevice(chime_stream);
}

// OWL 1.2: the pop-up for an earned trophy, in the style of the PS4's: top left (below the performance
// overlay when that sits there), the trophy's icon, a small cup of its grade, "Trophy earned" and the
// name (or "Trophy #n" without the player's key), for about 5 seconds, sliding in and fading out.
// Several earned together wait their turn.
void TrophyToast() {
    constexpr s64 kShowMs = 5000, kFadeInMs = 250, kFadeOutMs = 600, kIconWaitMs = 1500;
    const s64 now = NowMs();
    if (toast_id >= 0 && toast_start && now >= toast_start + kShowMs) {
        toast_id = -1;
        toast_active = false;
        StopChime();
    }
    if (toast_id < 0) {
        int id = 0;
        if (!Gow3Trophy::PopToast(id)) {
            return;
        }
        const Gow3Trophy::View view = Gow3Trophy::Snapshot();
        toast_id = id;
        toast_start = 0;
        toast_icon_wait = now + kIconWaitMs;
        toast_expects_icon = std::find(view.ids.begin(), view.ids.end(), id) != view.ids.end();
        toast_active = true;
    }
    const auto found = trophy_textures.find(toast_id);
    ImTextureData* tex = found != trophy_textures.end() ? found->second : nullptr;
    const Gow3Trophy::View toast_view = Gow3Trophy::Snapshot();
    const Gow3Trophy::Trophy* trophy = toast_view.names ? toast_view.names->Find(toast_id) : nullptr;
    if (!toast_start) {
        // The icon is decoded in the background: shown as soon as it is ready (a moment at most).
        if (toast_expects_icon && found == trophy_textures.end() && now < toast_icon_wait) {
            return;
        }
        toast_start = now;
        StartChime();
    }
    const s64 age = now - toast_start;
    const float alpha = std::clamp(std::min(float(age) / float(kFadeInMs), float(kShowMs - age) / float(kFadeOutMs)),
                                   0.0f, 1.0f);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float pad = 12.0f * base_scale;
    float top = viewport->WorkPos.y + pad;
    // The performance overlay's corner 0 is the same one: the pop-up sits below it.
    if (Gow3Settings::Get().show_fps && !menu_open && Gow3Settings::Get().overlay_corner == 0) {
        if (const ImGuiWindow* fps = ImGui::FindWindowByName("##fps"); fps && fps->WasActive) {
            top += fps->Size.y + pad * 0.5f;
        }
    }
    const float slide = std::clamp(1.0f - float(age) / float(kFadeInMs), 0.0f, 1.0f); // 1 -> 0 while it arrives
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + pad - slide * 40.0f * base_scale, top), ImGuiCond_Always,
                            ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * base_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * base_scale, 10.0f * base_scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(24, 26, 32, 235));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(90, 96, 112, 160));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::Begin("##trophy_toast", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
    const float icon = 56.0f * base_scale;
    if (tex) {
        ImGui::Image(tex->GetTexRef(), ImVec2(icon, icon));
        ImGui::SameLine();
    }
    ImGui::BeginGroup();
    const float line = ImGui::GetTextLineHeightWithSpacing();
    if (tex) {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, (icon - line * 2.0f) * 0.5f));
    }
    CupItem(trophy ? trophy->grade : '?', ImGui::GetTextLineHeight());
    ImGui::SameLine(0.0f, 5.0f * base_scale);
    ImGui::TextColored(ImVec4(0.72f, 0.76f, 0.84f, 1.0f), "Trophy earned");
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 300.0f * base_scale);
    if (trophy && !trophy->name.empty()) {
        ImGui::TextWrapped("%s", trophy->name.c_str());
    } else {
        ImGui::Text("Trophy #%d", toast_id);
    }
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(170.0f * base_scale, 0.0f));
    ImGui::EndGroup();
    ImGui::End();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
}

} // namespace

void ShowNotice(const std::string& text, int milliseconds) {
    {
        std::scoped_lock lock{notice_mutex};
        notice_text = text;
    }
    notice_until.store(NowMs() + milliseconds, std::memory_order_relaxed);
}

void Init(const Vulkan::Instance& instance, vk::Format format, u32 image_count) {
    std::scoped_lock lock{imgui_mutex};
    if (initialized) {
        return;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // window positions are not kept
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.BackendPlatformName = "gow3";

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.Colors[ImGuiCol_WindowBg].w = 0.92f;
    // Killzone port: green accents instead of the dark theme's blue (the other ports keep it).
    const auto green = [](float alpha) { return ImVec4(0.30f, 0.78f, 0.38f, alpha); };
    ImVec4* colors = style.Colors;
    colors[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.30f, 0.16f, 0.54f);
    colors[ImGuiCol_FrameBgHovered] = green(0.40f);
    colors[ImGuiCol_FrameBgActive] = green(0.67f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.28f, 0.14f, 1.0f);
    colors[ImGuiCol_CheckMark] = green(1.0f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.24f, 0.66f, 0.32f, 1.0f);
    colors[ImGuiCol_SliderGrabActive] = green(1.0f);
    colors[ImGuiCol_Button] = green(0.40f);
    colors[ImGuiCol_ButtonHovered] = green(1.0f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.12f, 0.62f, 0.24f, 1.0f);
    colors[ImGuiCol_Header] = green(0.31f);
    colors[ImGuiCol_HeaderHovered] = green(0.80f);
    colors[ImGuiCol_HeaderActive] = green(1.0f);
    colors[ImGuiCol_SeparatorHovered] = ImVec4(0.12f, 0.50f, 0.20f, 0.78f);
    colors[ImGuiCol_SeparatorActive] = ImVec4(0.12f, 0.50f, 0.20f, 1.0f);
    colors[ImGuiCol_ResizeGrip] = green(0.20f);
    colors[ImGuiCol_ResizeGripHovered] = green(0.67f);
    colors[ImGuiCol_ResizeGripActive] = green(0.95f);
    colors[ImGuiCol_Tab] = ImVec4(0.13f, 0.34f, 0.18f, 0.86f);
    colors[ImGuiCol_TabHovered] = green(0.80f);
    colors[ImGuiCol_TabSelected] = ImVec4(0.18f, 0.48f, 0.24f, 1.0f);
    colors[ImGuiCol_TabSelectedOverline] = green(1.0f);
    colors[ImGuiCol_TabDimmed] = ImVec4(0.07f, 0.15f, 0.09f, 0.97f);
    colors[ImGuiCol_TabDimmedSelected] = ImVec4(0.12f, 0.30f, 0.16f, 1.0f);
    colors[ImGuiCol_TextSelectedBg] = green(0.35f);
    colors[ImGuiCol_NavCursor] = green(1.0f);
    colors[ImGuiCol_TextLink] = green(1.0f);

    ImFontConfig font_config;
    font_config.FontDataOwnedByAtlas = false;
    io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(gow3_font_ttf),
                                   int(gow3_font_ttf_end - gow3_font_ttf), 18.0f, &font_config);
#ifdef _WIN32
    // OWL page: Noto Sans (the port's stand-in for the PS4 system font), closer to the game's menus.
    ImFontConfig owl_config;
    owl_config.FontDataOwnedByAtlas = false;
    owl_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(gow3_system_font_ttf),
                                              int(gow3_system_font_ttf_end - gow3_system_font_ttf), 18.0f,
                                              &owl_config);
#endif

    const vk::Instance vk_instance = instance.GetInstance();
    ImGui_ImplVulkan_LoadFunctions(
        instance.ApiVersion(),
        [](const char* name, void* user) {
            return VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr(
                *static_cast<const vk::Instance*>(user), name);
        },
        const_cast<vk::Instance*>(&vk_instance));

    const VkFormat color_format = static_cast<VkFormat>(format);
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = instance.ApiVersion();
    info.Instance = vk_instance;
    info.PhysicalDevice = instance.GetPhysicalDevice();
    info.Device = instance.GetDevice();
    info.QueueFamily = instance.GetGraphicsQueueFamilyIndex();
    info.Queue = instance.GetGraphicsQueue();
    // Font atlas plus the save list pictures (up to 33, and a closed list's until freed).
    info.DescriptorPoolSize = 128;
    info.MinImageCount = std::max(image_count, 2u);
    info.ImageCount = std::max(image_count, 2u);
    info.UseDynamicRendering = true;
    info.PipelineInfoMain.PipelineRenderingCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR,
        .colorAttachmentCount = 1,
        .pColorAttachmentFormats = &color_format,
    };
    if (!ImGui_ImplVulkan_Init(&info)) {
        std::printf("Overlay: ImGui Vulkan backend init failed\n");
        ImGui::DestroyContext();
        return;
    }
    overlay_instance = &instance;
    overlay_format = color_format;
    initialized = true;
    std::printf("Overlay: menu ready (Insert or R3+L2)\n");
}

void UpdateTextInput(SDL_Window* window) {
    bool want = false;
    {
        std::scoped_lock lock{imgui_mutex};
        want = initialized && menu_open && ImGui::GetIO().WantTextInput;
    }
    if (want != SDL_TextInputActive(window)) {
        if (want) {
            SDL_StartTextInput(window);
        } else {
            SDL_StopTextInput(window);
        }
    }
}

// imgui_mutex held. The backend frees a texture some frames after its last use.
void RetireChoiceTextures() {
    for (ImTextureData* tex : choice_textures) {
        if (tex) {
            tex->WantDestroyNextFrame = true;
            choice_retired.push_back(tex);
        }
    }
    choice_textures.clear();
    choice_pictures.clear();
    choice_retiring = !choice_retired.empty();
}

// imgui_mutex held, before NewFrame: new pictures become textures, destroyed ones are freed.
void UpdateChoiceTextures() {
    if (!choice_pictures.empty()) {
        choice_textures.assign(choice_pictures.size(), nullptr);
        for (size_t i = 0; i < choice_pictures.size(); ++i) {
            const Gow3Png::Image& picture = choice_pictures[i];
            if (picture.rgba.empty()) {
                continue;
            }
            ImTextureData* tex = IM_NEW(ImTextureData)();
            tex->Create(ImTextureFormat_RGBA32, picture.width, picture.height);
            std::memcpy(tex->GetPixels(), picture.rgba.data(), picture.rgba.size());
            ImGui::RegisterUserTexture(tex);
            choice_textures[i] = tex;
        }
        choice_pictures.clear();
    }
    std::erase_if(choice_retired, [](ImTextureData* tex) {
        if (tex->Status != ImTextureStatus_Destroyed) {
            return false;
        }
        ImGui::UnregisterUserTexture(tex);
        IM_DELETE(tex);
        return true;
    });
    choice_retiring = !choice_retired.empty();
}

// imgui_mutex held, before NewFrame: icons the decoder finished become textures (kept for the run;
// an icon that could not be decoded gets a null entry so nothing waits for it).
void UpdateTrophyTextures() {
    std::vector<Gow3Trophy::Decoded> done;
    Gow3Trophy::TakeDecoded(done);
    for (const Gow3Trophy::Decoded& item : done) {
        ImTextureData* tex = nullptr;
        if (!item.image.rgba.empty()) {
            tex = IM_NEW(ImTextureData)();
            tex->Create(ImTextureFormat_RGBA32, item.image.width, item.image.height);
            std::memcpy(tex->GetPixels(), item.image.rgba.data(), item.image.rgba.size());
            ImGui::RegisterUserTexture(tex);
        }
        trophy_textures[item.id] = tex;
    }
}

// The save list takes the keys and buttons that move and confirm; the rest stays with the game
// (held neutral by CapturesInput).
bool HandleChoiceEvent(const SDL_Event& event) {
    int move = 0, finish = 0; // finish: 1 accept, 2 cancel
    if (event.type == SDL_EVENT_KEY_DOWN) {
        const SDL_Keycode key = event.key.key;
        move = key == SDLK_UP || key == SDLK_W ? -1 : key == SDLK_DOWN || key == SDLK_S ? 1 : 0;
        finish = key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE ? 1
                 : key == SDLK_ESCAPE || key == SDLK_BACKSPACE                   ? 2
                                                                                 : 0;
    } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        const u8 button = event.gbutton.button;
        move = button == SDL_GAMEPAD_BUTTON_DPAD_UP ? -1 : button == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? 1 : 0;
        finish = button == SDL_GAMEPAD_BUTTON_SOUTH ? 1 : button == SDL_GAMEPAD_BUTTON_EAST ? 2 : 0;
    } else {
        return event.type == SDL_EVENT_KEY_UP || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP;
    }
    const int count = int(choice_items.size());
    if (move && count) {
        choice_index = (choice_index + move + count) % count;
    }
    if (finish) {
        choice_result = finish == 1 && count ? choice_index : -2;
        choice_active = false;
        RetireChoiceTextures();
    }
    return true;
}

// imgui_mutex held. The key or mouse button for the action picked in the key bindings list.
void CaptureKey(const std::string& key) {
    if (!Gow3Bindings::Bindable(key)) {
        capture_refused = true;
        return;
    }
    const std::string spec = Gow3Settings::ButtonSpec(false);
    Gow3Settings::SetButtonSpec(false, Gow3Bindings::Assign(spec, capture_action, key));
    std::printf("Controls: key %s = %s\n", Gow3Bindings::Actions[capture_action].name, key.c_str());
    capture_action = -1;
    capture_refused = false;
    dirty = true;
}

// imgui_mutex held, while capture_action waits: presses belong to the binding (releases go on to
// the menu as usual). Esc, or Circle / B on a controller, cancels.
bool HandleCaptureEvent(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.repeat) {
            return true;
        }
        if (event.key.key == SDLK_INSERT) {
            capture_action = -1; // closes the menu as usual
            return false;
        }
        if (event.key.key == SDLK_ESCAPE) {
            capture_action = -1;
            capture_refused = false;
            return true;
        }
        CaptureKey(SDL_GetScancodeName(event.key.scancode));
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        const u8 button = event.button.button;
        CaptureKey(button == SDL_BUTTON_LEFT     ? "Mouse Left"
                   : button == SDL_BUTTON_MIDDLE ? "Mouse Middle"
                   : button == SDL_BUTTON_RIGHT  ? "Mouse Right"
                   : button == SDL_BUTTON_X1     ? "Mouse 4"
                   : button == SDL_BUTTON_X2     ? "Mouse 5"
                                                 : "");
        return true;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        const float y = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
        if (y != 0.0f) {
            CaptureKey(y > 0.0f ? "Wheel Up" : "Wheel Down");
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) {
            capture_action = -1;
            capture_refused = false;
        }
        return true;
    default:
        return false;
    }
}

bool HandleEvent(const SDL_Event& event) {
    std::scoped_lock lock{imgui_mutex};
    if (!initialized) {
        return false;
    }
    if (choice_active && !menu_open) {
        return HandleChoiceEvent(event);
    }
    if (menu_open && capture_action >= 0 && HandleCaptureEvent(event)) {
        return true;
    }
    ImGuiIO& io = ImGui::GetIO();
    const bool is_open = menu_open || quick_open || owl_page >= 0;
    // Insert / R3+L2: the settings menu (from the quick menu too); Esc closes either.
    const auto toggle_menu = [] {
        if (quick_open) {
            SetQuickOpen(false);
            SetOpen(true);
        } else {
            SetOpen(!menu_open);
        }
    };
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        const bool down = event.type == SDL_EVENT_KEY_DOWN;
        static const bool capture_key = [] {
            const char* env = std::getenv("GOW3_FRAME_CAPTURE_KEY");
            return env && *env == '1';
        }();
        if (event.key.key == SDLK_F12) {
            if (down && !event.key.repeat) {
                VideoCore::RequestScreenshot(VideoCore::ScreenshotRequest::GameOnly);
            }
            return true;
        }
        if (down && !event.key.repeat && capture_key && event.key.key == SDLK_F11) {
            Vulkan::FrameCapture::Request();
            return true;
        }
        if (down && !event.key.repeat &&
            (event.key.key == SDLK_INSERT || (is_open && event.key.key == SDLK_ESCAPE))) {
            if (event.key.key == SDLK_INSERT) {
                toggle_menu();
            } else if (quick_open) {
                SetQuickOpen(false);
            } else if (menu_open) {
                SetOpen(false); // back to the OWL page when it is open under the menu
            } else {
                CloseOwlPage();
            }
            return true;
        }
        if (!is_open) {
            return false;
        }
        owl_last_pad = false;
        io.AddKeyEvent(ImGuiMod_Ctrl, (event.key.mod & SDL_KMOD_CTRL) != 0);
        io.AddKeyEvent(ImGuiMod_Shift, (event.key.mod & SDL_KMOD_SHIFT) != 0);
        io.AddKeyEvent(ImGuiMod_Alt, (event.key.mod & SDL_KMOD_ALT) != 0);
        if (const ImGuiKey key = KeyFromSdl(event.key.key); key != ImGuiKey_None) {
            io.AddKeyEvent(key, down);
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const bool down = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        const u8 button = event.gbutton.button;
        // R3+L2 by default (L3+R3 is a game action in God of War III); menu_combo picks another.
        const int combo = Gow3Settings::Get().menu_combo.load();
        bool* held = button == SDL_GAMEPAD_BUTTON_RIGHT_STICK ? &r3_down
                     : button == SDL_GAMEPAD_BUTTON_LEFT_STICK ? &l3_down
                     : button == SDL_GAMEPAD_BUTTON_BACK       ? &back_down
                     : button == SDL_GAMEPAD_BUTTON_START      ? &start_down
                                                               : nullptr;
        if (held) {
            const bool was = *held;
            *held = down;
            const bool pressed = down && !was;
            const bool r3_l2 = combo == 0 && button == SDL_GAMEPAD_BUTTON_RIGHT_STICK && l2_down;
            const bool l3_r3 = combo == 1 && l3_down && r3_down &&
                               (button == SDL_GAMEPAD_BUTTON_LEFT_STICK || button == SDL_GAMEPAD_BUTTON_RIGHT_STICK);
            const bool back_start = combo == 2 && back_down && start_down &&
                                    (button == SDL_GAMEPAD_BUTTON_BACK || button == SDL_GAMEPAD_BUTTON_START);
            if (pressed && (r3_l2 || l3_r3 || back_start)) {
                toggle_menu();
                return true;
            }
        }
        if (!is_open) {
            return false;
        }
        owl_last_pad = true;
        if (const ImGuiKey key = KeyFromGamepad(button); key != ImGuiKey_None) {
            io.AddKeyEvent(key, down);
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) {
            const bool down = event.gaxis.value > 16000;
            if (down && !l2_down && r3_down && Gow3Settings::Get().menu_combo.load() == 0) {
                l2_down = true;
                toggle_menu();
                return true;
            }
            l2_down = down;
        }
        // OWL page: the left stick moves like the D-pad (as in the game's own menus).
        if (owl_page >= 0 && !menu_open && !quick_open &&
            (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)) {
            const bool x = event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX;
            int& held = x ? owl_stick_x : owl_stick_y;
            const int v = event.gaxis.value;
            const int dir = v > 20000 ? 1 : v < -20000 ? -1 : (std::abs(v) < 12000 ? 0 : held);
            if (dir != held) {
                const ImGuiKey neg = x ? ImGuiKey_GamepadDpadLeft : ImGuiKey_GamepadDpadUp;
                const ImGuiKey pos = x ? ImGuiKey_GamepadDpadRight : ImGuiKey_GamepadDpadDown;
                if (held) io.AddKeyEvent(held < 0 ? neg : pos, false);
                if (dir) io.AddKeyEvent(dir < 0 ? neg : pos, true);
                held = dir;
            }
            owl_last_pad = true;
            return true;
        }
        return false;
    }
    case SDL_EVENT_TEXT_INPUT: {
        // Typed characters (Ctrl+click on a slider, a text field): key events alone erase but
        // do not type. SDL sends them while text input is on (UpdateTextInput).
        if (!is_open) {
            return false;
        }
        io.AddInputCharactersUTF8(event.text.text);
        return true;
    }
    case SDL_EVENT_MOUSE_MOTION: {
        if (!is_open) {
            return false;
        }
        owl_last_pad = false;
        const float density = PixelDensity(event.motion.windowID);
        io.AddMousePosEvent(event.motion.x * density, event.motion.y * density);
        return true;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        if (!is_open) {
            return false;
        }
        const int button = event.button.button == SDL_BUTTON_LEFT    ? 0
                           : event.button.button == SDL_BUTTON_RIGHT  ? 1
                           : event.button.button == SDL_BUTTON_MIDDLE ? 2
                                                                      : -1;
        if (button >= 0) {
            io.AddMouseButtonEvent(button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        }
        return true;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        if (!is_open) {
            return false;
        }
        io.AddMouseWheelEvent(event.wheel.x, event.wheel.y);
        return true;
    default:
        return false;
    }
}

// After "Apply and restart", the new options are kept once the game has shown about ten
// seconds of frames after loading (run.py restores the previous ones otherwise).
void ConfirmRestart() {
    static u32 frames = 0;
    auto& s = Gow3Settings::Get();
    if (!s.restart_unconfirmed || loading || ++frames < 600) {
        return;
    }
    s.restart_unconfirmed = false;
    Gow3Settings::Save();
    std::puts("Settings: graphics options confirmed after restart");
}

void SetBackgroundLoading(u32 done, u32 total) {
    background_done = done;
    background_total = total;
}

void SetLoading(bool active, u32 done, u32 total) {
    loading_done = done;
    loading_total = total;
    loading = active;
    if (!active) {
        loading_stage = nullptr;
    }
}

void SetLoadingStage(const char* stage) {
    loading_stage = stage;
}

bool Visible() {
    const auto& s = Gow3Settings::Get();
    return initialized && (loading || background_total || menu_open || quick_open || owl_page >= 0 || text_entry_active ||
                           choice_active || choice_retiring || s.show_fps || NoticeActive() || HintActive() ||
                           toast_active || Gow3Trophy::HasToast());
}

bool CapturesInput() {
    return menu_open || quick_open || owl_page >= 0 || text_entry_active || choice_active;
}

void OpenOwlPage(int page) {
    std::scoped_lock lock{imgui_mutex};
    if (!initialized) {
        return;
    }
    owl_focus = 0;
    owl_scroll = 0.0f;
    owl_stick_x = owl_stick_y = 0;
    owl_opened_ms = OwlNowMs();
    owl_page = page == OwlPageSetup || (page >= 0 && page < OwlSettingsPages) ? page : 0;
    std::printf("OWL menu: OWL page opened (%d: %s)\n", owl_page.load(), OwlPageTitle(owl_page));
    std::fflush(stdout);
}

// GOW3_PAD_FILE presses while the OWL page is open (runtime_pad.c): the same keys a pad gives.
void OwlPadFile(int bits) {
    static int last = 0;
    static s64 seen_open = -1;
    std::scoped_lock lock{imgui_mutex};
    if (!initialized || owl_page < 0) {
        last = 0;
        return;
    }
    // Buttons still held as the page opens belong to the press that opened it (the game's Cross
    // on the OWL tab): only their release reaches the page, as with a pad (it used to change the
    // focused row once per open).
    if (seen_open != owl_opened_ms) {
        seen_open = owl_opened_ms;
        last = bits;
        return;
    }
    static constexpr struct { int bit; ImGuiKey key; } keys[] = {
        {1, ImGuiKey_GamepadDpadUp},      {2, ImGuiKey_GamepadDpadDown}, {4, ImGuiKey_GamepadDpadLeft},
        {8, ImGuiKey_GamepadDpadRight},   {16, ImGuiKey_GamepadFaceDown}, {32, ImGuiKey_GamepadFaceRight},
    };
    if (bits == last) {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    for (const auto& k : keys) {
        if ((bits ^ last) & k.bit) {
            io.AddKeyEvent(k.key, (bits & k.bit) != 0);
        }
    }
    owl_last_pad = true;
    last = bits;
}

bool TakeOwlBackTap() {
    return OwlNowMs() < owl_back_tap_until.load();
}

void OpenQuickMenu() {
    if (initialized && !menu_open) {
        quick_open = true;
    }
}

void SetFovCell(float* cell) {
    fov_cell = cell;
    ApplyFov();
}

void SetLodCell(float* cell) {
    *cell = LodScale();
    lod_cell = cell;
}

void SetMusicSlot(uintptr_t* slot, unsigned offset) {
    (void)offset;
    music_slot = slot;
}

void SetShakeCell(int* cell) {
    *cell = Gow3Settings::Get().camera_shake.load() ? 1 : 0;
    shake_cell = cell;
}

void SetSceneSizeCell(uint32_t* cell) {
    scene_size_cell = cell;
}

void BeginChoice(const std::string& title, const std::vector<std::string>& items,
                 std::vector<Gow3Png::Image> pictures, int focus) {
    std::scoped_lock lock{imgui_mutex};
    RetireChoiceTextures();
    choice_pictures = std::move(pictures);
    choice_pictures.resize(items.size());
    choice_title = title;
    choice_items = items;
    choice_index = focus >= 0 && focus < int(items.size()) ? focus : 0;
    choice_result = -1;
    choice_active = true;
}

int PollChoice() {
    return choice_result;
}

void SetTextEntry(bool active, const std::string& prompt, const std::string& text) {
    std::scoped_lock lock{imgui_mutex};
    text_entry_active = active;
    text_entry_prompt = prompt;
    text_entry_text = text;
}

// HDR10 output (SetHdrPaperWhite): the overlay's vertex colors (SDR) as PQ at the game's paper
// white, so the menu looks as in SDR. Its font is white texels times the vertex color; the
// save list pictures keep their SDR colors (slightly dim).
void ToPq(ImDrawData* data, float paper) {
    if (!data) {
        return;
    }
    static std::unordered_map<u32, u32> cache;
    static float cache_paper = 0.0f;
    if (cache_paper != paper || cache.size() > 4096) {
        cache.clear();
        cache_paper = paper;
    }
    const auto convert = [paper](u32 rgb) -> u32 {
        float lin[3];
        for (int c = 0; c < 3; ++c) {
            // The 2.2 power curve, as the game's picture (post_process.frag).
            lin[c] = std::pow(float((rgb >> (8 * c)) & 0xff) / 255.0f, 2.2f);
        }
        const float r2020 = 0.6274f * lin[0] + 0.3293f * lin[1] + 0.0433f * lin[2];
        const float g2020 = 0.0691f * lin[0] + 0.9195f * lin[1] + 0.0114f * lin[2];
        const float b2020 = 0.0164f * lin[0] + 0.0880f * lin[1] + 0.8956f * lin[2];
        const auto pq = [paper](float x) {
            const float y = std::pow(std::clamp(x * paper / 10000.0f, 0.0f, 1.0f), 0.1593017578125f);
            const float e = std::pow((0.8359375f + 18.8515625f * y) / (1.0f + 18.6875f * y), 78.84375f);
            return u32(std::clamp(e * 255.0f + 0.5f, 0.0f, 255.0f));
        };
        return pq(r2020) | pq(g2020) << 8 | pq(b2020) << 16;
    };
    for (ImDrawList* list : data->CmdLists) {
        for (ImDrawVert& vert : list->VtxBuffer) {
            const u32 col = vert.col;
            const u32 rgb = ((col >> IM_COL32_R_SHIFT) & 0xff) | ((col >> IM_COL32_G_SHIFT) & 0xff) << 8 |
                            ((col >> IM_COL32_B_SHIFT) & 0xff) << 16;
            auto [it, inserted] = cache.try_emplace(rgb, 0u);
            if (inserted) {
                it->second = convert(rgb);
            }
            const u32 out = it->second;
            vert.col = (col & IM_COL32_A_MASK) | (out & 0xff) << IM_COL32_R_SHIFT |
                       ((out >> 8) & 0xff) << IM_COL32_G_SHIFT | ((out >> 16) & 0xff) << IM_COL32_B_SHIFT;
        }
    }
}

void SetSurfaceFormat(vk::Format format) {
    std::scoped_lock lock{imgui_mutex};
    const VkFormat wanted = static_cast<VkFormat>(format);
    if (!initialized || wanted == overlay_format) {
        return;
    }
    overlay_format = wanted;
    ImGui_ImplVulkan_PipelineInfo info{};
    info.PipelineRenderingCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR,
        .colorAttachmentCount = 1,
        .pColorAttachmentFormats = &overlay_format,
    };
    ImGui_ImplVulkan_CreateMainPipeline(&info);
    std::printf("Overlay: pipeline rebuilt for format %d\n", int(wanted));
}

void SetHdrPaperWhite(float nits) {
    hdr_paper_white.store(nits, std::memory_order_relaxed);
}

void Render(vk::CommandBuffer cmdbuf, vk::ImageView view, vk::Extent2D extent) {
    // Present interval for the FPS readout (measured also while nothing is drawn).
    const auto now = std::chrono::steady_clock::now();
    const float ms = std::chrono::duration<float, std::milli>(now - last_present).count();
    last_present = now;
    if (ms > 0.0f && ms < 1000.0f) {
        frame_ms_avg = frame_ms_avg == 0.0f ? ms : frame_ms_avg * 0.95f + ms * 0.05f;
    }
    // Automated tests: GOW3_MENU_TEST="tab,seconds[,trophy]" opens the Insert menu on that tab
    // (0-based, Trophies is the last) once the seconds have passed since the first frame; with a
    // trophy id it also shows that trophy's pop-up first (shown only, nothing is saved).
    static const auto first_frame = now;
    static int menu_test[3] = {-2, 0, -1};
    if (menu_test[0] == -2) {
        menu_test[0] = -1;
        if (const char* env = std::getenv("GOW3_MENU_TEST")) {
            std::sscanf(env, "%d,%d,%d", &menu_test[0], &menu_test[1], &menu_test[2]);
        }
    }
    if (menu_test[0] >= 0 && now - first_frame >= std::chrono::seconds(menu_test[1])) {
        if (menu_test[2] >= 0) {
            Gow3Trophy::Unlocked(menu_test[2], static_cast<int64_t>(std::time(nullptr)), true);
            menu_test[2] = -1;
            menu_test[1] += 6;
        } else {
            SetOpen(true);
            requested_tab = menu_test[0];
            menu_test[0] = -1;
        }
    }
    // Benchmarks: GOW3_FPS_LOG=1 prints the presented frame rate every 5 s to game.log: average
    // FPS, average and 99th-percentile frame time ("FPS log:" lines).
    static const bool fps_log = [] {
        const char* env = std::getenv("GOW3_FPS_LOG");
        return env && env[0] == '1';
    }();
    if (fps_log && ms > 0.0f && ms < 1000.0f) {
        static std::vector<float> times;
        static auto window = now;
        times.push_back(ms);
        if (now - window >= std::chrono::seconds(5)) {
            const float seconds = std::chrono::duration<float>(now - window).count();
            double sum = 0.0;
            for (const float t : times) {
                sum += t;
            }
            std::vector<float> sorted = times;
            const size_t p99 = std::min(sorted.size() - 1, sorted.size() * 99 / 100);
            const size_t p999 = std::min(sorted.size() - 1, sorted.size() * 999 / 1000);
            std::nth_element(sorted.begin(), sorted.begin() + p99, sorted.end());
            const float v99 = sorted[p99];
            // (nth_element leaves everything above p99 unordered but >= it: the max of that part
            // is the 99.9th percentile once the window has about 1000 frames; with fewer it is
            // the worst frame.)
            std::nth_element(sorted.begin() + p99, sorted.begin() + std::max(p99, p999), sorted.end());
            const float v999 = sorted[std::max(p99, p999)];
            std::printf("FPS log: %.1f FPS, frame %.2f ms avg, %.2f ms 99th percentile, %zu frames, "
                        "%.2f ms 99.9th percentile\n",
                        double(times.size()) / seconds, sum / double(times.size()),
                        double(v99), times.size(), double(v999));
            std::fflush(stdout);
            times.clear();
            window = now;
        }
    }
    // Automated tests: GOW3_SCREENSHOT_FILE names a file whose appearance takes an F12
    // screenshot (user\screenshots); it is deleted. Checked twice a second.
    static const char* screenshot_trigger = std::getenv("GOW3_SCREENSHOT_FILE");
    if (screenshot_trigger && *screenshot_trigger) {
        static auto next_check = std::chrono::steady_clock::now();
        if (const auto now = std::chrono::steady_clock::now(); now >= next_check) {
            next_check = now + std::chrono::milliseconds(500);
            if (std::remove(screenshot_trigger) == 0) {
                VideoCore::RequestScreenshot(VideoCore::ScreenshotRequest::GameOnly);
            }
        }
    }
    ConfirmRestart();
    // FOV (menu, launcher or a settings load after the hook was installed).
    static int applied_fov = -1;
    if (fov_cell.load() && Gow3Settings::Get().fov.load() != applied_fov) {
        applied_fov = Gow3Settings::Get().fov.load();
        ApplyFov();
    }
    if (int* cell = shake_cell.load()) {
        *cell = Gow3Settings::Get().camera_shake.load() ? 1 : 0;
    }

    if (float* cell = lod_cell.load()) {
        *cell = LodScale();
    }
    // Quality mode: a reduced size is requested in one store; the game's next frame makes the
    // scene targets again (src/scene_res_hook.h). Native waits for a restart.
    if (uint32_t* cell = scene_size_cell.load()) {
        auto& s = Gow3Settings::Get();
        const auto size = QualitySceneSize(s.upscale_quality.load());
        const auto startup = QualitySceneSize(s.startup_upscale_quality);
        if (ReducedScene(size) || (size.width == startup.width && size.height == startup.height)) {
            const uint64_t packed = uint64_t(uint32_t(size.width)) | uint64_t(uint32_t(size.height)) << 32;
            __atomic_store_n(reinterpret_cast<uint64_t*>(cell), packed, __ATOMIC_RELAXED);
        }
        const uint64_t applied = __atomic_load_n(reinterpret_cast<uint64_t*>(cell + 2), __ATOMIC_RELAXED);
        s.scene_applied_width = int(uint32_t(applied));
        s.scene_applied_height = int(uint32_t(applied >> 32));
    }
    if (!Visible()) {
        return;
    }
    std::scoped_lock lock{imgui_mutex};
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(extent.width), float(extent.height));
    io.DeltaTime = ms > 0.0f && ms < 1000.0f ? ms / 1000.0f : 1.0f / 60.0f;
    // UI scale follows the display height (1080p = 1).
    const float scale = std::max(float(extent.height) / 1080.0f, 0.75f);
    if (std::abs(scale - base_scale) > 0.01f) {
        ImGuiStyle& style = ImGui::GetStyle();
        style.ScaleAllSizes(scale / base_scale);
        style.FontScaleMain = scale;
        base_scale = scale;
    }

    UpdateChoiceTextures();
    UpdateTrophyTextures();
    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    if (loading) {
        LoadingScreen();
    }
    io.MouseDrawCursor = menu_open || quick_open || owl_page >= 0;
    if (menu_open) {
        Menu();
    } else if (quick_open) {
        QuickMenu();
    } else if (owl_page >= 0) {
        OwlPage();
    }
    if (!menu_open && !quick_open && owl_page < 0) {
        QuickHint();
    }
    if (Gow3Settings::Get().show_fps && !menu_open) {
        FpsCounter();
    }
    if (NoticeActive()) {
        Notice();
    }
    TrophyToast();
    if (!loading && !menu_open) {
    }
    if (background_total && !loading && !menu_open) {
        BackgroundLoading();
    }
    if (text_entry_active) {
        TextEntryBox();
    }
    if (choice_active && !menu_open) {
        ChoiceBox();
    }
    ImGui::Render();
    if (const float paper = hdr_paper_white.load(std::memory_order_relaxed); paper > 0.0f) {
        ToPq(ImGui::GetDrawData(), paper);
    }

    const vk::RenderingAttachmentInfo attachment{
        .imageView = view,
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eLoad,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    cmdbuf.beginRendering(vk::RenderingInfo{
        .renderArea = {{0, 0}, extent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &attachment,
    });
    {
        // Font atlas uploads submit to the graphics queue themselves.
        std::scoped_lock submit_lock{Vulkan::Scheduler::submit_mutex};
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmdbuf);
    }
    cmdbuf.endRendering();
}

} // namespace Gow3Overlay
