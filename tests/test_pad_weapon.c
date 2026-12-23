/* OWL DualSense extras: trigger effect bytes (src/pad_dualsense.h) and the weapon logic
 * (src/pad_weapon.h) on fake guest memory.
 *   clang -std=c11 -O2 -Wall -Wextra -Werror -Isrc tests/test_pad_weapon.c -o out/pad-weapon-test */
#include "pad_weapon.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL: %s (line %d)\n", #x, __LINE__); exit(1); } } while (0)

/* Fake guest: one buffer; "image" is its first half, heap objects the second. */
static unsigned char mem[0x8000];
#define BASE ((uintptr_t)mem)
#define IMAGE_SIZE 0x4000u
static int fake_read(uintptr_t address, void *out, size_t size) {
    if (address < BASE || address + size > BASE + sizeof(mem)) return 0;
    memcpy(out, (const void *)address, size);
    return 1;
}
static void put64(uintptr_t at, uint64_t v) { memcpy((void *)at, &v, 8); }
static void put32(uintptr_t at, uint32_t v) { memcpy((void *)at, &v, 4); }

/* Builds: ejector (heap) -> resource (heap) whose vtable (image) has an RTTI getter (image) pointing
 * at a descriptor (image) with the class name at +name_at; WeaponId; AmmoResource; ammo state. */
static uintptr_t build(const char *class_name, unsigned name_at, const char *weapon_id, int magazine_size,
                       float charge, int magazine, int reserve, int getter_ok) {
    memset(mem, 0, sizeof(mem));
    const uintptr_t vt_res = BASE + 0x100, getter = BASE + 0x200, desc = BASE + 0x300, name = BASE + 0x400;
    const uintptr_t vt_ej = BASE + 0x500, ammo_getter = BASE + 0x600, id_text = BASE + 0x700;
    const uintptr_t ejector = BASE + 0x4000, resource = BASE + 0x4400, ammo_res = BASE + 0x5000, ammo = BASE + 0x5100;
    put64(vt_res, getter);
    const int32_t rel = (int32_t)(desc - (getter + 7));
    unsigned char code[8] = {0x48, 0x8d, 0x05, 0, 0, 0, 0, 0xc3};
    memcpy(code + 3, &rel, 4);
    memcpy((void *)getter, code, 8);
    if (class_name) { strcpy((char *)name, class_name); put64(desc + name_at, name); }
    put64(vt_ej + OWL_EJECTOR_AMMO_GETTER, ammo_getter);
    memcpy((void *)ammo_getter, getter_ok ? "\x48\x8b\x47\x60\xc3" : "\x48\x8b\x47\x68\xc3", 5);
    put64(ejector, vt_ej);
    put64(ejector + OWL_EJECTOR_RESOURCE, resource);
    put64(ejector + OWL_EJECTOR_AMMO, ammo);
    put64(ejector + OWL_EJECTOR_OWNER, BASE + 0x6048);
    put64(resource, vt_res);
    if (weapon_id) { strcpy((char *)id_text, weapon_id); put64(resource + OWL_RES_WEAPON_ID, id_text); }
    put32(resource + OWL_RES_AMMO_PER_SHOT, 1);
    memcpy((void *)(resource + OWL_RES_CHARGE_TIME), &charge, 4);
    put64(resource + OWL_RES_AMMO_RESOURCE, ammo_res);
    put32(ammo_res + OWL_AMMORES_MAGAZINE, (uint32_t)magazine_size);
    put32(ammo_res + OWL_AMMORES_LOW, 5);
    put32(ammo + OWL_AMMO_MAGAZINE, (uint32_t)magazine);
    put32(ammo + OWL_AMMO_RESERVE, (uint32_t)reserve);
    return ejector;
}

