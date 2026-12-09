/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL fork: DualSense adaptive trigger effects (fixed effects: a weapon "break point" on R2 and
 * a firm pull on L2). The 47-byte effects block and the trigger modes follow SpartanPort's
 * src/dualsense.h (github.com/FelipePrado0/SpartanPort, GPL-2.0-or-later). Only the two trigger
 * enable bits are set, so SDL's rumble and light bar are left alone. Send with
 * SDL_SendGamepadEffect to an SDL_GAMEPAD_TYPE_PS5 pad. No SDL here: tests include this alone. */
#ifndef OWL_PAD_DUALSENSE_H
#define OWL_PAD_DUALSENSE_H
#include <stdint.h>
#include <string.h>

enum {
    DS_EFFECTS_SIZE = 47,
    DS_ENABLE_RIGHT_TRIGGER = 0x04, DS_ENABLE_LEFT_TRIGGER = 0x08,
    DS_RIGHT_TRIGGER = 10, DS_LEFT_TRIGGER = 21, DS_TRIGGER_SIZE = 11,
    DS_MODE_OFF = 0x05, DS_MODE_FEEDBACK = 0x21, DS_MODE_WEAPON = 0x25,
    DS_LEVELS = 4, /* 0 off, 1 light, 2 medium, 3 strong */
};

/* Resistance from `position` (0..9 along the pull) to the end; strength 1..8. */
static inline void ds_feedback(uint8_t *block, int position, int strength) {
    uint32_t zones = 0, forces = 0;
    for (int i = position; i < 10; ++i) {
        zones |= 1u << i;
        forces |= (uint32_t)(strength - 1) << (3 * i);
    }
    block[0] = DS_MODE_FEEDBACK;
    block[1] = (uint8_t)zones; block[2] = (uint8_t)(zones >> 8);
    for (int i = 0; i < 4; ++i) block[3 + i] = (uint8_t)(forces >> (8 * i));
}

/* A wall from `start` (2..7) that gives way at `end` (start+1..8); strength 1..8. */
static inline void ds_weapon(uint8_t *block, int start, int end, int strength) {
    const uint32_t zones = (1u << start) | (1u << end);
    block[0] = DS_MODE_WEAPON;
    block[1] = (uint8_t)zones; block[2] = (uint8_t)(zones >> 8);
    block[3] = (uint8_t)(strength - 1);
}

/* The whole effects block of a level; out of range counts as off. */
static inline void ds_trigger_packet(uint8_t packet[DS_EFFECTS_SIZE], int level) {
    static const int weapon_strength[DS_LEVELS] = {0, 3, 5, 8};
    static const int aim_strength[DS_LEVELS] = {0, 2, 3, 5};
    memset(packet, 0, DS_EFFECTS_SIZE);
    packet[0] = DS_ENABLE_RIGHT_TRIGGER | DS_ENABLE_LEFT_TRIGGER;
    if (level <= 0 || level >= DS_LEVELS) {
        packet[DS_RIGHT_TRIGGER] = DS_MODE_OFF;
        packet[DS_LEFT_TRIGGER] = DS_MODE_OFF;
        return;
    }
    ds_weapon(packet + DS_RIGHT_TRIGGER, 2, 5, weapon_strength[level]);
    ds_feedback(packet + DS_LEFT_TRIGGER, 3, aim_strength[level]);
}
#endif
