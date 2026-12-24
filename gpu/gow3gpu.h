/* C interface of the GPU library (gpu/): shadPS4's Liverpool/Vulkan video core,
 * GnmDriver, VideoOut and kernel event queues, adapted to the native loader. */
#ifndef GOW3GPU_H
#define GOW3GPU_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    const char *title;          /* window title */
    const char *serial;         /* CUSA id, names the pipeline cache */
    const char *user_dir;       /* pipeline cache/logs directory */
    uint32_t sdk_version;       /* from the eboot's procparam */
    uint32_t psf_attributes;    /* param.sfo ATTRIBUTE */
    int32_t width, height;      /* initial window size */
} Gow3GpuConfig;
/* Registers kernel event queues (needed with or without graphics). */
void gow3gpu_register_kernel(void);
/* Creates window, Vulkan device, presenter and GPU command processor. */
int gow3gpu_init(const Gow3GpuConfig *config);
/* Function for an imported NID ("NID#lib#mod"), or 0 when the GPU library does not provide it. */
uintptr_t gow3gpu_resolve(const char *scoped_nid);
/* Called first by the loader's SIGSEGV handler: 1 when a GPU page-tracking fault was handled. */
int gow3gpu_handle_fault(void *ucontext, void *address);
/* GOW3_WRITE_LOG=1: prints the logged GPU-side writes to guest memory near the fault. */
void gow3gpu_dump_guest_writes(void *ucontext);
/* Keyboard text entry through the game window (IME dialog). begin returns 0 when
 * no window exists; poll returns 0 typing, 1 confirmed, 2 cancelled (UTF-8 text). */
int gow3gpu_text_input_begin(const char *initial_utf8, const char *prompt_utf8);
int gow3gpu_text_input_poll(char *out_utf8, uint64_t size);
/* A list for the player to choose from, drawn over the game (save list). images: a PNG path per
 * item drawn beside it (NULL array or entry: none). begin: 0 when no window exists.
 * poll: -1 while open, -2 cancelled, else the chosen index. */
int gow3gpu_choice_begin(const char *title, const char *const *items, const char *const *images, int count, int focus);
int gow3gpu_choice_poll(void);
/* 1 while the in-game settings menu is open: the game's pad input is held neutral. */
int gow3gpu_overlay_captures_input(void);
/* Mouse look (relative mode while the game window has the focus): configure once; sample takes
 * the motion (pixels) and wheel steps since the last call and the buttons held (1 left, 2 right,
 * 4 middle, 8 and 16 side). Returns 1 while the mouse is captured. */
void gow3gpu_mouse_configure(int look);
/* Where the guest image starts (fault diagnostics and per-instruction fault policies). */
void gow3gpu_set_guest_image(const void *base);
int gow3gpu_mouse_sample(float *dx, float *dy, uint32_t *buttons, int *wheel);
/* Controller vibration strength set in the menu, 0 (off) to 100 (the game's own). */
int gow3gpu_vibration_percent(void);
/* Controls set in the launcher or the in-game menu (Controls tab), read live by the pad code. */
typedef struct {
    float mouse_sens;       /* mouse look sensitivity */
    float mouse_turn_boost; /* fast turns: turn speed factor while the mouse moves */
    int mouse_invert;       /* invert the mouse's Y axis */
    float pad_dead_zone;    /* extra stick dead zone, 0..0.3 */
    int quick_menu;         /* hold Select/Back/Share: quick menu */
    int prompt_style;       /* button prompts: 0 last device used, 1 keyboard/mouse, 2 PS4, 3 Xbox, 4 DualSense, 5 Nintendo */
    int gyro_aim;           /* OWL: gyro aiming, 0 off, 1 while aiming (L2), 2 always */
    float gyro_sens;        /* OWL: gyro aiming sensitivity, 0.2..4 */
    int gyro_invert;        /* OWL: invert the gyro's up/down */
    int pad_look;           /* OWL: 1 controller look through the direct look path, 0 the game's own */
    float pad_look_sens;    /* OWL: controller look sensitivity, 0.2..4 */
    float pad_look_curve;   /* OWL: controller look response curve exponent, 1 (linear)..3 */
    unsigned bindings_generation; /* OWL: changes with the button bindings; 0: settings not loaded */
    int light_strip;        /* OWL: controller light strip, 0 the game's colours, 1 custom, 2 off */
    uint32_t light_strip_color; /* OWL: the custom colour, 0xRRGGBB */
    /* OWL aiming, per device (mouse_*: mouse and keyboard, pad_*: controller). */
    int mouse_look_ramp;    /* 1: the game's look input ramp, 0: skipped (1:1 turns) */
    int mouse_aim_assist;   /* 1: the game's aim assist (slowdown and tracking), 0: off */
    float mouse_ads;        /* sensitivity factor while aiming down sights, 0.2..3 */
    int mouse_sprint_turn;  /* turn speed while sprinting, percent 100..500 */
    int pad_look_ramp;
    int pad_aim_assist;
    float pad_ads;
    int pad_sprint_turn;
} Gow3InputSettings;
void gow3gpu_input_settings(Gow3InputSettings *out);
/* OWL: the button bindings that differ from the defaults, as GOW3_KEY_MAP / GOW3_PAD_MAP (live:
 * the in-game menu rebinds). */
