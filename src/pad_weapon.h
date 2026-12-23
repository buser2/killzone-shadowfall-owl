/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL: what the player's weapon is, for the DualSense (per-weapon adaptive triggers and the
 * player lights). Pure code: guest memory comes through a read callback that fails instead of
 * faulting, so tests feed it fake memory. Found in Killzone Shadow Fall CUSA00190 01.81 with the
 * game's own RTTI field tables (owl-tools/research/DUALSENSE-DEEP.md has the whole trail):
 *
 * - 0xca5a20 is the ammo ejector's shot (AmmoEjector, one call per shot, every soldier): rdi is the
 *   ejector component. It reads its resource at +0x20 ([res+0x2bc] AmmoPerShot), the ammo state
 *   through vtable+0x258 (a getter, "mov rax,[rdi+0x60]; ret": [ammo+0x1c] magazine, [+0x18]
 *   reserve), and the owner at [ejector+0x78]-0x48, whose controller decides "player" exactly as
 *   gow3_player_entity (src/cheat_hook.h) reads it.
 * - AmmoEjectorResource (all ejector resources share it): +0x58 AmmoResource, +0x80 WeaponId
 *   (a String: a char pointer), +0x2bc AmmoPerShot (int), +0x2c0 FireChargeTime (float).
 *   AmmoResource: +0x3c RoundsPerMagazine, +0x4c AmmoLowWarningAmount.
 * - The resource's class: its vtable's first method is "lea rax,[rip+descriptor]; ret" (the RTTI
 *   getter); the class name sits in the descriptor. The name's offset there is not certain, so
 *   +0x18 and +0x58 are both tried and only a name from the list below is believed. */
#ifndef OWL_PAD_WEAPON_H
#define OWL_PAD_WEAPON_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "pad_dualsense.h"
#include "signature.h"

typedef int (*OwlWeaponRead)(uintptr_t address, void *out, size_t size);

/* The shot (0xca5a20): "push rbp" up to "inc dword [r15+0x148]", which holds the offsets read
 * below (r15 = rdi, the ejector; [r15+0x20] its resource). The loader puts an int3 on "push rbp". */
static const Gow3Signature owl_weapon_shot_site = {
    "55 48 89 e5 41 57 41 56 41 55 41 54 53 48 81 ec c8 02 00 00 c5 fa 11 8d dc fd ff ff c5 f8 29 85 "
    "00 fe ff ff 49 89 ff 48 8b 05 ?? ?? ?? ?? 48 8b 00 48 89 45 d0 4d 8b 67 20 41 ff 87 48 01 00 00", 0};

enum {
    OWL_EJECTOR_RESOURCE = 0x20, OWL_EJECTOR_AMMO = 0x60, OWL_EJECTOR_OWNER = 0x78, OWL_OWNER_ADJUST = 0x48,
    OWL_EJECTOR_AMMO_GETTER = 0x258,
    OWL_RES_AMMO_RESOURCE = 0x58, OWL_RES_WEAPON_ID = 0x80, OWL_RES_AMMO_PER_SHOT = 0x2bc, OWL_RES_CHARGE_TIME = 0x2c0,
    OWL_AMMORES_MAGAZINE = 0x3c, OWL_AMMORES_LOW = 0x4c,
    OWL_AMMO_RESERVE = 0x18, OWL_AMMO_MAGAZINE = 0x1c,
};

/* Weapon classes, each with its own trigger feel. */
enum {
    OWL_WEAPON_UNKNOWN, OWL_WEAPON_RIFLE, OWL_WEAPON_SMG, OWL_WEAPON_LMG, OWL_WEAPON_PISTOL,
    OWL_WEAPON_SHOTGUN, OWL_WEAPON_SNIPER, OWL_WEAPON_LAUNCHER, OWL_WEAPON_BEAM,
    OWL_WEAPON_IGNORE, /* not R2's gun (the OWL drone's taser, the grapple, thrown items): keep the last */
    OWL_WEAPON_COUNT
};
static const char *const owl_weapon_class_names[OWL_WEAPON_COUNT] = {
    "unknown", "rifle", "smg", "lmg", "pistol", "shotgun", "sniper", "launcher", "beam", "ignored"};

