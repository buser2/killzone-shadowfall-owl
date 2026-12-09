/* Gyro aiming math (src/pad_gyro.h).
 *   clang -std=c11 -O2 -Wall -Wextra -Werror -Isrc tests/test_pad_gyro.c -o out/gyro-test */
#include "pad_gyro.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL: %s (line %d)\n", #x, __LINE__); exit(1); } } while (0)
#define NEAR(a, b) ((a) - (b) < 1e-5f && (b) - (a) < 1e-5f)
int main(void) {
    float out[2];
    const float turn_left[3] = {0.0f, 1.0f, 0.0f}, tilt_up[3] = {0.5f, 0.0f, 0.0f};
    const float noise[3] = {0.005f, -0.01f, 0.3f};
    gyro_look(turn_left, GYRO_OFF, 1, 1.0f, 0, 1.0f, 1.0f, out);
    CHECK(out[0] == 0.0f && out[1] == 0.0f);
    gyro_look(turn_left, GYRO_WHILE_AIMING, 0, 1.0f, 0, 1.0f, 1.0f, out);
    CHECK(out[0] == 0.0f && out[1] == 0.0f);
    gyro_look(turn_left, GYRO_WHILE_AIMING, 1, 1.0f, 0, 1.0f, 1.0f, out);
    CHECK(NEAR(out[0], -0.5f) && out[1] == 0.0f);            /* turning left looks left */
    gyro_look(turn_left, GYRO_ALWAYS, 0, 2.0f, 0, 1.0f, 1.0f, out);
    CHECK(NEAR(out[0], -1.0f));                               /* sensitivity scales */
    gyro_look(tilt_up, GYRO_ALWAYS, 0, 1.0f, 0, 1.0f, 1.0f, out);
    CHECK(out[0] == 0.0f && NEAR(out[1], 0.25f));             /* tilting up looks up */
    gyro_look(tilt_up, GYRO_ALWAYS, 0, 1.0f, 1, 1.0f, 1.0f, out);
    CHECK(NEAR(out[1], -0.25f));                              /* inverted */
    gyro_look(tilt_up, GYRO_ALWAYS, 0, 1.0f, 0, 1.0f, -1.0f, out);
    CHECK(NEAR(out[1], -0.25f));                              /* axis sign */
    gyro_look(noise, GYRO_ALWAYS, 0, 4.0f, 0, 1.0f, 1.0f, out);
    CHECK(out[0] == 0.0f && out[1] == 0.0f);                  /* noise and roll ignored */
    gyro_look(turn_left, 3, 1, 1.0f, 0, 1.0f, 1.0f, out);
    CHECK(out[0] == 0.0f && out[1] == 0.0f);                  /* unknown mode: off */
    puts("PASS: gyro aiming");
    return 0;
}
