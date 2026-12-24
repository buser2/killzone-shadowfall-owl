// SPDX-License-Identifier: GPL-2.0-or-later
#include "gow3_settings.h"
#include "gow3_graphics.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <map>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace Gow3Settings {

namespace {

const char* Path() {
    const char* env = std::getenv("GOW3_CONFIG");
    return env && env[0] ? env : "gow3.ini";
}

float Clamp(float v, float lo, float hi) {
    return std::clamp(v, lo, hi);
}

// Button bindings (ButtonSpec): strings, so not in Values. known: the file, the environment or
// the menu gave a value, so Save writes it (else the launcher keeps its own).
struct Bindings {
    std::mutex mutex;
    std::string spec[2];
    bool known[2] = {false, false};
};
Bindings& ButtonBindings() {
    static Bindings bindings;
    return bindings;
}

void StoreSpec(int pad, const std::string& spec) {
    auto& b = ButtonBindings();
    std::scoped_lock lock{b.mutex};
    b.spec[pad] = spec;
    b.known[pad] = true;
}

constexpr const char* LightStripNames[LightStripCount] = {"game", "custom", "off"};
constexpr const char* TriggerStyleNames[TriggerStyleCount] = {"even", "weapon"};
constexpr const char* PlayerLightsNames[PlayerLightsCount] = {"player", "ammo", "health"};

void Set(Values& v, const std::string& key, const std::string& value) {
    const float f = float(std::atof(value.c_str()));
    const int i = std::atoi(value.c_str());
    static const char* const overlay_keys[] = {"overlay_fps", "overlay_frametime", "overlay_upscaler",
                                               "overlay_gpu", "overlay_cpu", "overlay_ram", "overlay_vram"};
    for (unsigned item = 0; item < 7; ++item) {
        if (key == overlay_keys[item]) {
            const unsigned bit = 1u << item;
            v.overlay_items = i ? (v.overlay_items | bit) : (v.overlay_items & ~bit);
            return;
        }
    }
    if (key == "overlay_scale") {
        v.overlay_scale = std::clamp(i, 50, 300);
        return;
    }
    if (key == "overlay_corner") {
        v.overlay_corner = i >= 0 && i <= 3 ? i : 1;
        return;
    }
    if (key == "overlay_opacity") {
        v.overlay_opacity = std::clamp(i, 0, 100);
        return;
    }
    if (key == "overlay_layout") {
        v.overlay_layout = i == 1 ? 1 : 0;
        return;
    }
    if (key == "menu_tab") {
        v.menu_tab = i >= 0 && i <= 7 ? i : 0;
        return;
    }
    // The free camera (GOW3_CHEAT_FREE_CAMERA) always starts off: it has no key.
    const char* cheat_keys[] = {"cheat_god", "cheat_ammo", "cheat_no_reload", "cheat_sprint", "cheat_echo",
                                "cheat_chapters"};
    static_assert(sizeof(cheat_keys) / sizeof(cheat_keys[0]) == GOW3_CHEAT_FREE_CAMERA);
    for (unsigned cheat = 0; cheat < GOW3_CHEAT_FREE_CAMERA; ++cheat) {
        if (key == cheat_keys[cheat]) {
            v.cheats[cheat] = i != 0;
            return;
        }
    }
    if (key == "upscaler") {
        for (int u = 0; u < UpscalerCount; ++u) {
            if (value == UpscalerName(u)) {
                v.upscaler = u;
            }
        }
    } else if (key == "frame_gen") {
        for (int g = 0; g < FrameGenCount; ++g) {
            if (value == FrameGenName(g)) {
                v.frame_gen = g;
            }
        }
    } else if (key == "frame_gen_multiplier") {
        v.frame_gen_multiplier = std::clamp(i, 2, 4);
    } else if (key == "preset") {
        v.preset = std::clamp(i, 0, PresetCount - 1);
    } else if (key == "sharpen") {
        v.sharpen = i != 0;
    } else if (key == "sharpness") {
        v.sharpness = Clamp(f, 0.0f, 2.0f);
    } else if (key == "jitter") {
        v.jitter = i != 0;
    } else if (key == "reactive") {
        v.reactive = i != 0;
    } else if (key == "object_motion") {
        v.object_motion = i != 0;
    } else if (key == "reactive_scale") {
        v.reactive_scale = Clamp(f, 0.0f, 16.0f);
    } else if (key == "reactive_threshold") {
        v.reactive_threshold = Clamp(f, 0.0f, 1.0f);
    } else if (key == "reactive_max") {
        v.reactive_max = Clamp(f, 0.0f, 1.0f);
    } else if (key == "debug_view") {
        v.debug_view = std::clamp(i, 0, DebugViewCount - 1);
    } else if (key == "show_fps") {
        v.show_fps = i != 0;
    } else if (key == "display_mode") {
        v.display_mode = Gow3Graphics::ParseDisplayMode(value);
    } else if (key == "vsync") {
        v.vsync = i != 0;
    } else if (key == "present_mode") {
        v.present_mode = PresentAuto; // an unknown value too
        for (int m = 0; m < PresentModeCount; ++m) {
            if (value == PresentModeName(m)) {
                v.present_mode = m;
            }
        }
    } else if (key == "frame_pacer") {
        v.frame_pacer = value != "off" && value != "0";
    } else if (key == "fast_loading") {
        v.fast_loading = value != "off" && value != "0";
    } else if (key == "cap_menu_fps") {
        v.cap_menu_fps = value != "off" && value != "0" ? 1 : 0;
    } else if (key == "reflex") {
        v.reflex = std::clamp(i, 0, 2);
    } else if (key == "hdr_output") {
        v.hdr_output = i != 0;
    } else if (key == "hdr_paper_white") {
        v.hdr_paper_white = std::clamp(i, 80, 500);
    } else if (key == "hdr_peak") {
        v.hdr_peak = std::clamp(i, 400, 4000);
    } else if (key == "hdr_boost") {
        v.hdr_boost = std::clamp(i, 0, 100);
    } else if (key == "fps_limit") {
        v.fps_limit = Gow3Graphics::ParseFpsLimit(i);
    } else if (key == "async_shaders") {
        v.async_shaders = i != 0;
    } else if (key == "fsr1") {
        // gow3 (Killzone): FSR 1 is back in the launcher and the in-game menu (Image tab).
        v.fsr1 = i != 0;
    } else if (key == "rcas") {
        v.rcas = i != 0;
    } else if (key == "smaa") {
        v.smaa = i != 0;
    } else if (key == "texture_pack") {
        v.texture_pack = std::clamp(i, 0, 99);
    } else if (key == "rcas_strength") {
        v.rcas_strength = Gow3Graphics::ParseRcasStrength(value.empty() ? -1 : i);
    } else if (key == "frames_queued") {
        v.frames_queued = Gow3Graphics::ParseFramesQueued(value.empty() ? -1 : i);
    } else if (key == "render_resolution") {
        v.render_resolution = Gow3Graphics::ParseResolution(value);
    } else if (key == "deferred_readback") {
        v.deferred_readback = i != 0;
    } else if (key == "stale_readback") {
        v.stale_readback = i != 0;
    } else if (key == "anisotropy") {
        v.anisotropy = Gow3Graphics::ParseAnisotropy(i);
    } else if (key == "dlss_preset") {
        // OWL: only the presets the current DLSS SDK still offers; anything else is default.
        v.dlss_preset = i >= 10 && i <= 13 ? i : 0;
    } else if (key == "vibration") {
        v.vibration = value.empty() ? 100 : std::clamp(i, 0, 100);
    } else if (key == "mip_lod_bias") {
        v.mip_lod_bias = std::isfinite(f) ? Clamp(f, -3.0f, 3.0f) : 0.0f;
    } else if (key == "mouse_sens") {
        v.mouse_sens = std::isfinite(f) && f > 0.0f ? Clamp(f, 0.2f, 10.0f) : 1.0f;
    } else if (key == "mouse_turn_boost") {
        v.mouse_turn_boost = value.empty() ? 6 : std::clamp(i, 1, 12);
    } else if (key == "mouse_invert") {
        v.mouse_invert = i != 0;
    } else if (key == "gyro_aim") {
        v.gyro_aim = std::clamp(i, 0, 2);
    } else if (key == "gyro_sens") {
        v.gyro_sens = std::isfinite(f) && f > 0.0f ? Clamp(f, 0.2f, 4.0f) : 1.0f;
    } else if (key == "gyro_invert") {
        v.gyro_invert = i != 0;
    } else if (key == "lod_distance") {
        v.lod_distance = value.empty() ? 100 : std::clamp((i + 5) / 10 * 10, 50, 300);
    } else if (key == "fov") {
        v.fov = value.empty() ? 100 : std::clamp((i + 2) / 5 * 5, 80, 200);
    } else if (key == "pad_dead_zone") {
        v.pad_dead_zone = std::clamp(i, 0, 30);
    } else if (key == "pad_look") {
        v.pad_look = value.empty() || i != 0;
    } else if (key == "pad_look_sens") {
        v.pad_look_sens = value.empty() ? 100 : std::clamp(i, 20, 400);
    } else if (key == "pad_look_curve") {
        v.pad_look_curve = value.empty() ? 16 : std::clamp(i, 10, 30);
    } else if (key == "mouse_look_ramp") {
        v.mouse_look_ramp = !value.empty() && i != 0;
    } else if (key == "mouse_aim_assist") {
        v.mouse_aim_assist = !value.empty() && i != 0;
    } else if (key == "mouse_ads") {
        v.mouse_ads = value.empty() ? 100 : std::clamp(i, 20, 300);
    } else if (key == "mouse_sprint_turn") {
        v.mouse_sprint_turn = value.empty() ? 100 : std::clamp(i, 100, 500);
    } else if (key == "pad_look_ramp") {
        v.pad_look_ramp = value.empty() || i != 0;
    } else if (key == "pad_aim_assist") {
        v.pad_aim_assist = value.empty() || i != 0;
    } else if (key == "pad_ads") {
        v.pad_ads = value.empty() ? 100 : std::clamp(i, 20, 300);
    } else if (key == "pad_sprint_turn") {
        v.pad_sprint_turn = value.empty() ? 100 : std::clamp(i, 100, 500);
    } else if (key == "pad_speaker") {
        v.pad_speaker = value.empty() ? 100 : std::clamp(i, 0, 100);
    } else if (key == "music_volume") {
        v.music_volume = value.empty() ? 100 : std::clamp(i, 0, 100);
    } else if (key == "sound_output") {
        v.sound_output = value == "stereo" ? 1 : value == "7.1" ? 2 : 0;
    } else if (key == "adaptive_triggers") {
        v.adaptive_triggers = std::clamp(i, 0, 3);
    } else if (key == "adaptive_trigger_style") {
        v.adaptive_trigger_style = value == TriggerStyleNames[TriggerStyleWeapon] ? TriggerStyleWeapon : TriggerStyleEven;
    } else if (key == "player_lights") {
        v.player_lights = PlayerLightsPlayer;
        for (int m = 0; m < PlayerLightsCount; ++m) {
            if (value == PlayerLightsNames[m]) v.player_lights = m;
        }
    } else if (key == "key_map") {
        StoreSpec(0, value);
    } else if (key == "pad_map") {
        StoreSpec(1, value);
    } else if (key == "light_strip") {
        v.light_strip = LightStripGame;
        for (int m = 0; m < LightStripCount; ++m) {
            if (value == LightStripNames[m]) v.light_strip = m;
        }
    } else if (key == "light_strip_color") {
        unsigned r = 0, g = 0, b = 0;
        v.light_strip_color = std::sscanf(value.c_str(), "%u,%u,%u", &r, &g, &b) == 3
                                  ? std::min(r, 255u) << 16 | std::min(g, 255u) << 8 | std::min(b, 255u)
                                  : LightStripDefaultColor;
    } else if (key == "prompt_style") {
        v.prompt_style = std::clamp(i, 0, 5);  // 4 DualSense, 5 Nintendo (src/pad_family.h)
    } else if (key == "quick_menu") {
        v.quick_menu = i != 0;
    } else if (key == "quick_menu_hint") {
        v.quick_menu_hint = i != 0;
    } else if (key == "trophy_popups") {
        v.trophy_popups = i != 0;
    } else if (key == "menu_combo") {
        v.menu_combo = std::clamp(i, 0, 3);
    } else if (key == "owl_menu") {
        v.owl_menu = i ? 1 : 0;
    } else if (key == "third_person") {
        v.third_person = i ? 1 : 0;
    } else if (key == "motion_blur") {
        v.motion_blur = value.empty() || i != 0;
    } else if (key == "depth_of_field") {
        v.depth_of_field = value.empty() || i != 0;
    } else if (key == "bloom") {
        v.bloom = value.empty() || i != 0;
    } else if (key == "film_grain") {
        v.film_grain = value.empty() || i != 0;
    } else if (key == "camera_shake") {
        v.camera_shake = value.empty() || i != 0;
    } else if (key == "upscale_quality") {
        for (int q = 0; q < UpscaleQualityCount; ++q) {
            if (value == UpscaleQualityKeys[q]) v.upscale_quality = q;
        }
    } else if (key == "upscaling_from_menu") {
        v.upscaling_from_menu = i != 0;
    } else if (key == "restart_unconfirmed") {
        v.restart_unconfirmed = i != 0;
    } else if (key == "fsr4_auto_exposure") {
        v.fsr4_auto_exposure = i != 0;
    } else if (key == "fsr4_invert_jitter") {
        v.fsr4_invert_jitter = i != 0;
    } else if (key == "live_resolution") {
        v.live_resolution = value == "auto" ? -1 : std::clamp(i, 0, 1);
    } else if (key == "output_res") {
        for (int r = 0; r < OutputCount; ++r) {
            if (value == std::to_string(OutputWidths[r]) + "x" + std::to_string(OutputHeights[r])) {
                v.output_res = r;
            }
        }
    }
}

} // namespace

