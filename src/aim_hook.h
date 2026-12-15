/* SPDX-License-Identifier: GPL-2.0-or-later
 * OWL aiming controls: the game's look input ramp, its aim assist and the sprint turn speed.
 * Adapted from pearlxcore/KillzoneShadowFall-PC (src/kzsf_aim_controls_win.h and
 * src/kzsf_sprint_turn_win.h, commit a9e065de, GPL-2.0-or-later; author Izat Emir). */
#ifndef GOW3_AIM_HOOK_H
#define GOW3_AIM_HOOK_H
#include <stdint.h>
#include "signature.h"

/* Killzone Shadow Fall CUSA00190 01.81. The player's look path, in the order the game runs it:
 * the look input routine (0x8ee040, OWL's mouse/stick look adds its input there), then the
 * joystick look function 0xb87dd0 (called at 0xb8aef4 and 0xb87c44): it asks IsSprinting
 * (0xb363f0); sprinting, it scales both axes by SprintAimSpeedFactor and runs DelayCurve on them;
 * else it calls 0xe4c160, which runs DelayCurve on both axes, scales them, then asks for a target
 * and adds the aim assist (slowdown and tracking) to both. The handlers below check return
 * addresses of 01.81, so each site must sit where 01.81 has it, or the feature stays off.
 *
 * DelayCurve (0xe4aa40, "push rbp"): limits how fast the look input may rise, so a quick mouse
 * flick or stick push loses part of its turn. Shared with other users (vehicles, UI), so only its
 * four calls in the player's look path return at once; everything else replays "push rbp". */
static const Gow3Signature gow3_ramp_site = {
    "55 48 89 e5 41 57 41 56 41 54 53 48 83 ec 30 c5 fa 11 4d bc 49 89 d6 49 89 f7 c5 f8 28 d8 4c 8b 25 ?? ?? ?? ??", 0};
enum { GOW3_RAMP_SITE = 0xe4aa40 };
/* Return addresses of the four calls: in 0xe4c160 (whose own caller returns to 0xb87f42), and in
 * 0xb87dd0's sprint branch (whose caller returns to 0xb8aef9 or 0xb87c49). */
static inline int gow3_ramp_own_call(uintptr_t base, uintptr_t ret, uintptr_t outer) {
    if (ret == base + 0xe4c1c8 || ret == base + 0xe4c1e6) return outer == base + 0xb87f42;
    if (ret == base + 0xb87e98 || ret == base + 0xb87eba) return outer == base + 0xb8aef9 || outer == base + 0xb87c49;
    return 0;
}

/* Aim assist: "mov r13,rdi" (0xe4c22d, 3 bytes) in 0xe4c160, after both DelayCurve calls and
 * before the target query (call 0xfe0ac0). Off: jump to the function's stack-cookie check at
 * 0xe4c4c9 (which expects rax = the cookie's slot, [image+0x185e558]), skipping the slowdown and
 * the tracking; the input keeps its ramped, scaled value. One switch covers both. Zoom-snap and
 * shoot assists outside 0xe4c160 are not touched. */
static const Gow3Signature gow3_assist_site = {
    "c4 c1 7a 11 45 00 49 89 fd 4c 89 fe e8 ?? ?? ?? ?? 48 8d 8d 6c ff ff ff 4c 8d 45 88", 6};
static const Gow3Signature gow3_assist_exit_site = {
    "c5 fa 10 85 64 ff ff ff c4 c1 7a 58 06 c4 c1 7a 11 06 48 8b 00 48 3b 45 d0 75 12", 18};
enum { GOW3_ASSIST_SITE = 0xe4c22d, GOW3_ASSIST_EXIT = 0xe4c4c9, GOW3_ASSIST_COOKIE_SLOT = 0x185e558,
       GOW3_ASSIST_LENGTH = 3 };

/* Sprint turn: "test al,al; jne +0x0e" (0xb87e1a) right after IsSprinting in 0xb87dd0. Sprinting,
 * the heading input at [r14] is multiplied by percent/100 before the game's own
 * SprintAimSpeedFactor cut; the handler then replays the test and the branch. */
static const Gow3Signature gow3_sprint_site = {
    "4c 89 ff e8 ?? ?? ?? ?? 84 c0 75 0e 41 83 bf d0 0a 00 00 00 0f 8e a9 00 00 00 49 8b 87 d0 01 00 00 "
    "c5 fa 10 80 dc 03 00 00", 8};
enum { GOW3_SPRINT_SITE = 0xb87e1a, GOW3_SPRINT_TAKEN = 0xb87e2c, GOW3_SPRINT_NOT_TAKEN = 0xb87e1e };
/* EFLAGS after "test al,al" (CF=OF=0, ZF, SF, PF; AF undefined, left as is). */
static inline uint32_t gow3_test_al_flags(uint32_t flags, unsigned char al) {
    unsigned parity = al;
    parity ^= parity >> 4; parity ^= parity >> 2; parity ^= parity >> 1;
    return (flags & ~0x8c5u) | (al ? 0u : 0x40u) | (al & 0x80u) | ((parity & 1u) ? 0u : 4u);
}
#endif