static void effects(void) {
    uint8_t b[DS_TRIGGER_SIZE];
    /* Weapon: zones 3 and 6, strength 5 -> 4. */
    ds_effect_weapon(b, 3, 6, 5);
    CHECK(b[0] == 0x25 && b[1] == 0x48 && b[2] == 0x00 && b[3] == 4);
    for (int i = 4; i < DS_TRIGGER_SIZE; ++i) CHECK(b[i] == 0);
    /* Out of range -> Off, never a partial effect. */
    static const int bad[][3] = {{1, 5, 3}, {8, 9, 3}, {4, 4, 3}, {4, 9, 3}, {4, 6, 0}, {4, 6, 9}};
    for (size_t k = 0; k < sizeof(bad) / sizeof(bad[0]); ++k) {
        memset(b, 0xee, sizeof(b));
        ds_effect_weapon(b, bad[k][0], bad[k][1], bad[k][2]);
        CHECK(b[0] == DS_MODE_OFF);
        for (int i = 1; i < DS_TRIGGER_SIZE; ++i) CHECK(b[i] == 0);
    }
    /* Vibration: zones 3..9, amplitude 3 (2 in three bits), 12 Hz at byte 9. */
    ds_effect_vibration(b, 3, 3, 12);
    CHECK(b[0] == 0x26 && b[1] == 0xf8 && b[2] == 0x03 && b[9] == 12 && b[7] == 0 && b[8] == 0 && b[10] == 0);
    const uint32_t amp = b[3] | b[4] << 8 | b[5] << 16 | (uint32_t)b[6] << 24;
    for (int i = 0; i < 10; ++i) CHECK(((amp >> (3 * i)) & 7) == (i >= 3 ? 2u : 0u));
    ds_effect_vibration(b, 3, 3, 0);
    CHECK(b[0] == DS_MODE_OFF);
    ds_effect_vibration(b, 10, 3, 5);
    CHECK(b[0] == DS_MODE_OFF);
    /* Feedback matches the even level's bytes. */
    uint8_t p[DS_EFFECTS_SIZE];
    ds_trigger_packet(p, 2);
    ds_effect_feedback(b, 3, 3);
    CHECK(!memcmp(b, p + DS_RIGHT_TRIGGER, DS_TRIGGER_SIZE));
    ds_effect_feedback(b, 3, 9);
    CHECK(b[0] == DS_MODE_OFF);
    /* A triggers packet touches only the trigger bytes and their enable bits. */
    uint8_t r[DS_TRIGGER_SIZE], l[DS_TRIGGER_SIZE];
    ds_effect_weapon(r, 4, 6, 4);
    ds_effect_feedback(l, 2, 2);
    ds_triggers_packet(p, r, l);
    CHECK(p[0] == 0x0c && p[1] == 0);
    for (int i = 2; i < DS_RIGHT_TRIGGER; ++i) CHECK(p[i] == 0);
    for (int i = DS_LEFT_TRIGGER + DS_TRIGGER_SIZE; i < DS_EFFECTS_SIZE; ++i) CHECK(p[i] == 0);
    CHECK(!memcmp(p + DS_RIGHT_TRIGGER, r, DS_TRIGGER_SIZE) && !memcmp(p + DS_LEFT_TRIGGER, l, DS_TRIGGER_SIZE));
    /* Player lights: only byte 1 bit 0x10 and byte 43 (instant switch). */
    ds_player_lights_packet(p, 0x07);
    for (int i = 0; i < DS_EFFECTS_SIZE; ++i)
        CHECK(p[i] == (i == 1 ? 0x10 : i == 43 ? 0x27 : 0));
    ds_player_lights_packet(p, 0xff);
    CHECK(p[43] == 0x3f);
    CHECK(ds_sdl_player_lights(0) == 0x04 && ds_sdl_player_lights(1) == 0x0a && ds_sdl_player_lights(-1) == 0);
    CHECK(ds_sdl_player_lights(7) == 0x04);
}

