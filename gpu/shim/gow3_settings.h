// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: user settings changed at run time from the in-game menu (gow3_overlay.h) and kept
// in gow3.ini (GOW3_CONFIG overrides the path). Environment variables override the file at
// start. Readers load the atomics every frame; writers are the menu and Load().

#pragma once

#include "../../src/cheat_hook.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <string>

namespace Gow3Settings {

enum Upscaler : int { UpscalerOff = 0, UpscalerFsr3 = 1, UpscalerFsr4 = 2, UpscalerFsr411 = 3,
                      UpscalerTaa = 4, UpscalerDlss = 5, UpscalerXess = 6, UpscalerCount };
/// FSR 4 v07 or FSR 4.1.1: the same inputs, settings and placement in the frame.
inline bool IsFsr4(int upscaler) {
    return upscaler == UpscalerFsr4 || upscaler == UpscalerFsr411;
}
enum Preset : int { NativeAA = 0, Quality, Balanced, Performance, UltraPerformance, PresetCount };
/// Frame generation (vk_frame_generation.h): frames generated between two of the game's.
enum FrameGen : int { FrameGenOff = 0, FrameGenFsr3 = 1, FrameGenDlss = 2, FrameGenCount };
enum DebugView : int { DebugNone = 0, DebugReactive = 1, DebugMotion = 2, DebugViewCount };
/// How frames are handed to the display (vk_swapchain.cpp).
enum PresentMode : int { PresentAuto = 0, PresentFifo = 1, PresentMailbox = 2, PresentImmediate = 3,
                         PresentModeCount };

/// OWL: the DualSense / DualShock 4 light strip (runtime_pad.c): the game's colours, one colour
/// of the player's, or dark.
enum LightStrip : int { LightStripGame = 0, LightStripCustom = 1, LightStripOff = 2, LightStripCount };
inline constexpr uint32_t LightStripDefaultColor = 0xC81E14; ///< 0xRRGGBB, a Helghast red
/// OWL, DualSense (src/runtime_pad_ds5.c): the adaptive triggers' feel (the same even pull, or one
/// per weapon class) and what the five player lights under the touchpad show.
enum TriggerStyle : int { TriggerStyleEven = 0, TriggerStyleWeapon = 1, TriggerStyleCount };
enum PlayerLights : int { PlayerLightsPlayer = 0, PlayerLightsAmmo = 1, PlayerLightsHealth = 2, PlayerLightsCount };

/// Live output resolutions: the upscaler's output and the UI host targets.
inline constexpr int OutputWidths[] = {1280, 1920, 2560, 3840, 3200};
inline constexpr int OutputHeights[] = {720, 1080, 1440, 2160, 1800};
inline constexpr int OutputCount = 5;
inline constexpr int OutputDefault = 1; ///< 1920x1080, the game's own size

struct Values {
    std::atomic<int> upscaler{UpscalerFsr3};
    std::atomic<int> preset{NativeAA};
    /// OWL: DLSS model hint (NVSDK_NGX_DLSS_Hint_Render_Preset): 0 driver default, 10 J,
    /// 11 K, 12 L, 13 M. Live. Ignored by FSR.
    std::atomic<int> dlss_preset{0};
    std::atomic<bool> sharpen{true};
    std::atomic<float> sharpness{0.3f};
    std::atomic<bool> jitter{true};
    std::atomic<bool> reactive{false};
    std::atomic<bool> object_motion{true};
    std::atomic<float> reactive_scale{1.0f};
    std::atomic<float> reactive_threshold{0.2f};
    std::atomic<float> reactive_max{0.9f};
    std::atomic<int> debug_view{DebugNone};
    std::atomic<bool> show_fps{false};
    /// Performance overlay (gow3_perf_stats.h): items shown, font size and background opacity
    /// in percent, corner (0 top left, 1 top right, 2 bottom left, 3 bottom right), layout
    /// (0 one line, 1 one item per line). menu_tab: the menu's last tab.
    std::atomic<unsigned> overlay_items{7};
    std::atomic<int> overlay_scale{100}, overlay_corner{1}, overlay_opacity{50}, overlay_layout{0};
    std::atomic<int> menu_tab{0};
    std::atomic<bool> cheats[GOW3_CHEAT_COUNT]{};
    std::atomic<uint32_t> cheats_supported{0};
    // Graphics (gow3_graphics.h). Live: applied on the next frame.
    std::atomic<int> display_mode{0};
    std::atomic<bool> vsync{true};
    /// OWL 1.1: PresentAuto follows vsync and frame generation; the others ask for that present
    /// mode, vsync ignored. Live. GOW3_PRESENT_MODE (auto, fifo, mailbox, immediate).
    std::atomic<int> present_mode{PresentAuto};
    /// From the swapchain, for the menu: the mode in use (never PresentAuto once it exists).
    std::atomic<int> present_mode_used{PresentAuto};
    /// OWL 1.1 (gow3_pacing.h). frame_pacer: flips go out at an even rhythm. fast_loading: no
    /// frame limit on loading screens. GOW3_FRAME_PACER, GOW3_FAST_LOADING.
    std::atomic<bool> frame_pacer{true};
    std::atomic<bool> fast_loading{true};
    /// OWL 1.3: a session above 60 FPS runs the game at 60 while one of its menus is open
    /// (game_menu_open, from src/probe.c): faster, the game's tab strip hides or clips the labels
    /// of its tabs. Gameplay, loading screens and a lower limit are left alone. GOW3_CAP_MENU_FPS.
    std::atomic<int> cap_menu_fps{1};
    std::atomic<bool> game_menu_open{false};
    /// NVIDIA Reflex (VK_NV_low_latency2): 0 off, 1 on, 2 on with boost. GOW3_REFLEX.
    std::atomic<int> reflex{0};
    std::atomic<bool> reflex_supported{false};
    /// HDR output of the game's SDR picture (HDR10 / PQ): expanded around a paper white (nits)
    /// with highlights stretched toward the display's peak (nits). GOW3_HDR_OUTPUT,
    /// GOW3_HDR_PAPER_WHITE, GOW3_HDR_PEAK. hdr_available: the display takes HDR10.
    std::atomic<bool> hdr_output{false};
    std::atomic<int> hdr_paper_white{200};
    std::atomic<int> hdr_peak{1000};
    std::atomic<int> hdr_boost{0}; ///< % of the way from paper white to hdr_peak for SDR white
    std::atomic<bool> hdr_available{false};
    std::atomic<int> fps_limit{0};
    std::atomic<bool> async_shaders{true};
    std::atomic<bool> fsr1{false};
    std::atomic<bool> rcas{true};
    /// SMAA 1x on the game's picture when no upscaler runs (GOW3_SMAA). smaa_applied: it ran
    /// last frame (the upscalers antialias on their own).
    std::atomic<bool> smaa{false};
    /// Texture pack: 0 off, N = the Nth folder (by name) under texpack\ next to settings.ini.
    std::atomic<int> texture_pack{0};
    std::atomic<bool> smaa_applied{false};
    std::atomic<int> rcas_strength{75};
    /// Set by the presenter: sharpening ran on the last frame (it needs FSR 1 when the game's
    /// image is smaller than the window).
    std::atomic<bool> rcas_applied{false};
    /// Set by the presenter: the game's image and the window it is shown in, in pixels.
    std::atomic<int> image_width{0}, image_height{0}, window_width{0}, window_height{0};
    std::atomic<int> frames_queued{1};
    /// Controller vibration strength in percent; 0 turns it off (runtime_pad.c). Live.
    std::atomic<int> vibration{100};
    /// gow3 (iss_pc mip_lod_bias): extra texture LOD bias of every draw, -3..3 in steps of 1/8:
    /// negative is sharper at a distance (more shimmer), positive blurrier (a little less GPU).
    std::atomic<float> mip_lod_bias{0.0f};
    /// Killzone controls, live (in-game menu Controls tab and the launcher; runtime_pad.c and
    /// runtime_audio.c read them through gow3gpu_input_settings / gow3gpu_pad_speaker_percent).
    std::atomic<float> mouse_sens{1.0f};      ///< mouse look sensitivity, 0.2..4
    std::atomic<int> mouse_turn_boost{6};     ///< "fast turns": turn speed factor while the mouse moves, 1..12
    std::atomic<bool> mouse_invert{false};
    std::atomic<int> gyro_aim{0};             ///< OWL: gyro aiming, 0 off, 1 while aiming (L2), 2 always
    std::atomic<float> gyro_sens{1.0f};       ///< OWL: gyro aiming sensitivity, 0.2..4
    std::atomic<bool> gyro_invert{false};     ///< OWL: invert the gyro's up/down
    std::atomic<int> lod_distance{100};       ///< LOD distance percent, 50..300 (src/probe.c LOD hook)
    std::atomic<int> fov{100};                ///< horizontal FOV percent, 80..150 (src/probe.c FOV hook)
    std::atomic<int> pad_dead_zone{0};        ///< extra stick dead zone percent, 0..30
    std::atomic<bool> pad_look{true};         ///< OWL: controller look through the direct look path (runtime_pad.c)
    std::atomic<int> pad_look_sens{100};      ///< OWL: controller look sensitivity percent, 20..400
    std::atomic<int> pad_look_curve{16};      ///< OWL: controller look curve in tenths, 10 (linear)..30
    /// OWL aiming (src/aim_hook.h, runtime_pad.c), per device, live. The mouse skips the game's
    /// look input ramp and aim assist by default (1:1 turns, issue #3); the controller keeps both.
    std::atomic<bool> mouse_look_ramp{false};  ///< the game's look input ramp for the mouse
    std::atomic<bool> mouse_aim_assist{false}; ///< the game's aim assist (slowdown, tracking) for the mouse
    std::atomic<int> mouse_ads{100};           ///< mouse sensitivity while aiming down sights, percent 20..300
    std::atomic<int> mouse_sprint_turn{100};   ///< mouse turn speed while sprinting, percent 100..500
    std::atomic<bool> pad_look_ramp{true};
    std::atomic<bool> pad_aim_assist{true};
    std::atomic<int> pad_ads{100};
    std::atomic<int> pad_sprint_turn{100};
    std::atomic<int> pad_speaker{100};        ///< controller speaker sounds percent
    std::atomic<int> music_volume{100};       ///< music percent; 100: the game's own setting (issue #4)
    std::atomic<int> sound_output{0};         ///< OWL: 0 auto, 1 stereo, 2 7.1 surround (runtime_audio.c)
    std::atomic<int> adaptive_triggers{0};    ///< OWL, DualSense: 0 off, 1 light, 2 medium, 3 strong
    std::atomic<int> adaptive_trigger_style{TriggerStyleEven}; ///< OWL, DualSense: even or per weapon
    std::atomic<int> player_lights{PlayerLightsPlayer};        ///< OWL, DualSense: player number, ammo, health
    std::atomic<int> light_strip{LightStripGame};
    std::atomic<uint32_t> light_strip_color{LightStripDefaultColor}; ///< 0xRRGGBB
    /// OWL: counts changes of the button bindings (ButtonSpec), 0 before Load: runtime_pad.c
    /// rebuilds its maps when it changes.
    std::atomic<unsigned> bindings_generation{0};
    std::atomic<int> prompt_style{0};         ///< button prompts: 0 auto, 1 keyboard/mouse, 2 PS4, 3 Xbox, 4 DualSense, 5 Nintendo
    std::atomic<bool> quick_menu{true};       ///< hold Select/Back/Share: quick menu (Resume / Exit)
    std::atomic<bool> quick_menu_hint{true};  ///< startup reminder of that shortcut
    std::atomic<bool> trophy_popups{true};    ///< the pop-up when a trophy is earned (gow3_trophy.h)
    std::atomic<int> menu_combo{0};           ///< controller shortcut of the menu: 0 R3+L2, 1 L3+R3, 2 Back+Start, 3 none
    /// OWL (src/runtime_owl_menu.c): an OWL tab in the game's own Options menus that opens the
    /// OWL pages (gow3_overlay.cpp OwlPage). 0 off, 1 on (default; the launcher's toggle). Read when the game
    /// first opens a menu file, so a change applies on the next launch. GOW3_OWL_MENU.
    std::atomic<int> owl_menu{1};
    /// OWL (src/thirdperson_hook.h): over-the-shoulder camera, no wall collision. Experimental:
    /// 0 off (default, nothing is installed), 1 on (the launcher's toggle). Read once at start.
    /// GOW3_THIRD_PERSON.
    std::atomic<int> third_person{0};
    /// Set when the in-game menu changed the upscaler or frame generation: the launcher adopts
    /// gow3.ini's upscaler/frame_gen into its own settings next time and clears it.
    std::atomic<bool> upscaling_from_menu{false};
    /// Killzone post-processing (src/postfx_hook.h): the game's own off path of each pass, set
    /// in the image before it starts (startup_* are what this run applied). Camera shake is live.
    std::atomic<bool> motion_blur{true}, depth_of_field{true}, bloom{true}, film_grain{true};
    bool startup_motion_blur = true, startup_depth_of_field = true, startup_bloom = true,
         startup_film_grain = true;
    std::atomic<bool> camera_shake{true};
    /// Upscaler quality mode (UpscaleQualityKeys): the 3D scene size under FSR / DLSS. Live between
    /// the reduced modes once the game started in one (src/scene_res_hook.h); Native and the
    /// first change from Native take a restart (the launcher sets GOW3_RENDER_RES).
    std::atomic<int> upscale_quality{0};
    int startup_upscale_quality = 0;
    /// The scene size the game's targets were last made with (the hook's applied size), 0 without
    /// the live hook: the upscaler follows a new render size only when it is this one.
    std::atomic<int> scene_applied_width{0}, scene_applied_height{0};
    int startup_frame_gen = 0;
    // Startup: run.py turns them into environment variables; "Apply and restart".
    std::atomic<int> render_resolution{0};
    std::atomic<bool> deferred_readback{true};
    std::atomic<bool> stale_readback{true};
    /// Gow3Graphics::Anisotropies; the samplers read startup_anisotropy.
    std::atomic<int> anisotropy{0};
    int startup_anisotropy = 0;
    /// Set before an "Apply and restart"; cleared once the new launch shows the game. run.py
    /// restores the previous startup options when a launch never cleared it.
    std::atomic<bool> restart_unconfirmed{false};
    int startup_render_resolution = 0;
    bool startup_deferred_readback = true, startup_stale_readback = true;
    // FSR 4 checks (menu): the provider's auto exposure, the jitter sign it is given.
    std::atomic<bool> fsr4_auto_exposure{true};
    std::atomic<bool> fsr4_invert_jitter{false};
    std::atomic<int> active_render_width{1920}, active_render_height{1080};
    std::atomic<int> output_res{OutputDefault}; ///< index into OutputWidths
    /// Live resolution and preset changes (run.sh): 0 off by default (startup patch, fastest
    /// on the Steam Deck and older GPUs), -1 auto (strong discrete GPUs), 1 on. On restart.
    std::atomic<int> live_resolution{0};
    /// Why FSR 4 cannot run (assets, device features), or null. Set by the renderer.
    std::atomic<const char*> fsr4_problem{nullptr};
    std::atomic<bool> fsr4_supported{false}, fsr411_supported{false};
    /// DLSS (gow3_dlss.dll, NVIDIA RTX) is ready, or why not (null before the device exists).
    std::atomic<bool> dlss_supported{false};
    std::atomic<const char*> dlss_problem{nullptr};
    /// OWL: XeSS (Intel libxess.dll from GOW3_XESS_DIR, vk_xess.h) is ready, or why not.
    std::atomic<bool> xess_supported{false};
    std::atomic<const char*> xess_problem{nullptr};
    /// Frame generation (GOW3_FRAME_GEN off|fsr3|dlss): frames per game frame in all (2 with
    /// FSR 3.1, up to 4 with DLSS on RTX 50). dlssg_max_multiplier: 1 without DLSS Frame Generation.
    std::atomic<int> frame_gen{FrameGenOff};
    std::atomic<int> frame_gen_multiplier{2};
    std::atomic<int> dlssg_max_multiplier{1};
    /// false while frame generation is on but has made no frame for a while (no memory for the
    /// generated images, the game's own HDR picture): the FPS limit then counts game frames
    /// (gow3_frame_gen_live.h). Set by the presenter.
    std::atomic<bool> frame_gen_live{true};
    std::atomic<const char*> frame_gen_problem{nullptr};