typedef struct {
    uintptr_t ejector, resource, vtable;
    char class_name[40];  /* "" when not one of the known ones */
    char weapon_id[48];   /* "" when unreadable */
    int magazine_size;    /* 0 when unknown */
    int low_warning;      /* -1 when unknown */
    int ammo_per_shot;
    float charge_time;
    int ammo_readable;    /* the ejector's ammo getter is the one read below */
} OwlWeaponInfo;

/* The ejector resource classes of 01.81 (their RTTI names) and the class each one means;
 * OWL_WEAPON_UNKNOWN: the name says nothing on its own (decided from the fields). */
static const struct { const char *name; int weapon; } owl_ejector_classes[] = {
    {"ShotGunEjectorResource", OWL_WEAPON_SHOTGUN},
    {"ChargingBulletEjectorResource", OWL_WEAPON_SNIPER},
    {"MissileEjectorResource", OWL_WEAPON_LAUNCHER},
    {"GrenadeEjectorResource", OWL_WEAPON_LAUNCHER},
    {"FlameThrowerEjectorResource", OWL_WEAPON_BEAM},
    {"BeamEjectorResource", OWL_WEAPON_BEAM},
    {"ElectricityEjectorResource", OWL_WEAPON_BEAM},
    {"PetrusiteEjectorResource", OWL_WEAPON_BEAM},
    {"ContinuousAmmoEjectorResource", OWL_WEAPON_UNKNOWN},
    {"DiscreteAmmoEjectorResource", OWL_WEAPON_UNKNOWN},
    {"BulletEjectorResource", OWL_WEAPON_UNKNOWN},
    {"AmmoEjectorResource", OWL_WEAPON_UNKNOWN},
    {"TaserEjectorResource", OWL_WEAPON_IGNORE},
    {"GrapplingHookEjectorResource", OWL_WEAPON_IGNORE},
    {"CounterMeasureEjectorResource", OWL_WEAPON_IGNORE},
    {"InventoryAmmoEjectorResource", OWL_WEAPON_IGNORE},
};
enum { OWL_EJECTOR_CLASS_COUNT = sizeof(owl_ejector_classes) / sizeof(owl_ejector_classes[0]) };

/* A NUL-terminated printable ASCII string of 2..size-1 characters at `address`, else "". */
static inline int owl_read_text(uintptr_t address, OwlWeaponRead read, char *out, size_t size) {
    out[0] = 0;
    if (!address || size < 3) return 0;
    size_t n = 0;
    for (; n + 1 < size; ++n) {
        char c;
        if (!read(address + n, &c, 1)) { out[0] = 0; return 0; }
        if (!c) break;
        if (c < 0x20 || c > 0x7e) { out[0] = 0; return 0; }
        out[n] = c;
    }
    if (n + 1 >= size || n < 2) { out[0] = 0; return 0; }
    out[n] = 0;
    return 1;
}

static inline int owl_in_image(uintptr_t address, uintptr_t base, uint64_t size) {
    return address >= base && address - base < size;
}

/* The class name of an RTTI object whose vtable is `vtable` (one of owl_ejector_classes, else 0). */
static inline int owl_rtti_class(uintptr_t vtable, uintptr_t base, uint64_t size, OwlWeaponRead read,
                                 char *out, size_t out_size) {
    uintptr_t getter = 0;
    unsigned char code[8];
    out[0] = 0;
    if (!owl_in_image(vtable, base, size) || !read(vtable, &getter, 8) || !owl_in_image(getter, base, size) ||
        !read(getter, code, 8) || code[0] != 0x48 || code[1] != 0x8d || code[2] != 0x05 || code[7] != 0xc3)
        return 0;
    int32_t rel;
    memcpy(&rel, code + 3, 4);
    const uintptr_t descriptor = getter + 7 + (intptr_t)rel;
    static const unsigned name_at[2] = {0x18, 0x58};
    for (int i = 0; i < 2; ++i) {
        uintptr_t name = 0;
        char text[40];
        if (!read(descriptor + name_at[i], &name, 8) || !owl_read_text(name, read, text, sizeof(text))) continue;
        for (int k = 0; k < OWL_EJECTOR_CLASS_COUNT; ++k)
            if (!strcmp(text, owl_ejector_classes[k].name) && strlen(text) < out_size) {
                memcpy(out, text, strlen(text) + 1);
                return 1;
            }
    }
    return 0;
}