static void profiles(void) {
    /* Every class at every level gives only the four official modes, within limits. */
    for (int w = 0; w < OWL_WEAPON_COUNT; ++w)
        for (int level = -1; level <= 4; ++level)
            for (int hz = 0; hz <= 60; hz += 15) {
                uint8_t r[DS_TRIGGER_SIZE], l[DS_TRIGGER_SIZE];
                owl_trigger_blocks(w, level, hz, r, l);
                const uint8_t *blocks[2] = {r, l};
                for (int k = 0; k < 2; ++k) {
                    const uint8_t m = blocks[k][0];
                    CHECK(m == DS_MODE_OFF || m == DS_MODE_FEEDBACK || m == DS_MODE_WEAPON || m == DS_MODE_VIBRATION);
                    if (level < 1 || level > 3) CHECK(m == DS_MODE_OFF);
                    if (m == DS_MODE_VIBRATION) CHECK(blocks[k][9] >= 4 && blocks[k][9] <= 40);
                    if (m == DS_MODE_WEAPON) CHECK(blocks[k][3] <= 7);
                }
                if (level >= 1 && level <= 3) CHECK(l[0] == DS_MODE_FEEDBACK); /* L2: a light even pull */
            }
    uint8_t r[DS_TRIGGER_SIZE], l[DS_TRIGGER_SIZE], r2[DS_TRIGGER_SIZE];
    owl_trigger_blocks(OWL_WEAPON_PISTOL, 2, 0, r, l);
    CHECK(r[0] == DS_MODE_WEAPON);
    owl_trigger_blocks(OWL_WEAPON_SHOTGUN, 3, 0, r, l);
    CHECK(r[0] == DS_MODE_WEAPON && r[3] == 7);
    /* An automatic buzzes only while it fires; a pistol never does. */
    owl_trigger_blocks(OWL_WEAPON_RIFLE, 2, 0, r, l);
    CHECK(r[0] == DS_MODE_FEEDBACK);
    owl_trigger_blocks(OWL_WEAPON_RIFLE, 2, 11, r, l);
    CHECK(r[0] == DS_MODE_VIBRATION && r[9] == 11);
    owl_trigger_blocks(OWL_WEAPON_RIFLE, 2, 100, r, l);
    CHECK(r[9] == 30);
    owl_trigger_blocks(OWL_WEAPON_PISTOL, 2, 11, r2, l);
    CHECK(r2[0] == DS_MODE_WEAPON);
    /* Unknown feels like the even pull of the same level. */
    uint8_t p[DS_EFFECTS_SIZE];
    for (int level = 1; level <= 3; ++level) {
        owl_trigger_blocks(OWL_WEAPON_UNKNOWN, level, 0, r, l);
        ds_trigger_packet(p, level);
        CHECK(!memcmp(r, p + DS_RIGHT_TRIGGER, DS_TRIGGER_SIZE));
    }
    /* Stronger levels never feel lighter. */
    for (int w = 0; w < OWL_WEAPON_COUNT; ++w) {
        int last = -1;
        for (int level = 1; level <= 3; ++level) {
            owl_trigger_blocks(w, level, 0, r, l);
            /* Weapon: byte 3; Feedback / Vibration: the force of zone 9 (bits 27..29). */
            const uint32_t zones = r[3] | r[4] << 8 | r[5] << 16 | (uint32_t)r[6] << 24;
            const int s = r[0] == DS_MODE_WEAPON ? r[3] : r[0] == DS_MODE_OFF ? -1 : (int)(zones >> 27 & 7);
            CHECK(r[0] != DS_MODE_OFF);
            CHECK(s >= last);
            last = s;
        }
    }
}