Values& Get() {
    static Values values;
    return values;
}

std::string ButtonSpec(bool pad) {
    auto& b = ButtonBindings();
    std::scoped_lock lock{b.mutex};
    return b.spec[pad ? 1 : 0];
}

void SetButtonSpec(bool pad, const std::string& spec) {
    StoreSpec(pad ? 1 : 0, spec);
    ++Get().bindings_generation;
}

void SnapshotStartupTexts();

void Load() {
    auto& v = Get();
    if (FILE* file = std::fopen(Path(), "r")) {
        char line[4096]; // key_map with every button moved is well over 256
        while (std::fgets(line, sizeof(line), file)) {
            std::string text{line};
            text.erase(text.find_last_not_of(" \t\r\n") + 1);
            const auto eq = text.find('=');
            if (text.empty() || text[0] == '#' || eq == std::string::npos) {
                continue;
            }
            Set(v, text.substr(0, eq), text.substr(eq + 1));
        }
        std::fclose(file);
        std::printf("Settings: %s\n", Path());
    }
    // Environment overrides (scripts, A/B tests).
    if (const char* env = std::getenv("GOW3_UPSCALER")) {
        v.upscaler = UpscalerOff;
        for (int u = 0; u < UpscalerCount; ++u) {
            if (std::strcmp(env, UpscalerName(u)) == 0) v.upscaler = u;
        }
    }
    const std::pair<const char*, const char*> env_keys[] = {
        {"GOW3_FSR_SHARPNESS", "sharpness"},        {"GOW3_JITTER", "jitter"},
        {"GOW3_FRAME_GEN", "frame_gen"},            {"GOW3_FRAME_GEN_MULTIPLIER", "frame_gen_multiplier"},
        {"GOW3_FRAME_PACER", "frame_pacer"},        {"GOW3_FAST_LOADING", "fast_loading"},
        {"GOW3_CAP_MENU_FPS", "cap_menu_fps"},
        {"GOW3_PRESENT_MODE", "present_mode"},
        {"GOW3_REFLEX", "reflex"},                  {"GOW3_HDR_OUTPUT", "hdr_output"},
        {"GOW3_HDR_PAPER_WHITE", "hdr_paper_white"}, {"GOW3_HDR_PEAK", "hdr_peak"},
        {"GOW3_HDR_BOOST", "hdr_boost"},
        {"GOW3_REACTIVE", "reactive"},              {"GOW3_REACTIVE_SCALE", "reactive_scale"},
        {"GOW3_REACTIVE_THRESHOLD", "reactive_threshold"}, {"GOW3_REACTIVE_MAX", "reactive_max"},
        {"GOW3_UPSCALE_PRESET", "preset"},            {"GOW3_OBJECT_MOTION", "object_motion"},
        {"GOW3_ASYNC_SHADERS", "async_shaders"},      {"GOW3_DEFERRED_READBACK", "deferred_readback"},
        {"GOW3_STALE_READBACK", "stale_readback"},     {"GOW3_FSR1", "fsr1"},
        {"GOW3_RCAS", "rcas"},                        {"GOW3_SMAA", "smaa"}, {"GOW3_TEXTURE_PACK", "texture_pack"},
        {"GOW3_FRAMES_AHEAD", "frames_queued"},
        {"GOW3_ANISOTROPY", "anisotropy"},            {"GOW3_VIBRATION", "vibration"},
        {"GOW3_MIP_LOD_BIAS", "mip_lod_bias"},        {"GOW3_OUTPUT_RES", "output_res"},
        // Killzone controls (tests; the launcher keeps them in this file).
        {"GOW3_MOUSE_SENS", "mouse_sens"},            {"GOW3_MOUSE_DIRECT_SPEED", "mouse_turn_boost"},
        {"GOW3_PAD_LOOK", "pad_look"},              {"GOW3_PAD_LOOK_SENS", "pad_look_sens"},
        {"GOW3_PAD_LOOK_CURVE", "pad_look_curve"},
        {"GOW3_MOUSE_LOOK_RAMP", "mouse_look_ramp"},  {"GOW3_MOUSE_AIM_ASSIST", "mouse_aim_assist"},
        {"GOW3_MOUSE_ADS", "mouse_ads"},              {"GOW3_MOUSE_SPRINT_TURN", "mouse_sprint_turn"},
        {"GOW3_PAD_LOOK_RAMP", "pad_look_ramp"},      {"GOW3_PAD_AIM_ASSIST", "pad_aim_assist"},
        {"GOW3_PAD_ADS", "pad_ads"},                  {"GOW3_PAD_SPRINT_TURN", "pad_sprint_turn"},
        {"GOW3_MOUSE_INVERT_Y", "mouse_invert"},      {"GOW3_FOV", "fov"}, {"GOW3_LOD_DISTANCE", "lod_distance"},
        {"GOW3_PAD_SPEAKER_VOLUME", "pad_speaker"},   {"GOW3_QUICK_MENU", "quick_menu"},
        {"GOW3_MUSIC_VOLUME", "music_volume"},      {"GOW3_SOUND_OUTPUT", "sound_output"},
        {"GOW3_PROMPT_STYLE", "prompt_style"},        {"GOW3_DLSS_PRESET", "dlss_preset"},
        {"GOW3_ADAPTIVE_TRIGGERS", "adaptive_triggers"},
        {"GOW3_ADAPTIVE_TRIGGER_STYLE", "adaptive_trigger_style"}, {"GOW3_PLAYER_LIGHTS", "player_lights"},
        {"GOW3_KEY_MAP", "key_map"},                  {"GOW3_PAD_MAP", "pad_map"},
        {"GOW3_LIGHT_STRIP", "light_strip"},        {"GOW3_LIGHT_STRIP_COLOR", "light_strip_color"},
        {"GOW3_GYRO_AIM", "gyro_aim"},              {"GOW3_GYRO_SENS", "gyro_sens"},
        {"GOW3_GYRO_INVERT", "gyro_invert"},
        {"GOW3_QUICK_MENU_HINT", "quick_menu_hint"},  {"GOW3_MENU_COMBO", "menu_combo"},
        {"GOW3_OWL_MENU", "owl_menu"},                {"GOW3_THIRD_PERSON", "third_person"},
        {"GOW3_MOTION_BLUR", "motion_blur"},          {"GOW3_DEPTH_OF_FIELD", "depth_of_field"},
        {"GOW3_BLOOM", "bloom"},                      {"GOW3_FILM_GRAIN", "film_grain"},
        {"GOW3_CAMERA_SHAKE", "camera_shake"},        {"GOW3_UPSCALE_QUALITY", "upscale_quality"},
    };
    for (const auto& [env, key] : env_keys) {
        if (const char* value = std::getenv(env); value && value[0]) {
            Set(v, key, value);
        }
    }
    v.startup_preset = v.preset;
    v.startup_upscaler = v.upscaler;
    v.startup_frame_gen = v.frame_gen;
    v.startup_object_motion = v.object_motion;
    v.startup_output_res = v.output_res;
    v.startup_live_resolution = v.live_resolution;
    v.startup_render_resolution = v.render_resolution;
    v.startup_deferred_readback = v.deferred_readback;
    v.startup_stale_readback = v.stale_readback;
    v.startup_anisotropy = v.anisotropy;
    v.startup_motion_blur = v.motion_blur;
    v.startup_depth_of_field = v.depth_of_field;
    v.startup_bloom = v.bloom;
    v.startup_film_grain = v.film_grain;
    v.startup_upscale_quality = v.upscale_quality;
    ++v.bindings_generation;
    SnapshotStartupTexts();
}