/* Everything the triggers and lights use about the ejector's weapon; 0 when the ejector or its
 * resource cannot be read. */
static inline int owl_weapon_info(uintptr_t ejector, uintptr_t base, uint64_t size, OwlWeaponRead read,
                                  OwlWeaponInfo *w) {
    memset(w, 0, sizeof(*w));
    w->low_warning = -1;
    uintptr_t vtable = 0, getter = 0, ammo_resource = 0, id = 0;
    if (!ejector || !read(ejector, &vtable, 8) || !owl_in_image(vtable, base, size) ||
        !read(ejector + OWL_EJECTOR_RESOURCE, &w->resource, 8) || !w->resource ||
        !read(w->resource, &w->vtable, 8) || !owl_in_image(w->vtable, base, size))
        return 0;
    w->ejector = ejector;
    owl_rtti_class(w->vtable, base, size, read, w->class_name, sizeof(w->class_name));
    if (read(w->resource + OWL_RES_WEAPON_ID, &id, 8)) owl_read_text(id, read, w->weapon_id, sizeof(w->weapon_id));
    int per_shot = 0;
    float charge = 0.0f;
    if (read(w->resource + OWL_RES_AMMO_PER_SHOT, &per_shot, 4) && per_shot >= 0 && per_shot <= 100) w->ammo_per_shot = per_shot;
    if (read(w->resource + OWL_RES_CHARGE_TIME, &charge, 4) && charge == charge && charge >= 0.0f && charge < 60.0f)
        w->charge_time = charge;
    if (read(w->resource + OWL_RES_AMMO_RESOURCE, &ammo_resource, 8) && ammo_resource) {
        int rounds = 0, low = 0;
        if (read(ammo_resource + OWL_AMMORES_MAGAZINE, &rounds, 4) && rounds > 0 && rounds <= 1000) w->magazine_size = rounds;
        if (read(ammo_resource + OWL_AMMORES_LOW, &low, 4) && low >= 0 && low <= 1000) w->low_warning = low;
    }
    /* The ammo state is read only where the ejector's getter is the known one. */
    unsigned char code[5];
    w->ammo_readable = read(vtable + OWL_EJECTOR_AMMO_GETTER, &getter, 8) && owl_in_image(getter, base, size) &&
                       read(getter, code, 5) && !memcmp(code, "\x48\x8b\x47\x60\xc3", 5);
    return 1;
}

/* The magazine and reserve now; 0 when unreadable. */
static inline int owl_weapon_ammo(const OwlWeaponInfo *w, OwlWeaponRead read, int *magazine, int *reserve) {
    uintptr_t ammo = 0, resource = 0;
    int m = 0, r = 0;
    if (!w->ammo_readable || !read(w->ejector + OWL_EJECTOR_RESOURCE, &resource, 8) || resource != w->resource ||
        !read(w->ejector + OWL_EJECTOR_AMMO, &ammo, 8) || !ammo || !read(ammo + OWL_AMMO_MAGAZINE, &m, 4) ||
        !read(ammo + OWL_AMMO_RESERVE, &r, 4) || m < 0 || m > 10000 || r < 0 || r > 100000)
        return 0;
    *magazine = m;
    *reserve = r;
    return 1;
}

/* The owner entity of an ejector (gow3_player_entity tells whether it is the local player). */
static inline uintptr_t owl_ejector_owner(uintptr_t ejector, OwlWeaponRead read) {
    uintptr_t owner = 0;
    if (!ejector || !read(ejector + OWL_EJECTOR_OWNER, &owner, 8) || owner < OWL_OWNER_ADJUST) return 0;
    return owner - OWL_OWNER_ADJUST;
}

static inline int owl_contains(const char *text, const char *word) {
    const size_t n = strlen(word);
    for (; *text; ++text) {
        size_t i = 0;
        while (i < n && text[i] && (text[i] | 0x20) == word[i]) ++i;
        if (i == n) return 1;
    }
    return 0;
}

/* The class: the resource's own class first, then words in its WeaponId, then its numbers, then
 * what the trigger taught (learned: 0 not yet, 1 one shot per pull, 2 keeps firing). */