static void weapons(void) {
    OwlWeaponInfo w;
    /* The class name is believed at +0x18 or +0x58, and only from the list. */
    uintptr_t e = build("ShotGunEjectorResource", 0x18, "lsr44_alt", 8, 0.0f, 6, 20, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w));
    CHECK(!strcmp(w.class_name, "ShotGunEjectorResource") && !strcmp(w.weapon_id, "lsr44_alt"));
    CHECK(w.magazine_size == 8 && w.low_warning == 5 && w.ammo_per_shot == 1 && w.ammo_readable);
    CHECK(owl_weapon_class(&w, 0) == OWL_WEAPON_SHOTGUN);
    e = build("ChargingBulletEjectorResource", 0x58, NULL, 30, 0.0f, 30, 90, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && owl_weapon_class(&w, 0) == OWL_WEAPON_SNIPER);
    CHECK(w.weapon_id[0] == 0);
    e = build("SomethingElse", 0x18, NULL, 30, 0.0f, 30, 90, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && w.class_name[0] == 0);
    CHECK(owl_weapon_class(&w, 0) == OWL_WEAPON_UNKNOWN);
    CHECK(owl_weapon_class(&w, 2) == OWL_WEAPON_RIFLE && owl_weapon_class(&w, 1) == OWL_WEAPON_PISTOL);
    /* Name at an offset not tried: not believed. */
    e = build("ShotGunEjectorResource", 0x20, NULL, 30, 0.0f, 30, 90, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && w.class_name[0] == 0);
    /* Ignored ejectors (the OWL drone's taser). */
    e = build("TaserEjectorResource", 0x18, NULL, 0, 0.0f, 0, 0, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && owl_weapon_class(&w, 0) == OWL_WEAPON_IGNORE);
    /* Words in the WeaponId, then the numbers. */
    e = build("BulletEjectorResource", 0x18, "Weapons/Pistol_M224", 12, 0.0f, 12, 40, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && owl_weapon_class(&w, 2) == OWL_WEAPON_PISTOL);
    e = build("DiscreteAmmoEjectorResource", 0x18, "x", 30, 1.5f, 30, 40, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && w.weapon_id[0] == 0); /* 1 char: not a name */
    CHECK(owl_weapon_class(&w, 0) == OWL_WEAPON_SNIPER);
    e = build("ContinuousAmmoEjectorResource", 0x18, NULL, 100, 0.0f, 100, 300, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && owl_weapon_class(&w, 0) == OWL_WEAPON_LMG);
    e = build("DiscreteAmmoEjectorResource", 0x18, NULL, 6, 0.0f, 6, 30, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && owl_weapon_class(&w, 1) == OWL_WEAPON_SHOTGUN);
    /* Ammo: read through the known getter only, and only while the resource is the same. */
    int m = -1, r = -1;
    e = build("BulletEjectorResource", 0x18, NULL, 30, 0.0f, 17, 90, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && owl_weapon_ammo(&w, fake_read, &m, &r) && m == 17 && r == 90);
    put64(e + OWL_EJECTOR_RESOURCE, BASE + 0x4800);
    CHECK(!owl_weapon_ammo(&w, fake_read, &m, &r));
    e = build("BulletEjectorResource", 0x18, NULL, 30, 0.0f, 17, 90, 0);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && !w.ammo_readable && !owl_weapon_ammo(&w, fake_read, &m, &r));
    /* Garbage numbers are dropped, unreadable pointers fail. */
    e = build("BulletEjectorResource", 0x18, NULL, 5000, -1.0f, 17, 90, 1);
    CHECK(owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w) && w.magazine_size == 0 && w.charge_time == 0.0f);
    CHECK(!owl_weapon_info(0, BASE, IMAGE_SIZE, fake_read, &w));
    CHECK(!owl_weapon_info(BASE + 0x7ff8, BASE, IMAGE_SIZE, fake_read, &w));
    e = build("BulletEjectorResource", 0x18, NULL, 30, 0.0f, 17, 90, 1);
    put64(e, BASE + 0x5000); /* the ejector's vtable outside the image: not an ejector */
    CHECK(!owl_weapon_info(e, BASE, IMAGE_SIZE, fake_read, &w));
    /* Owner: [ejector+0x78] - 0x48. */
    e = build("BulletEjectorResource", 0x18, NULL, 30, 0.0f, 17, 90, 1);
    CHECK(owl_ejector_owner(e, fake_read) == BASE + 0x6000);
    put64(e + OWL_EJECTOR_OWNER, 0);
    CHECK(owl_ejector_owner(e, fake_read) == 0);
    /* The signature fits the matcher (64 bytes at most) and starts at "push rbp". */
    int pattern[GOW3_SIGNATURE_MAX];
    CHECK(gow3_signature_parse(owl_weapon_shot_site.pattern, pattern) == 64 && pattern[0] == 0x55 && owl_weapon_shot_site.at == 0);
}

