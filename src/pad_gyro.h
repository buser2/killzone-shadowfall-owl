/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL fork: gyro aiming. The controller's turn rate (SDL gyro, rad/s: x pitch, y yaw, z roll)
 * becomes look input for the game's look routine (src/mouse_hook.h, the same path as the direct
 * mouse): x right, y up, 1.0 = the gamepad stick's full deflection. GYRO_FULL_RATE rad/s at
 * sensitivity 1 gives that full deflection. No SDL here: tests include this alone. */
#ifndef OWL_PAD_GYRO_H
#define OWL_PAD_GYRO_H

enum { GYRO_OFF = 0, GYRO_WHILE_AIMING = 1, GYRO_ALWAYS = 2 };
#define GYRO_FULL_RATE 2.0f   /* rad/s, about 115 degrees per second */
#define GYRO_DEAD_RATE 0.012f /* rad/s: below this the pad counts as still (sensor noise) */

/* Look input for one sample. mode GYRO_*, aiming: L2 held, sens 0.2..4, invert_y flips up/down,
 * sign_x/sign_y scale each axis (1 by default; negative flips it). */
static inline void gyro_look(const float rate[3], int mode, int aiming, float sens, int invert_y,
                             float sign_x, float sign_y, float out[2]) {
    out[0] = out[1] = 0.0f;
    if (mode == GYRO_OFF || (mode == GYRO_WHILE_AIMING && !aiming) || mode > GYRO_ALWAYS) return;
    float pitch = rate[0], yaw = rate[1];
    if (pitch > -GYRO_DEAD_RATE && pitch < GYRO_DEAD_RATE) pitch = 0.0f;
    if (yaw > -GYRO_DEAD_RATE && yaw < GYRO_DEAD_RATE) yaw = 0.0f;
    const float gain = sens / GYRO_FULL_RATE;
    /* Yaw is positive turning left (counter-clockwise seen from above): look left. Pitch is
     * positive tilting the front up: look up. */
    out[0] = -yaw * gain * sign_x;
    out[1] = (invert_y ? -pitch : pitch) * gain * sign_y;
}
#endif