bool EffectsNeedRestart() {
    const auto& v = Get();
    return v.motion_blur != v.startup_motion_blur || v.depth_of_field != v.startup_depth_of_field ||
           v.bloom != v.startup_bloom || v.film_grain != v.startup_film_grain;
}

bool GraphicsNeedRestart() {
    const auto& v = Get();
    return EffectsNeedRestart() || v.render_resolution != v.startup_render_resolution ||
           v.deferred_readback != v.startup_deferred_readback ||
           v.stale_readback != v.startup_stale_readback ||
           v.anisotropy != v.startup_anisotropy;
}

void ConfigureUpscalerSupport(bool fsr4, bool fsr411) {
    auto& v = Get();
    v.fsr4_supported = fsr4;
    v.fsr411_supported = fsr4 && fsr411;
    const int requested = v.upscaler;
    if ((requested == UpscalerFsr4 && !v.fsr4_supported) ||
        (requested == UpscalerFsr411 && !v.fsr411_supported)) {
        v.fsr4_problem = "GPU does not support the selected FSR 4 shaders; using FSR 3.1";
        std::printf("Upscaler: %s unsupported on this GPU; falling back to FSR 3.1 before the first frame\n",
                    UpscalerName(requested));
        v.upscaler = UpscalerFsr3;
    }
}