static void lights(void) {
    CHECK(owl_lights_bar(0) == 0 && owl_lights_bar(-5) == 0);
    CHECK(owl_lights_bar(1) == 0x01 && owl_lights_bar(200) == 0x01 && owl_lights_bar(201) == 0x03);
    CHECK(owl_lights_bar(999) == 0x1f && owl_lights_bar(1000) == 0x1f && owl_lights_bar(5000) == 0x1f);
    CHECK(owl_health_from_light(0x00ff00) == 1000 && owl_health_from_light(0xff0000) == 0);
    CHECK(owl_health_from_light(0x14ea00) == 0xea * 1000 / 255); /* 20,234,0 from a 01.81 log */
    CHECK(owl_health_from_light(0x005aff) == -1 && owl_health_from_light(0xffffff) == -1 && owl_health_from_light(0) == -1);
    CHECK(owl_ammo_permille(15, 30, 0) == 500 && owl_ammo_permille(0, 30, 0) == 0 && owl_ammo_permille(40, 30, 0) == 1000);
    CHECK(owl_ammo_permille(5, 0, 10) == 500 && owl_ammo_permille(5, 0, 0) == 0);
}

static void cadence(void) {
    OwlCadence c;
    memset(&c, 0, sizeof(c));
    const uintptr_t rifle = 0x1000, pistol = 0x2000;
    uint64_t t = 1000000, shots = 0;
    /* Pull and hold: shots every 100 ms -> automatic at about 10 Hz while firing. */
    int hz = owl_cadence_update(&c, rifle, 1, shots, t);
    CHECK(hz == 0);
    for (int i = 0; i < 5; ++i) { t += 100000; hz = owl_cadence_update(&c, rifle, 1, ++shots, t); }
    CHECK(owl_cadence_learned(&c, rifle) == 2 && hz >= 9 && hz <= 11);
    t += 300000;
    CHECK(owl_cadence_update(&c, rifle, 1, shots, t) == 0); /* still held, no more shots: not firing */
    owl_cadence_update(&c, rifle, 0, shots, t);
    /* One shot per pull, held 600 ms: single shot. */
    owl_cadence_update(&c, pistol, 1, shots, t += 10000);
    owl_cadence_update(&c, pistol, 1, ++shots, t += 10000);
    owl_cadence_update(&c, pistol, 1, shots, t += 600000);
    owl_cadence_update(&c, pistol, 0, shots, t += 10000);
    CHECK(owl_cadence_learned(&c, pistol) == 1);
    /* Quick taps (released in between) never make it automatic. */
    for (int i = 0; i < 4; ++i) {
        owl_cadence_update(&c, pistol, 1, shots, t += 50000);
        owl_cadence_update(&c, pistol, 1, ++shots, t += 20000);
        owl_cadence_update(&c, pistol, 0, shots, t += 50000);
    }
    CHECK(owl_cadence_learned(&c, pistol) == 1 && owl_cadence_learned(&c, rifle) == 2);
    /* Small rate jitter does not change the rate given out. */
    owl_cadence_update(&c, rifle, 1, shots, t += 10000);
    int last = 0;
    for (int i = 0; i < 6; ++i) {
        t += i & 1 ? 95000 : 105000;
        last = owl_cadence_update(&c, rifle, 1, ++shots, t);
    }
    CHECK(last >= 9 && last <= 11);
    /* The table keeps the newest 16 resources. */
    for (uintptr_t k = 1; k <= 20; ++k) owl_cadence_learn(&c, 0x10000 + k, 2);
    CHECK(owl_cadence_learned(&c, 0x10000 + 20) == 2 && owl_cadence_learned(&c, 0x10000 + 1) == 0);
    CHECK(owl_cadence_learned(&c, 0) == 0);
}

int main(void) {
    effects();
    profiles();
    weapons();
    lights();
    cadence();
    puts("PASS: DualSense weapon triggers and lights");
    return 0;
}
