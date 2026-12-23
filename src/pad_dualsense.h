/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL fork: DualSense adaptive trigger effects (fixed effects: the same even
 * resistance on L2 and R2). The 47-byte effects block and the trigger modes follow SpartanPort's
 * src/dualsense.h (github.com/FelipePrado0/SpartanPort, GPL-2.0-or-later). Only the two trigger
 * enable bits are set, so SDL's rumble and light bar are left alone. Send with
 * SDL_SendGamepadEffect to an SDL_GAMEPAD_TYPE_PS5 pad. No SDL here: tests include this alone.
 *
 * The Weapon (0x25) and Vibration (0x26) layouts and their parameter limits follow the
 * documentation in Nielk1's TriggerEffectGenerator (gist 6d54cc2c00d2201ccb8c2720ad7538db, MIT,
 * (c) 2021-2022 John "Nielk1" Klein); the code here is our own. Only the four official modes are
 * built (Off, Feedback, Weapon, Vibration): the firmware's other codes are left out because some
 * of them upset the trigger until the pad is reset. The player lights byte (43, enable bit 0x10 of
 * byte 1) and SDL's player patterns follow SDL3's SDL_hidapi_ps5.c (zlib licence). */
#ifndef OWL_PAD_DUALSENSE_H
#define OWL_PAD_DUALSENSE_H
#include <stdint.h>
#include <string.h>

enum {
    DS_EFFECTS_SIZE = 47,
    DS_ENABLE_RIGHT_TRIGGER = 0x04, DS_ENABLE_LEFT_TRIGGER = 0x08,
    DS_RIGHT_TRIGGER = 10, DS_LEFT_TRIGGER = 21, DS_TRIGGER_SIZE = 11,
    DS_MODE_OFF = 0x05, DS_MODE_FEEDBACK = 0x21, DS_MODE_WEAPON = 0x25, DS_MODE_VIBRATION = 0x26,
    DS_LEVELS = 4, /* 0 off, 1 light, 2 medium, 3 strong */
    /* Byte 1 (SDL's ucEnableBits2) bit 0x10: byte 43 sets the five player lights below the
     * touchpad (bits 0x01..0x10, left to right); 0x20 there switches at once instead of fading. */
    DS_ENABLE2 = 1, DS_ENABLE2_PLAYER_LIGHTS = 0x10, DS_PLAYER_LIGHTS = 43, DS_PLAYER_LIGHTS_INSTANT = 0x20,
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

/* The whole effects block of a level; out of range counts as off. */
static inline void ds_trigger_packet(uint8_t packet[DS_EFFECTS_SIZE], int level) {
    static const int strength[DS_LEVELS] = {0, 2, 3, 5};
    memset(packet, 0, DS_EFFECTS_SIZE);
    packet[0] = DS_ENABLE_RIGHT_TRIGGER | DS_ENABLE_LEFT_TRIGGER;
    if (level <= 0 || level >= DS_LEVELS) {
        packet[DS_RIGHT_TRIGGER] = DS_MODE_OFF;
        packet[DS_LEFT_TRIGGER] = DS_MODE_OFF;
        return;
    }
    ds_feedback(packet + DS_RIGHT_TRIGGER, 3, strength[level]);
    ds_feedback(packet + DS_LEFT_TRIGGER, 3, strength[level]);
}

/* One trigger's 11 bytes. Every builder checks its limits and writes Off when they do not hold,
 * so no out-of-range value ever reaches the pad. */
static inline void ds_effect_off(uint8_t *block) {
    memset(block, 0, DS_TRIGGER_SIZE);
    block[0] = DS_MODE_OFF;
}
/* Even resistance from `position` (0..9) on; strength 1..8 (0: off). */
static inline void ds_effect_feedback(uint8_t *block, int position, int strength) {
    if (position < 0 || position > 9 || strength <= 0 || strength > 8) { ds_effect_off(block); return; }
    memset(block, 0, DS_TRIGGER_SIZE);
    ds_feedback(block, position, strength);
}
/* A wall from `start` (2..7) that gives way at `end` (start+1..8), like a gun's trigger break;
 * strength 1..8 (0: off). */
static inline void ds_effect_weapon(uint8_t *block, int start, int end, int strength) {
    if (start < 2 || start > 7 || end <= start || end > 8 || strength <= 0 || strength > 8) {
        ds_effect_off(block);
        return;
    }
    const unsigned zones = 1u << start | 1u << end;
    memset(block, 0, DS_TRIGGER_SIZE);
    block[0] = DS_MODE_WEAPON;
    block[1] = (uint8_t)zones; block[2] = (uint8_t)(zones >> 8);
    block[3] = (uint8_t)(strength - 1);
}
/* The trigger buzzes past `position` (0..9): amplitude 1..8, frequency 1..255 Hz (0: off). */
static inline void ds_effect_vibration(uint8_t *block, int position, int amplitude, int frequency) {
    if (position < 0 || position > 9 || amplitude <= 0 || amplitude > 8 || frequency <= 0 || frequency > 255) {
        ds_effect_off(block);
        return;
    }
    uint32_t zones = 0, amplitudes = 0;
    for (int i = position; i < 10; ++i) {
        zones |= 1u << i;
        amplitudes |= (uint32_t)(amplitude - 1) << (3 * i);
    }
    memset(block, 0, DS_TRIGGER_SIZE);
    block[0] = DS_MODE_VIBRATION;
    block[1] = (uint8_t)zones; block[2] = (uint8_t)(zones >> 8);
    for (int i = 0; i < 4; ++i) block[3 + i] = (uint8_t)(amplitudes >> (8 * i));
    block[9] = (uint8_t)frequency;
}
/* Both triggers' blocks in an effects packet that changes nothing else. */
static inline void ds_triggers_packet(uint8_t packet[DS_EFFECTS_SIZE], const uint8_t *right, const uint8_t *left) {
    memset(packet, 0, DS_EFFECTS_SIZE);
    packet[0] = DS_ENABLE_RIGHT_TRIGGER | DS_ENABLE_LEFT_TRIGGER;
    memcpy(packet + DS_RIGHT_TRIGGER, right, DS_TRIGGER_SIZE);
    memcpy(packet + DS_LEFT_TRIGGER, left, DS_TRIGGER_SIZE);
}
/* The player lights alone: `lights` bits 0x01..0x10, left to right. */
static inline void ds_player_lights_packet(uint8_t packet[DS_EFFECTS_SIZE], unsigned lights) {
    memset(packet, 0, DS_EFFECTS_SIZE);
    packet[DS_ENABLE2] = DS_ENABLE2_PLAYER_LIGHTS;
    packet[DS_PLAYER_LIGHTS] = (uint8_t)((lights & 0x1f) | DS_PLAYER_LIGHTS_INSTANT);
}
/* What SDL itself shows for a player index (its SetLightsForPlayerIndex): put back when the
 * player lights are handed back to SDL. Index < 0: dark. */
static inline unsigned ds_sdl_player_lights(int player_index) {
    static const uint8_t lights[7] = {0x04, 0x0a, 0x15, 0x1b, 0x1f, 0x11, 0x0e};
    return player_index < 0 ? 0u : lights[player_index % 7];
}
#endif