void ConfigureDlssSupport(bool available, const char* problem) {
    auto& v = Get();
    v.dlss_supported = available;
    static std::string kept;
    kept = problem ? problem : "";
    v.dlss_problem = available || kept.empty() ? nullptr : kept.c_str();
    if (v.upscaler == UpscalerDlss && !available) {
        std::printf("Upscaler: DLSS unavailable (%s); falling back to FSR 3.1\n",
                    kept.empty() ? "gow3_dlss.dll or nvngx_dlss.dll missing" : kept.c_str());
        v.upscaler = UpscalerFsr3;
    }
}

void ConfigureXessSupport(bool available, const char* problem) {
    auto& v = Get();
    v.xess_supported = available;
    static std::string kept;
    kept = problem ? problem : "";
    v.xess_problem = available || kept.empty() ? nullptr : kept.c_str();
    if (v.upscaler == UpscalerXess && !available) {
        std::printf("Upscaler: XeSS unavailable (%s); falling back to FSR 3.1\n",
                    kept.empty() ? "libxess.dll not found" : kept.c_str());
        v.upscaler = UpscalerFsr3;
    }
}

bool FixedRenderSession() {
    const char* size = std::getenv("GOW3_RENDER_RES");
    return size && size[0];
}

int RenderPreset() {
    const auto& v = Get();
    return FixedRenderSession() ? v.startup_preset :
        v.upscaler == UpscalerTaa ? NativeAA : v.preset.load();
}

