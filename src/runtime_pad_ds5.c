/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL: DualSense extras on top of the pad layer (src/runtime_pad.c calls in once per sample).
 * - Adaptive triggers: the setting's level (Light / Medium / Strong), either the same even pull
 *   for every weapon (as before) or one feel per weapon class (src/pad_weapon.h): a break for
 *   single shots, a heavy wall for shotguns and launchers, a buzz that follows the shots of an
 *   automatic weapon, and a light pull on L2 for aiming.
 * - Player lights (the five under the touchpad): the player number (SDL's own, untouched), the
 *   magazine, or the health the game itself shows on the light bar.
 * The weapon comes from the loader's hook on the game's shot (probe.c, player shots only); the
 * guest is only read, through reads that fail instead of faulting. Nothing here changes what the
 * game does. Packets go out only when they change (and the lights again every 2 s, since SDL
 * rewrites them when a Bluetooth pad finishes connecting). */
#include "runtime_pad_ds5.h"
#include "pad_dualsense.h"
#include "pad_weapon.h"
#include "gpu/gow3gpu.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

static uintptr_t image_base;
static uint64_t image_size;
static uintptr_t fired_ejector;  /* the player's last shot (atomic) */
static uint64_t fired_shots;     /* the player's shots so far (atomic) */
static uint32_t game_light;      /* 0xRRGGBB | 1u<<24 once the game set one (atomic) */
static int r2_down;              /* R2 as the game last read it (atomic) */

void runtime_ds5_set_image(uintptr_t base, uint64_t size) { image_base = base; image_size = size; }
void runtime_ds5_weapon_fired(uintptr_t ejector) {
    __atomic_store_n(&fired_ejector, ejector, __ATOMIC_RELAXED);
    __atomic_add_fetch(&fired_shots, 1, __ATOMIC_RELEASE);
}
int runtime_ds5_wants_weapon(void) {
    return (gow3gpu_adaptive_triggers() > 0 && gow3gpu_adaptive_trigger_style() == 1) || gow3gpu_player_lights() == 1;
}
void runtime_ds5_note_r2(int held) { __atomic_store_n(&r2_down, held != 0, __ATOMIC_RELAXED); }
void runtime_ds5_game_light(uint32_t rgb) {
    __atomic_store_n(&game_light, (rgb & 0xffffffu) | 1u << 24, __ATOMIC_RELAXED);
}

static int guest_read(uintptr_t address, void *out, size_t size) {
#ifdef _WIN32
    SIZE_T got = 0;
    return address && ReadProcessMemory(GetCurrentProcess(), (const void *)address, out, size, &got) && got == size;
#else
    (void)address; (void)out; (void)size;
    return 0; /* the weapon hook is Windows-only (probe.c) */
#endif
}

/* GOW3_DUALSENSE_LOG=1: every packet; otherwise the first changes of each kind. */
static int verbose(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("GOW3_DUALSENSE_LOG"); on = e && e[0] == '1'; }
    return on;
}

static struct {
    OwlWeaponInfo info;     /* the player's weapon (info.ejector 0: none yet) */
    int weapon;             /* its class */
    int fullest;            /* the fullest magazine seen for it */
    OwlCadence cadence;
    uint64_t shots_seen;
    int logged;
} weapon_state;

/* The player's weapon after a shot with another ejector; its class every sample (the trigger
 * teaches single shot or automatic). */
static void track_weapon(int r2_held, uint64_t now, int *firing_hz) {
    const uint64_t shots = __atomic_load_n(&fired_shots, __ATOMIC_ACQUIRE);
    const uintptr_t ejector = __atomic_load_n(&fired_ejector, __ATOMIC_RELAXED);
    if (shots != weapon_state.shots_seen && ejector && ejector != weapon_state.info.ejector) {
        OwlWeaponInfo info;
        if (owl_weapon_info(ejector, image_base, image_size, guest_read, &info)) {
            const int cls = owl_weapon_class(&info, 0);
            if (cls == OWL_WEAPON_IGNORE) {
                weapon_state.shots_seen = shots; /* the OWL drone, the grapple: keep the gun's feel */
                if (weapon_state.logged < 64) {
                    ++weapon_state.logged;
                    printf("DualSense: ignored shot of %s (%s)\n", info.class_name, info.weapon_id[0] ? info.weapon_id : "?");
                }
                return;
            }
            weapon_state.info = info;
            weapon_state.fullest = 0;
        }
    }
    weapon_state.shots_seen = shots;
    *firing_hz = owl_cadence_update(&weapon_state.cadence, weapon_state.info.resource, r2_held, shots, now);
    if (!weapon_state.info.ejector) { weapon_state.weapon = OWL_WEAPON_UNKNOWN; return; }
    const int cls = owl_weapon_class(&weapon_state.info, owl_cadence_learned(&weapon_state.cadence, weapon_state.info.resource));
    if (cls != weapon_state.weapon || verbose()) {
        if (cls != weapon_state.weapon && weapon_state.logged < 64) {
            ++weapon_state.logged;
            printf("DualSense: weapon '%s' (%s, magazine %d, charge %.2f s) -> %s triggers\n",
                   weapon_state.info.weapon_id[0] ? weapon_state.info.weapon_id : "?",
                   weapon_state.info.class_name[0] ? weapon_state.info.class_name : "class unknown",
                   weapon_state.info.magazine_size, (double)weapon_state.info.charge_time, owl_weapon_class_names[cls]);
            fflush(stdout);
        }
        weapon_state.weapon = cls;
    }
}

