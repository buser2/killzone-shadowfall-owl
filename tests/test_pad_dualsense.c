/* Byte layout of the adaptive trigger packet (src/pad_dualsense.h).
 *   clang -std=c11 -O2 -Wall -Wextra -Werror -Isrc tests/test_pad_dualsense.c -o out/ds-test */
#include "pad_dualsense.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL: %s (line %d)\n", #x, __LINE__); exit(1); } } while (0)
int main(void) {
    uint8_t p[DS_EFFECTS_SIZE];
    for (int level = -1; level <= DS_LEVELS; ++level) {
        ds_trigger_packet(p, level);
        CHECK(p[0] == 0x0c);
        for (int i = 1; i < DS_RIGHT_TRIGGER; ++i) CHECK(p[i] == 0);
        for (int i = DS_LEFT_TRIGGER + DS_TRIGGER_SIZE; i < DS_EFFECTS_SIZE; ++i) CHECK(p[i] == 0);
    }
    ds_trigger_packet(p, 0);
    CHECK(p[DS_RIGHT_TRIGGER] == DS_MODE_OFF && p[DS_LEFT_TRIGGER] == DS_MODE_OFF);
    ds_trigger_packet(p, 2);
    /* R2: the same smooth resistance as L2. */
    CHECK(memcmp(p + DS_RIGHT_TRIGGER, p + DS_LEFT_TRIGGER, DS_TRIGGER_SIZE) == 0);
    /* L2: zones 3..9, each force 3 (value 2 in three bits). */
    CHECK(p[21] == 0x21 && p[22] == 0xf8 && p[23] == 0x03);
    const uint32_t forces = p[24] | p[25] << 8 | p[26] << 16 | (uint32_t)p[27] << 24;
    for (int i = 0; i < 10; ++i) CHECK(((forces >> (3 * i)) & 7) == (i >= 3 ? 2u : 0u));
    puts("PASS: DualSense trigger packet");
    return 0;
}