bool ResolutionNeedsRestart() {
    const auto& v = Get();
    // TAA needs the live path (native guest targets): run.sh selects it on restart.
    return FixedRenderSession() &&
        (v.preset != v.startup_preset || v.output_res != v.startup_output_res ||
         (v.upscaler == UpscalerOff) != (v.startup_upscaler == UpscalerOff) ||
         (v.upscaler == UpscalerTaa) != (v.startup_upscaler == UpscalerTaa));
}

namespace {

// "key=value" lines of the file as it is now (comments and blank lines left out).
std::vector<std::string> ReadKeyLines() {
    std::vector<std::string> lines;
    if (FILE* file = std::fopen(Path(), "r")) {
        char line[4096];
        while (std::fgets(line, sizeof(line), file)) {
            std::string text{line};
            text.erase(text.find_last_not_of(" \t\r\n") + 1);
            if (!text.empty() && text[0] != '#' && text.find('=') != std::string::npos) {
                lines.push_back(std::move(text));
            }
        }
        std::fclose(file);
    }
    return lines;
}

std::string KeyOf(const std::string& line) {
    std::string key = line.substr(0, line.find('='));
    key.erase(key.find_last_not_of(" \t") + 1);
    return key;
}

// Keys the game itself used to write and has retired: a save still drops these, as before.
bool RetiredKey(const std::string& key) {
    static const char* const retired[] = {
        "engine_fps",          "enemy_health_bar",   "damage_dealt",        "damage_taken",
        "cheat_health",        "red_orb_multiplier", "green_orb_multiplier", "blue_orb_multiplier",
        "gold_orb_multiplier",
    };
    for (const char* name : retired) {
        if (key == name) return true;
    }
    return false;
}

} // namespace