static void send(SDL_Gamepad *g, const uint8_t *packet, const char *what) {
    const bool ok = SDL_SendGamepadEffect(g, packet, DS_EFFECTS_SIZE);
    static int logged;
    if (verbose() || (!ok && logged < 8)) {
        ++logged;
        printf("DualSense: %s%s\n", what, ok ? "" : " (not accepted)");
    }
}

static void apply_triggers(SDL_Gamepad *g, SDL_JoystickID id, int level, int style, int firing_hz) {
    static SDL_JoystickID sent_id;
    static uint8_t sent[DS_EFFECTS_SIZE];
    static int sent_any, said_style = -1, said_level = -1;
    uint8_t packet[DS_EFFECTS_SIZE];
    if (style == 1 && level > 0) {
        uint8_t right[DS_TRIGGER_SIZE], left[DS_TRIGGER_SIZE];
        owl_trigger_blocks(weapon_state.weapon, level, firing_hz, right, left);
        ds_triggers_packet(packet, right, left);
    } else {
        ds_trigger_packet(packet, level);
    }
    if (id != sent_id) { sent_id = id; sent_any = 0; } /* a new pad starts with free triggers */
    if (!sent_any && level <= 0) { memcpy(sent, packet, sizeof(sent)); sent_any = 1; return; }
    if (sent_any && !memcmp(sent, packet, sizeof(sent))) return;
    send(g, packet, style == 1 ? "triggers per weapon" : "triggers even");
    memcpy(sent, packet, sizeof(sent));
    sent_any = 1;
    if (style != said_style || level != said_level) {
        said_style = style; said_level = level;
        printf("Runtime: DualSense triggers: level %d%s\n", level, style == 1 && level > 0 ? ", per weapon" : "");
    }
}

static void apply_lights(SDL_Gamepad *g, SDL_JoystickID id, int mode, uint64_t now) {
    static SDL_JoystickID sent_id;
    static int sent_mode, sent_lights = -1;
    static uint64_t sent_us, polled_us;
    static int permille = -1;
    if (mode == 0) {
        if (sent_mode != 0 && id == sent_id) { /* handed back: SDL's player number */
            uint8_t packet[DS_EFFECTS_SIZE];
            ds_player_lights_packet(packet, ds_sdl_player_lights(SDL_GetGamepadPlayerIndex(g)));
            send(g, packet, "player lights: player number");
        }
        sent_mode = 0; sent_lights = -1;
        return;
    }
    if (mode != sent_mode || id != sent_id) permille = -1, polled_us = 0;
    if (mode == 2) {
        const uint32_t light = __atomic_load_n(&game_light, __ATOMIC_RELAXED);
        const int health = light >> 24 ? owl_health_from_light(light & 0xffffffu) : -1;
        if (health >= 0) permille = health; /* other colours (cutscenes, menus): keep the last */
    } else if (now - polled_us >= 100000) {
        polled_us = now;
        int magazine = 0, reserve = 0;
        if (weapon_state.info.ejector && owl_weapon_ammo(&weapon_state.info, guest_read, &magazine, &reserve)) {
            if (magazine > weapon_state.fullest) weapon_state.fullest = magazine;
            permille = owl_ammo_permille(magazine, weapon_state.info.magazine_size, weapon_state.fullest);
        }
    }
    if (permille < 0) return; /* nothing known yet: SDL's lights stay */
    const int lights = (int)owl_lights_bar(permille);
    if (lights == sent_lights && id == sent_id && mode == sent_mode && now - sent_us < 2000000) return;
    uint8_t packet[DS_EFFECTS_SIZE];
    ds_player_lights_packet(packet, (unsigned)lights);
    send(g, packet, mode == 1 ? "player lights: ammo" : "player lights: health");
    if (mode != sent_mode) printf("Runtime: DualSense player lights show the %s\n", mode == 1 ? "magazine" : "health");
    sent_id = id; sent_mode = mode; sent_lights = lights; sent_us = now;
}

void runtime_ds5_update(void *gamepad, int level, uint64_t now_us) {
    SDL_Gamepad *g = gamepad;
    if (!g || SDL_GetGamepadType(g) != SDL_GAMEPAD_TYPE_PS5) return;
    const SDL_JoystickID id = SDL_GetGamepadID(g);
    const int style = gow3gpu_adaptive_trigger_style() == 1 ? 1 : 0;
    const int lights = gow3gpu_player_lights();
    int firing_hz = 0;
    if ((style == 1 && level > 0) || lights == 1) {
        const int r2_held = __atomic_load_n(&r2_down, __ATOMIC_RELAXED) ||
                            SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000;
        track_weapon(r2_held, now_us, &firing_hz);
    }
    apply_triggers(g, id, level, style, firing_hz);
    apply_lights(g, id, lights >= 0 && lights <= 2 ? lights : 0, now_us);
}