static inline int owl_weapon_class(const OwlWeaponInfo *w, int learned) {
    for (int k = 0; k < OWL_EJECTOR_CLASS_COUNT; ++k)
        if (w->class_name[0] && !strcmp(w->class_name, owl_ejector_classes[k].name) &&
            owl_ejector_classes[k].weapon != OWL_WEAPON_UNKNOWN)
            return owl_ejector_classes[k].weapon;
    static const struct { const char *word; int weapon; } words[] = {
        {"shotgun", OWL_WEAPON_SHOTGUN}, {"sniper", OWL_WEAPON_SNIPER}, {"marksman", OWL_WEAPON_SNIPER},
        {"pistol", OWL_WEAPON_PISTOL}, {"revolver", OWL_WEAPON_PISTOL}, {"rocket", OWL_WEAPON_LAUNCHER},
        {"launcher", OWL_WEAPON_LAUNCHER}, {"minigun", OWL_WEAPON_LMG}, {"lmg", OWL_WEAPON_LMG},
        {"machinegun", OWL_WEAPON_LMG}, {"smg", OWL_WEAPON_SMG}, {"flame", OWL_WEAPON_BEAM}, {"beam", OWL_WEAPON_BEAM},
        {"rifle", OWL_WEAPON_RIFLE},
    };
    for (size_t k = 0; k < sizeof(words) / sizeof(words[0]); ++k)
        if (w->weapon_id[0] && owl_contains(w->weapon_id, words[k].word)) return words[k].weapon;
    if (w->charge_time > 0.0f) return OWL_WEAPON_SNIPER;
    if (w->magazine_size >= 60) return OWL_WEAPON_LMG;
    if (learned == 2) return OWL_WEAPON_RIFLE;
    if (learned == 1) return w->magazine_size > 0 && w->magazine_size <= 8 ? OWL_WEAPON_SHOTGUN : OWL_WEAPON_PISTOL;
    return OWL_WEAPON_UNKNOWN;
}

/* The trigger blocks of a class at a level (1 light, 2 medium, 3 strong; else both off). firing_hz:
 * the player's automatic weapon is firing now at about that rate (0: not firing); R2 then pulses
 * with the shots, else it holds the weapon's resistance. L2 (aiming) gets a light, even pull. */
static inline void owl_trigger_blocks(int weapon, int level, int firing_hz, uint8_t right[DS_TRIGGER_SIZE],
                                      uint8_t left[DS_TRIGGER_SIZE]) {
    if (level < 1 || level > 3) { ds_effect_off(right); ds_effect_off(left); return; }
    const int i = level - 1;
    static const uint8_t rifle[3] = {2, 3, 5}, smg[3] = {1, 2, 4}, lmg[3] = {3, 4, 6}, pulse[3] = {2, 3, 5},
                         pistol[3] = {2, 4, 6}, shotgun[3] = {4, 6, 8}, sniper[3] = {3, 5, 7}, launcher[3] = {5, 7, 8},
                         beam[3] = {1, 2, 3}, aim[3] = {1, 2, 3}, aim_sniper[3] = {2, 3, 4};
    const int automatic = weapon == OWL_WEAPON_RIFLE || weapon == OWL_WEAPON_SMG || weapon == OWL_WEAPON_LMG;
    if (automatic && firing_hz > 0) {
        const int hz = firing_hz < 4 ? 4 : firing_hz > 30 ? 30 : firing_hz;
        ds_effect_vibration(right, 3, weapon == OWL_WEAPON_LMG ? lmg[i] : pulse[i], hz);
    } else {
        switch (weapon) {
        case OWL_WEAPON_SMG: ds_effect_feedback(right, 2, smg[i]); break;
        case OWL_WEAPON_LMG: ds_effect_feedback(right, 2, lmg[i]); break;
        case OWL_WEAPON_PISTOL: ds_effect_weapon(right, 4, 6, pistol[i]); break;
        case OWL_WEAPON_SHOTGUN: ds_effect_weapon(right, 3, 6, shotgun[i]); break;
        case OWL_WEAPON_SNIPER: ds_effect_weapon(right, 5, 7, sniper[i]); break;
        case OWL_WEAPON_LAUNCHER: ds_effect_weapon(right, 2, 6, launcher[i]); break;
        case OWL_WEAPON_BEAM: ds_effect_vibration(right, 3, beam[i], 40); break;
        default: ds_effect_feedback(right, 3, rifle[i]); break; /* rifle and unknown: the even pull */
        }
    }
    ds_effect_feedback(left, 2, weapon == OWL_WEAPON_SNIPER ? aim_sniper[i] : aim[i]);
}