void SaveKnown();
std::string KnownText();

namespace {

void Appendf(std::string& out, const char* format, ...) __attribute__((format(printf, 2, 3)));
void Appendf(std::string& out, const char* format, ...) {
    char text[8192];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (n > 0) out.append(text, size_t(std::min(n, int(sizeof(text)) - 1)));
}

// Keys the OWL page set that the game does not know (the launcher's own): written by Save.
std::mutex extras_mutex;
std::map<std::string, std::string> extras;
std::map<std::string, std::string> startup_texts;

void AddLines(std::map<std::string, std::string>& out, const std::string& text) {
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        out[KeyOf(line)] = line.substr(eq + 1);
    }
}

} // namespace

std::map<std::string, std::string> Texts() {
    std::map<std::string, std::string> out;
    for (const auto& line : ReadKeyLines()) {
        out.emplace(KeyOf(line), line.substr(line.find('=') + 1)); // the first, as Save keeps it
    }
    AddLines(out, KnownText());
    std::scoped_lock lock{extras_mutex};
    for (const auto& [key, value] : extras) out[key] = value;
    return out;
}

void SnapshotStartupTexts() {
    if (startup_texts.empty()) {
        startup_texts = Texts();
    }
}

const std::map<std::string, std::string>& StartupTexts() {
    return startup_texts;
}

bool SetText(const std::string& key, const std::string& value) {
    std::map<std::string, std::string> known;
    AddLines(known, KnownText());
    if (known.count(key)) {
        Set(Get(), key, value);
        return true;
    }
    std::scoped_lock lock{extras_mutex};
    extras[key] = value;
    return false;
}

void Save() {
    // OWL: settings.ini is shared with the launcher, which keeps keys the game does not know
    // (vram_budget, the launcher's own options): a save keeps those lines instead of dropping
    // them (an in-game save used to reset the video memory budget to auto).
    const std::vector<std::string> before = ReadKeyLines();
    SaveKnown();
    const std::vector<std::string> written = ReadKeyLines();
    if (written.empty()) {
        return; // could not write: nothing to add to
    }
    std::vector<std::string> known;
    known.reserve(written.size());
    for (const auto& line : written) {
        known.push_back(KeyOf(line));
    }
    std::string kept;
    std::map<std::string, std::string> extra;
    {
        std::scoped_lock lock{extras_mutex};
        extra = extras;
    }
    for (const auto& line : before) {
        const std::string key = KeyOf(line);
        if (!RetiredKey(key) && std::find(known.begin(), known.end(), key) == known.end()) {
            known.push_back(key); // once: a key written twice by hand is kept once (the first)
            const auto set = extra.find(key);
            kept += set != extra.end() ? key + "=" + set->second : line;
            kept += '\n';
        }
    }
    // OWL page: launcher keys the file did not hold yet.
    for (const auto& [key, value] : extra) {
        if (std::find(known.begin(), known.end(), key) == known.end()) {
            known.push_back(key);
            kept += key + "=" + value + "\n";
        }
    }
    if (!kept.empty()) {
        if (FILE* file = std::fopen(Path(), "a")) {
            std::fputs(kept.c_str(), file);
            std::fclose(file);
        }
    }
}