void gow3gpu_button_maps(char *keys, uint64_t keys_size, char *pad, uint64_t pad_size);
/* Controller speaker sounds, 0..100 percent (live). */
int gow3gpu_pad_speaker_percent(void);
/* OWL: the Sound output setting (live): 0 auto, 1 stereo, 2 7.1 surround (src/runtime_audio.c). */
int gow3gpu_sound_output(void);
/* OWL: DualSense adaptive triggers, 0 off .. 3 strong (live). */
int gow3gpu_adaptive_triggers(void);
/* OWL, DualSense (live): the triggers' feel, 0 even, 1 per weapon; the player lights, 0 the player
 * number (SDL's), 1 ammo, 2 health (src/runtime_pad_ds5.c). */
int gow3gpu_adaptive_trigger_style(void);
int gow3gpu_player_lights(void);
/* Opens the quick menu (Resume / Settings / Exit game) over the game. */
void gow3gpu_quick_menu_open(void);
/* OWL in the game's own Options (src/runtime_owl_menu.c): whether the OWL tab is on
 * (owl_menu / GOW3_OWL_MENU); the game opened the OWL page (page 0 settings, 1 Check my setup);
 * and, for runtime_pad.c, 1 while the game should see Circle (the OWL page closed: the game's
 * page under it goes back to Options). */
int gow3gpu_owl_menu_enabled(void);
void gow3gpu_owl_page_open(int page);
/* A game menu (main menu, pause menu, their Settings / Options) is up (1) or gone (0), from
 * src/probe.c's game_menu_thread: the present thread caps the game at 60 FPS meanwhile
 * (cap_menu_fps / GOW3_CAP_MENU_FPS). */
void gow3gpu_game_menu_open(int open);
/* The experimental third-person camera (third_person / GOW3_THIRD_PERSON, src/thirdperson_hook.h). */
int gow3gpu_third_person_enabled(void);
int gow3gpu_owl_back_tap(void);
/* Pad-file presses for the OWL page: bits 1 up, 2 down, 4 left, 8 right, 16 Cross, 32 Circle. */
void gow3gpu_owl_pad_file(int bits);
/* The FOV hook's float (pi/180 times the FOV scale) that the menu rewrites when the FOV changes. */
void gow3gpu_fov_register(float *cell);
/* The LOD distance hook's float (scale of the game's LOD distance multipliers) the menu rewrites. */
void gow3gpu_lod_register(float *cell);
/* Post-processing effects turned off in the settings, read once at start (they apply on restart):
 * bit 0 motion blur, 1 depth of field, 2 bloom, 3 film grain (src/postfx_hook.h). */
unsigned gow3gpu_post_effects_off(void);
/* The camera shake hook's int (nonzero: the game's shake, 0: none) that the menu rewrites. */
void gow3gpu_camera_shake_register(int *cell);
/* OWL trophies. Setup once when the game registers its trophies: trp_path is the player's own
 * trophy00.trp (NULL if missing), unlocked_time[id] the unlock's unix time or 0 while locked.
 * key_path / commid_path: user/trophy/key.txt (the player's own trophy key, read only if it exists,
 * decrypted names stay in memory) and the cached Communication ID; language the PS4 language id.
 * unlocked: a trophy earned now (pop-up); returns the platinum's id when that completes the set (the
 * caller saves it and reports it with unlocked as well), else -1. platinum_due: a completed set whose
 * platinum was never recorded, or -1. */
void gow3gpu_trophy_setup(const char *trp_path, const int64_t *unlocked_time, int count,
                          const char *key_path, const char *commid_path, int language);
int gow3gpu_trophy_unlocked(int id, int64_t unix_time);
int gow3gpu_trophy_platinum_due(void);
/* Issue #4: the game settings object pointer slot and the music volume offset in that object. */
void gow3gpu_music_volume_register(uintptr_t *slot, unsigned offset);
/* The Music setting in percent (100: the game's own value). */
int gow3gpu_music_volume(void);
/* The scene size cell of the upscaler quality modes (src/scene_res_hook.h Gow3SceneSize: requested
 * width, height, then the applied ones); the menu writes the requested pair to switch live. */
void gow3gpu_scene_size_register(uint32_t *cell);
/* Number of symbols registered by the vendored libraries (diagnostics). */
unsigned gow3gpu_symbol_count(void);
#ifdef __cplusplus
}
#endif
#endif