    /// Startup settings for the explicit GOW3_RENDER_RES compatibility patch only.
    int startup_preset = NativeAA;
    int startup_upscaler = UpscalerFsr3;
    bool startup_object_motion = true;
    int startup_output_res = OutputDefault;
    int startup_live_resolution = 0;
};

Values& Get();

/// OWL: the keyboard's (pad false) or controller's bindings that differ from the defaults, as
/// GOW3_KEY_MAP / GOW3_PAD_MAP (gow3_bindings.h); key_map / pad_map in gow3.ini, shared with the
/// launcher.
std::string ButtonSpec(bool pad);
void SetButtonSpec(bool pad, const std::string& spec);

/// gow3.ini / launcher names of the upscaler quality modes (launcher UPSCALE_QUALITIES).
/// "full": the scene at the output size (FSR / DLSS only anti-alias it, like DLAA; above 1080p the
/// loader grows the game's video memory for it, run.py scene_memory_patch).
inline constexpr const char* UpscaleQualityKeys[] = {"native", "quality", "balanced", "performance", "ultra", "full"};
inline constexpr int UpscaleQualityCount = 6;
inline constexpr int UpscaleQualityFull = 5;
/// The scene size of a quality mode at an output size, as the launcher's UPSCALE_RENDER (outputs
/// without a row, and Native, give 1920x1080).
struct SceneSize { int width, height; };
inline SceneSize UpscaleSceneSize(int quality, int output_width, int output_height) {
    if (quality == UpscaleQualityFull && output_width >= 1920 && output_height >= 1080) {
        return {output_width, output_height};
    }
    struct Row { int width, height; SceneSize sizes[4]; };
    static constexpr Row rows[] = {
        {1920, 1080, {{1280, 720}, {1120, 630}, {960, 540}, {640, 360}}},
        {2560, 1440, {{1708, 960}, {1488, 836}, {1280, 720}, {852, 480}}},
        {3200, 1800, {{1920, 1080}, {1856, 1044}, {1600, 900}, {1066, 600}}},
        {3840, 2160, {{1920, 1080}, {1920, 1080}, {1920, 1080}, {1280, 720}}},
    };
    for (const Row& row : rows) {
        if (quality > 0 && quality < UpscaleQualityCount && row.width == output_width && row.height == output_height) {
            return row.sizes[quality - 1];
        }
    }
    // Ultrawide outputs (wider than 16:9; launcher ultrawide_scene): the scene keeps the output's
    // shape at 1080 lines at most (taller scenes brought lighting artefacts), the modes at the 1080p
    // heights; the width a multiple of 8.
    if (output_height > 0 && output_width * 9 > output_height * 16 * 101 / 100) {
        static constexpr int heights[UpscaleQualityCount] = {1080, 720, 630, 540, 360, 1080};
        const int base = output_height < 1080 ? output_height : 1080;
        const int h = heights[quality > 0 && quality < UpscaleQualityCount ? quality : 0] * base / 1080;
        const int w = int(double(h) * output_width / output_height / 8.0 + 0.5) * 8;
        return {w, h};
    }
    return {1920, 1080};
}

/// Reads the file, then the environment overrides. Called once at start.
void Load();
/// Checks the loaded choice before the first frame; unsupported FSR 4 uses FSR 3.1.
void ConfigureUpscalerSupport(bool fsr4, bool fsr411);
/// After device creation: DLSS availability; a DLSS setting falls back to FSR 3.1 without it.
void ConfigureDlssSupport(bool available, const char* problem);
/// OWL: the same for XeSS; a XeSS setting falls back to FSR 3.1 without it.
void ConfigureXessSupport(bool available, const char* problem);
/// Startup-patched scene dimensions cannot change until run.sh prepares a new image.
bool FixedRenderSession();
int RenderPreset();
bool ResolutionNeedsRestart();
/// A startup graphics option differs from the one this launch started with.
bool GraphicsNeedRestart();
/// Killzone post-processing switches changed since start (they apply on restart).
bool EffectsNeedRestart();
/// Writes the file (menu changes).
void Save();

/// OWL page in the game's Options (gow3_overlay.cpp): every settings.ini key as text, the way the
/// file holds it (the launcher's own keys included). The game's keys go through the file's parser
/// (applied at once where the game reads them live); a key the game does not know is kept and
/// written by the next Save, for the launcher to read on the next start ("Apply and restart").
std::map<std::string, std::string> Texts();
/// The value of every key when this launch started (Load).
const std::map<std::string, std::string>& StartupTexts();
/// Returns whether the game itself knows the key.
bool SetText(const std::string& key, const std::string& value);

const char* UpscalerName(int upscaler);
const char* FrameGenName(int frame_gen);
/// The setting's value in gow3.ini: auto, fifo, mailbox, immediate.
const char* PresentModeName(int mode);

} // namespace Gow3Settings