std::string KnownText() {
    const auto& v = Get();
    std::string file;
    Appendf(file,
                 "# gow3 settings (in-game menu: Insert / R3+L2)\n"
                 "upscaler=%s\npreset=%d\nsharpen=%d\nsharpness=%.2f\njitter=%d\n"
                 "reactive=%d\nobject_motion=%d\nreactive_scale=%.2f\nreactive_threshold=%.2f\nreactive_max=%.2f\n"
                 "debug_view=%d\nshow_fps=%d\nfsr4_auto_exposure=%d\nfsr4_invert_jitter=%d\n",
                 UpscalerName(v.upscaler), v.preset.load(), int(v.sharpen.load()),
                 v.sharpness.load(), int(v.jitter.load()), int(v.reactive.load()),
                 int(v.object_motion.load()),
                 v.reactive_scale.load(), v.reactive_threshold.load(), v.reactive_max.load(),
                 v.debug_view.load(), int(v.show_fps.load()),
                 int(v.fsr4_auto_exposure.load()), int(v.fsr4_invert_jitter.load()));
    Appendf(file, "output_res=%dx%d\n", OutputWidths[v.output_res], OutputHeights[v.output_res]);
    Appendf(file, "cheat_god=%d\ncheat_ammo=%d\ncheat_no_reload=%d\ncheat_sprint=%d\ncheat_echo=%d\n"
                       "cheat_chapters=%d\n",
                 int(v.cheats[GOW3_CHEAT_GOD].load()), int(v.cheats[GOW3_CHEAT_AMMO].load()),
                 int(v.cheats[GOW3_CHEAT_NO_RELOAD].load()), int(v.cheats[GOW3_CHEAT_SPRINT].load()),
                 int(v.cheats[GOW3_CHEAT_ECHO].load()), int(v.cheats[GOW3_CHEAT_CHAPTERS].load()));
    Appendf(file,
                 "overlay_fps=%d\noverlay_frametime=%d\noverlay_upscaler=%d\noverlay_gpu=%d\n"
                 "overlay_cpu=%d\noverlay_ram=%d\noverlay_vram=%d\noverlay_scale=%d\noverlay_corner=%d\n"
                 "overlay_opacity=%d\noverlay_layout=%d\nmenu_tab=%d\n",
                 int(v.overlay_items >> 0 & 1), int(v.overlay_items >> 1 & 1), int(v.overlay_items >> 2 & 1),
                 int(v.overlay_items >> 3 & 1), int(v.overlay_items >> 4 & 1), int(v.overlay_items >> 5 & 1),
                 int(v.overlay_items >> 6 & 1), v.overlay_scale.load(), v.overlay_corner.load(),
                 v.overlay_opacity.load(), v.overlay_layout.load(), v.menu_tab.load());
    Appendf(file,
                 "display_mode=%s\nvsync=%d\nreflex=%d\nhdr_output=%d\nhdr_paper_white=%d\nhdr_peak=%d\nhdr_boost=%d\nfps_limit=%d\nasync_shaders=%d\n"
                 "fsr1=%d\nrcas=%d\nrcas_strength=%d\nsmaa=%d\nframes_queued=%d\n"
                 "render_resolution=%s\ndeferred_readback=%d\nstale_readback=%d\n"
                 "restart_unconfirmed=%d\n",
                 Gow3Graphics::DisplayModeKeys[std::clamp(v.display_mode.load(), 0, 2)].data(),
                 int(v.vsync.load()), v.reflex.load(), int(v.hdr_output.load()),
                 v.hdr_paper_white.load(), v.hdr_peak.load(), v.hdr_boost.load(), v.fps_limit.load(), int(v.async_shaders.load()),
                 int(v.fsr1.load()), int(v.rcas.load()), v.rcas_strength.load(), int(v.smaa.load()), v.frames_queued.load(),
                 Gow3Graphics::Resolutions[std::clamp(v.render_resolution.load(), 0, 5)].data(),
                 int(v.deferred_readback.load()), int(v.stale_readback.load()),
                 int(v.restart_unconfirmed.load()));
    Appendf(file, "anisotropy=%d\nvibration=%d\nmip_lod_bias=%.3f\nlod_distance=%d\n",
                 v.anisotropy.load(), v.vibration.load(), v.mip_lod_bias.load(), v.lod_distance.load());
    Appendf(file,
                 "mouse_sens=%.1f\nmouse_turn_boost=%d\nmouse_invert=%d\nfov=%d\npad_dead_zone=%d\n"
                 "pad_speaker=%d\nprompt_style=%d\nquick_menu=%d\nquick_menu_hint=%d\nmenu_combo=%d\n"
                 "upscaling_from_menu=%d\ntrophy_popups=%d\n",
                 v.mouse_sens.load(), v.mouse_turn_boost.load(), int(v.mouse_invert.load()), v.fov.load(),
                 v.pad_dead_zone.load(), v.pad_speaker.load(), v.prompt_style.load(), int(v.quick_menu.load()),
                 int(v.quick_menu_hint.load()), v.menu_combo.load(), int(v.upscaling_from_menu.load()),
                 int(v.trophy_popups.load()));
    Appendf(file, "motion_blur=%d\ndepth_of_field=%d\nbloom=%d\nfilm_grain=%d\ncamera_shake=%d\n",
                 int(v.motion_blur.load()), int(v.depth_of_field.load()), int(v.bloom.load()),
                 int(v.film_grain.load()), int(v.camera_shake.load()));
    Appendf(file, "music_volume=%d\n", v.music_volume.load());
    Appendf(file, "pad_look=%d\npad_look_sens=%d\npad_look_curve=%d\n", int(v.pad_look.load()),
                 v.pad_look_sens.load(), v.pad_look_curve.load());
    Appendf(file,
                 "mouse_look_ramp=%d\nmouse_aim_assist=%d\nmouse_ads=%d\nmouse_sprint_turn=%d\n"
                 "pad_look_ramp=%d\npad_aim_assist=%d\npad_ads=%d\npad_sprint_turn=%d\n",
                 int(v.mouse_look_ramp.load()), int(v.mouse_aim_assist.load()), v.mouse_ads.load(),
                 v.mouse_sprint_turn.load(), int(v.pad_look_ramp.load()), int(v.pad_aim_assist.load()),
                 v.pad_ads.load(), v.pad_sprint_turn.load());
    static const char* const sound_outputs[] = {"auto", "stereo", "7.1"};
    Appendf(file, "sound_output=%s\n", sound_outputs[std::clamp(v.sound_output.load(), 0, 2)]);
    Appendf(file, "frame_pacer=%s\nfast_loading=%s\n", v.frame_pacer ? "on" : "off",
                 v.fast_loading ? "on" : "off");
    Appendf(file, "present_mode=%s\n", PresentModeName(v.present_mode));
    Appendf(file, "dlss_preset=%d\n", v.dlss_preset.load());
    Appendf(file, "texture_pack=%d\n", v.texture_pack.load());
    Appendf(file, "adaptive_triggers=%d\n", v.adaptive_triggers.load());
    Appendf(file, "owl_menu=%d\n", v.owl_menu.load());
    Appendf(file, "cap_menu_fps=%d\n", v.cap_menu_fps.load());
    Appendf(file, "third_person=%d\n", v.third_person.load());
    Appendf(file, "adaptive_trigger_style=%s\nplayer_lights=%s\n",
                 TriggerStyleNames[std::clamp(v.adaptive_trigger_style.load(), 0, TriggerStyleCount - 1)],
                 PlayerLightsNames[std::clamp(v.player_lights.load(), 0, PlayerLightsCount - 1)]);
    const uint32_t strip = v.light_strip_color.load();
    Appendf(file, "light_strip=%s\nlight_strip_color=%u,%u,%u\n",
                 LightStripNames[std::clamp(v.light_strip.load(), 0, LightStripCount - 1)],
                 (strip >> 16) & 0xff, (strip >> 8) & 0xff, strip & 0xff);
    {
        auto& b = ButtonBindings();
        std::scoped_lock lock{b.mutex};
        if (b.known[0]) Appendf(file, "key_map=%s\n", b.spec[0].c_str());
        if (b.known[1]) Appendf(file, "pad_map=%s\n", b.spec[1].c_str());
    }
    Appendf(file, "gyro_aim=%d\ngyro_sens=%.1f\ngyro_invert=%d\n", v.gyro_aim.load(),
                 v.gyro_sens.load(), int(v.gyro_invert.load()));
    Appendf(file, "upscale_quality=%s\n",
                 UpscaleQualityKeys[std::clamp(v.upscale_quality.load(), 0, UpscaleQualityCount - 1)]);
    Appendf(file, "frame_gen=%s\nframe_gen_multiplier=%d\n", FrameGenName(v.frame_gen),
                 v.frame_gen_multiplier.load());
    // Read by run.sh at start.
    Appendf(file, "live_resolution=%s\n", v.live_resolution < 0 ? "auto"
                                                  : v.live_resolution ? "1" : "0");
    return file;
}

