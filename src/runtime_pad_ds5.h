/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL: DualSense extras (src/runtime_pad_ds5.c): adaptive triggers (even or per weapon) and the
 * player lights (ammo or health). */
#ifndef OWL_RUNTIME_PAD_DS5_H
#define OWL_RUNTIME_PAD_DS5_H
#include <stdint.h>

/* The loader's weapon hook (probe.c): the game's image, then one call per shot of the player. */
void runtime_ds5_set_image(uintptr_t base, uint64_t size);
void runtime_ds5_weapon_fired(uintptr_t ejector);
/* Whether a setting needs the player's weapon (per-weapon triggers on, or the ammo lights). */
int runtime_ds5_wants_weapon(void);
/* The colour the game last gave the light bar (scePadSetLightBar), 0xRRGGBB. */
void runtime_ds5_game_light(uint32_t rgb);
/* R2 as the game reads it (the pad, the mouse or a pad file), every sample: teaches the weapon's
 * firing rhythm (single shot or automatic). */
void runtime_ds5_note_r2(int held);
/* Every pad sample, under the pad lock, for an SDL_GAMEPAD_TYPE_PS5 pad (an SDL_Gamepad *):
 * level 0..3 (0 off, as with the menu open). */
void runtime_ds5_update(void *gamepad, int level, uint64_t now_us);
#endif