/* Player lights as a bar: per mille 0..1000 -> 0..5 lights from the left (any part of a fifth
 * lights it; nothing only at 0). */
static inline unsigned owl_lights_bar(int permille) {
    if (permille <= 0) return 0;
    const int n = permille >= 1000 ? 5 : (permille * 5 + 999) / 1000;
    return (1u << n) - 1;
}
/* Killzone's own light bar is the player's health: green (0,255,0) at full, red (255,0,0) at the
 * lowest, on the line between (logs of 01.81). Per mille from such a colour, -1 for any other. */
static inline int owl_health_from_light(uint32_t rgb) {
    const int r = (int)(rgb >> 16 & 0xff), g = (int)(rgb >> 8 & 0xff), b = (int)(rgb & 0xff);
    if (b > 8 || r + g < 240 || r + g > 270) return -1;
    return g * 1000 / 255;
}
/* The magazine as per mille of a full one (size 0: unknown, the fullest seen counts as full). */
static inline int owl_ammo_permille(int magazine, int size, int fullest) {
    const int full = size > 0 ? size : fullest;
    if (magazine <= 0 || full <= 0) return 0;
    return magazine >= full ? 1000 : magazine * 1000 / full;
}

/* Learns per weapon resource whether a held trigger keeps firing. Fed every pad sample with R2's
 * state and the count of the player's shots so far. */
enum { OWL_CADENCE_SLOTS = 16 };
typedef struct {
    struct { uintptr_t resource; uint8_t learned; } slot[OWL_CADENCE_SLOTS];
    unsigned next;
    int held, hold_shots;
    uint64_t hold_start_us, last_shot_us, shots_seen;
    int rate_hz; /* the last measured automatic rate */
} OwlCadence;

static inline int owl_cadence_learned(const OwlCadence *c, uintptr_t resource) {
    for (int i = 0; i < OWL_CADENCE_SLOTS; ++i)
        if (resource && c->slot[i].resource == resource) return c->slot[i].learned;
    return 0;
}
static inline void owl_cadence_learn(OwlCadence *c, uintptr_t resource, int learned) {
    if (!resource) return;
    for (int i = 0; i < OWL_CADENCE_SLOTS; ++i)
        if (c->slot[i].resource == resource) { c->slot[i].learned = (uint8_t)learned; return; }
    c->slot[c->next].resource = resource;
    c->slot[c->next].learned = (uint8_t)learned;
    c->next = (c->next + 1) % OWL_CADENCE_SLOTS;
}
/* Two shots in one pull less than 400 ms apart: automatic. One shot in a pull held over half a
 * second: one per pull. Returns the automatic rate while it keeps firing (0 when not firing). */
static inline int owl_cadence_update(OwlCadence *c, uintptr_t resource, int r2_held, uint64_t shots, uint64_t now_us) {
    if (r2_held && !c->held) { c->held = 1; c->hold_shots = 0; c->hold_start_us = now_us; }
    if (shots != c->shots_seen) {
        const uint64_t added = shots - c->shots_seen;
        c->shots_seen = shots;
        if (c->held) {
            if (c->hold_shots > 0 && c->last_shot_us && now_us - c->last_shot_us < 400000) {
                const uint64_t gap = (now_us - c->last_shot_us) / (added ? added : 1);
                const int rate = gap ? (int)(1000000 / gap) : 30;
                /* Steps of 3 Hz or more only: the pad is not sent a new buzz for every jitter. */
                if (rate - c->rate_hz >= 3 || c->rate_hz - rate >= 3) c->rate_hz = rate;
                owl_cadence_learn(c, resource, 2);
            }
            c->hold_shots += (int)added;
        }
        c->last_shot_us = now_us;
    }
    if (!r2_held && c->held) {
        if (c->hold_shots == 1 && now_us - c->hold_start_us >= 500000 && owl_cadence_learned(c, resource) != 2)
            owl_cadence_learn(c, resource, 1);
        c->held = 0;
    }
    const int firing = c->held && c->hold_shots >= 2 && now_us - c->last_shot_us < 250000;
    return firing ? (c->rate_hz > 0 ? c->rate_hz : 10) : 0;
}
#endif