void SaveKnown() {
    const std::string text = KnownText();
    FILE* file = std::fopen(Path(), "w");
    if (!file) {
        std::printf("Settings: cannot write %s\n", Path());
        return;
    }
    std::fputs(text.c_str(), file);
    std::fclose(file);
}

const char* UpscalerName(int upscaler) {
    static constexpr const char* names[UpscalerCount] = {"off", "fsr3", "fsr4", "fsr411", "taa", "dlss",
                                                          "xess"};
    return names[std::clamp(upscaler, 0, UpscalerCount - 1)];
}

const char* FrameGenName(int frame_gen) {
    static constexpr const char* names[FrameGenCount] = {"off", "fsr3", "dlss"};
    return names[std::clamp(frame_gen, 0, FrameGenCount - 1)];
}

const char* PresentModeName(int mode) {
    static constexpr const char* names[PresentModeCount] = {"auto", "fifo", "mailbox", "immediate"};
    return names[std::clamp(mode, 0, PresentModeCount - 1)];
}

} // namespace Gow3Settings

// Cheats (src/probe.c): the loader reads the menu's switch and reports which cheats it found.
extern "C" uintptr_t gow3_cheat_flag(unsigned id) {
    static_assert(sizeof(std::atomic<bool>) == 1 && std::atomic<bool>::is_always_lock_free);
    return id < GOW3_CHEAT_COUNT ? reinterpret_cast<uintptr_t>(&Gow3Settings::Get().cheats[id]) : 0;
}

extern "C" void gow3_cheat_status(unsigned id) {
    if (id < GOW3_CHEAT_COUNT) {
        Gow3Settings::Get().cheats_supported.fetch_or(1u << id);
    }
}
