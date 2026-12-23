/* SPDX-License-Identifier: GPL-2.0-or-later
 * Experimental third-person camera (OWL backlog B20), off by default.
 * Boom and model-view sites follow pearlxcore/KillzoneShadowFall-PC (src/kzsf_third_person.h,
 * src/kzsf_model_view_win.h, commit a9e065de, GPL-2.0-or-later); this is a smaller OWL rewrite
 * (jump stubs instead of INT3 traps, no collision, no state machine).
 * Design note: owl-tools/research/THIRDPERSON-DESIGN.md. */
#ifndef GOW3_THIRDPERSON_HOOK_H
#define GOW3_THIRDPERSON_HOOK_H
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "signature.h"
#include "free_camera_hook.h"

/* Killzone Shadow Fall CUSA00190 v01.81: every model component asks two virtual functions per
 * view whether it is drawn (0xa69c70 / 0xa69dc0 in the base vtable, 0xaa1b80 overrides the second
 * one and calls 0xa69d30 for first-person-only parts). Each asks the owning player's
 * [player+0x1d0] object "detached view?" through "mov rdi,[reg+0x1d0]; mov rax,[rdi];
 * call [rax+0xc8]" (16 bytes). Measured in game (2026-12-23, GOW3_THIRD_PERSON_DIAG): in
 * first-person play 0xa69cd6 and 0xa69dfc run once per frame each and the answer is always
 * false; 0xa69d88 does not run. The same query is used by ~40 other sites (gameplay, audio,
 * animation), so only these three call sites are redirected: the stub makes the call as the game
 * did, counts the false answers (the game is in first-person play) and, while third person is on,
 * answers true (0xa69c70 then hides the first-person arms, 0xa69dc0 draws the world body). */
enum { GOW3_THIRD_PERSON_SITES = 3, GOW3_THIRD_PERSON_LENGTH = 16, GOW3_THIRD_PERSON_STUB = 64 };
static const Gow3Signature gow3_third_person_sites[GOW3_THIRD_PERSON_SITES] = {
    /* 0xa69cd6 in 0xa69c70 */
    {"80 78 24 00 74 4d 48 8b bb d0 01 00 00 48 8b 07 ff 90 c8 00 00 00 84 c0 74 14", 6},
    /* 0xa69d88 in 0xa69d30 */
    {"80 78 24 00 74 2c 48 8b bb d0 01 00 00 48 8b 07 ff 90 c8 00 00 00 88 c1 b0 01 84 c9", 6},
    /* 0xa69dfc in 0xa69dc0 */
    {"48 85 c0 74 18 48 8b b8 d0 01 00 00 48 8b 07 ff 90 c8 00 00 00 88 c1 30 c0 84 c9 74 02", 5},
};

/* Shared with the stubs: force (1 = answer "detached"), the count of the game's own false answers
 * (first-person play), and per site the calls and those false answers (GOW3_THIRD_PERSON_DIAG
 * logs them once a second). */
typedef struct {
    volatile uint8_t force;
    uint8_t pad[3];
    volatile uint32_t first_person;
    volatile uint32_t calls[GOW3_THIRD_PERSON_SITES], plays[GOW3_THIRD_PERSON_SITES];
} Gow3ThirdPersonCell;

/* The site's 16 bytes must be "mov rdi,[rbx|rax+0x1d0]; mov rax,[rdi]; call [rax+0xc8]". */
static inline int gow3_third_person_site_ok(const unsigned char *site) {
    static const unsigned char tail[9] = {0x48, 0x8b, 0x07, 0xff, 0x90, 0xc8, 0x00, 0x00, 0x00};
    return site[0] == 0x48 && site[1] == 0x8b && (site[2] == 0xbb || site[2] == 0xb8) && site[3] == 0xd0 &&
           site[4] == 0x01 && site[5] == 0 && site[6] == 0 && !memcmp(site + 7, tail, sizeof(tail));
}

/* The stub at `out` (address out_address) for the site's original 16 bytes; 0 when the way back
 * (resume) is out of rel32 range. After the call only al is live (the game's code goes on with
 * "test al,al" or "mov cl,al"), so r11 is free. */
static inline unsigned gow3_third_person_build_stub(unsigned char *out, uintptr_t out_address, const unsigned char *site,
                                                    const Gow3ThirdPersonCell *cell, uintptr_t resume, int index) {
    static const unsigned char code[58] = {
        0, 0, 0, 0, 0, 0, 0,                      /* mov rdi,[reg+0x1d0] (the site's own) */
        0x48, 0x8b, 0x07,                         /* mov rax,[rdi] */
        0xff, 0x90, 0xc8, 0x00, 0x00, 0x00,       /* call [rax+0xc8] */
        0x49, 0xbb, 0, 0, 0, 0, 0, 0, 0, 0,       /* movabs r11,cell */
        0xf0, 0x41, 0xff, 0x43, 0,                /* lock inc dword [r11+calls[index]] */
        0x84, 0xc0,                               /* test al,al */
        0x75, 0x0a,                               /* jne +10 (the game's own "detached": not counted) */
        0xf0, 0x41, 0xff, 0x43, 0x04,             /* lock inc dword [r11+4] */
        0xf0, 0x41, 0xff, 0x43, 0,                /* lock inc dword [r11+plays[index]] */
        0x41, 0x80, 0x3b, 0x00,                   /* cmp byte [r11],0 */
        0x74, 0x02,                               /* je +2 */
        0xb0, 0x01,                               /* mov al,1 */
        0xe9, 0, 0, 0, 0};                        /* jmp resume */
    if (!gow3_third_person_site_ok(site) || index < 0 || index >= GOW3_THIRD_PERSON_SITES) return 0;
    const int64_t back = (int64_t)resume - (int64_t)(out_address + sizeof(code));
    if (back < INT32_MIN || back > INT32_MAX) return 0;
    const int32_t rel = (int32_t)back;
    const uintptr_t at = (uintptr_t)cell;
    memcpy(out, code, sizeof(code));
    memcpy(out, site, 7);
    memcpy(out + 18, &at, 8);
    out[30] = (unsigned char)(offsetof(Gow3ThirdPersonCell, calls) + 4 * index);
    out[44] = (unsigned char)(offsetof(Gow3ThirdPersonCell, plays) + 4 * index);
    memcpy(out + 54, &rel, 4);
    return sizeof(code);
}

/* Settings: GOW3_THIRD_PERSON=1 turns it on (default off: nothing is installed). Distances in
 * metres (world up is +Z): DISTANCE behind the eye, HEIGHT above it, SIDE to the right (negative:
 * left shoulder), CONVERGE: the distance ahead where the screen centre meets the game's own aim
 * line. GOW3_THIRD_PERSON_FILE: a text file polled 4 times a second, "0" first person, "1" third
 * person (scripted A/B tests and a live switch until the in-game menu has one). */
typedef struct {
    int wanted;
    float distance, height, side, converge;
    const char *file;
    int diag, nogate;  /* GOW3_THIRD_PERSON_DIAG: log once a second; GOW3_THIRD_PERSON_NOGATE: no first-person gate */
} Gow3ThirdPersonSettings;

static inline float gow3_third_person_env(const char *name, float fallback, float low, float high) {
    const char *e = getenv(name);
    if (!e || !*e) return fallback;
    const float v = strtof(e, NULL);
    return isfinite(v) ? fmaxf(low, fminf(high, v)) : fallback;
}
/* 0 when neither GOW3_THIRD_PERSON nor GOW3_THIRD_PERSON_FILE is set: then nothing is hooked. */
static inline int gow3_third_person_settings(Gow3ThirdPersonSettings *s) {
    const char *on = getenv("GOW3_THIRD_PERSON"), *file = getenv("GOW3_THIRD_PERSON_FILE");
    s->wanted = on && *on && strcmp(on, "0") != 0;
    s->file = file && *file ? file : NULL;
    s->distance = gow3_third_person_env("GOW3_THIRD_PERSON_DISTANCE", 1.8f, 0.5f, 4.0f);
    s->height = gow3_third_person_env("GOW3_THIRD_PERSON_HEIGHT", 0.15f, -0.5f, 1.5f);
    s->side = gow3_third_person_env("GOW3_THIRD_PERSON_SIDE", 0.45f, -1.5f, 1.5f);
    s->converge = gow3_third_person_env("GOW3_THIRD_PERSON_CONVERGE", 20.0f, 2.0f, 200.0f);
    s->diag = getenv("GOW3_THIRD_PERSON_DIAG") && *getenv("GOW3_THIRD_PERSON_DIAG") == '1';
    s->nogate = getenv("GOW3_THIRD_PERSON_NOGATE") && *getenv("GOW3_THIRD_PERSON_NOGATE") == '1';
    return s->wanted || s->file;
}

/* Per-frame state of the boom. weight: 0 first person .. 1 full boom. */
typedef struct {
    float weight, since_first_person, poll, logged_zoom;
    uint32_t last_count;
    uintptr_t view;
    int ads, reason;
} Gow3ThirdPersonState;

/* The boom on the game's pose (right, forward, up, position; world up +Z), scaled by weight:
 * back along the view, up along world Z, to the side along the view's right; the vertical part of
 * "back" is limited so looking up does not put the camera in the floor. Then the view turns to
 * the point `converge` metres ahead on the game's own aim line (the crosshair stays on target
 * there) and keeps the game's roll. 0 when the result is not a rigid transform. */
static inline int gow3_third_person_pose(float *m, const Gow3ThirdPersonSettings *s, float weight) {
    if (!gow3_free_camera_valid(m) || !(weight > 0)) return 0;
    const float *r = m, *f = m + 4, *u = m + 8, *eye = m + 12;
    float cam[3], target[3], nf[3], nu[3], nr[3];
    for (int i = 0; i < 3; ++i) {
        float back = -f[i] * s->distance;
        if (i == 2) back = fmaxf(-0.6f, fminf(1.2f, back));
        cam[i] = eye[i] + weight * (back + r[i] * s->side + (i == 2 ? s->height : 0.f));
        target[i] = eye[i] + f[i] * s->converge;
        nf[i] = target[i] - cam[i];
    }
    float len = sqrtf(nf[0] * nf[0] + nf[1] * nf[1] + nf[2] * nf[2]);
    if (!(len > 1e-3f)) return 0;
    for (int i = 0; i < 3; ++i) nf[i] /= len;
    const float d = u[0] * nf[0] + u[1] * nf[1] + u[2] * nf[2];
    for (int i = 0; i < 3; ++i) nu[i] = u[i] - d * nf[i];
    len = sqrtf(nu[0] * nu[0] + nu[1] * nu[1] + nu[2] * nu[2]);
    if (!(len > 1e-3f)) return 0;
    for (int i = 0; i < 3; ++i) nu[i] /= len;
    nr[0] = nf[1] * nu[2] - nf[2] * nu[1]; /* right = forward x up */
    nr[1] = nf[2] * nu[0] - nf[0] * nu[2];
    nr[2] = nf[0] * nu[1] - nf[1] * nu[0];
    float out[16];
    memcpy(out, m, sizeof(out));
    for (int i = 0; i < 3; ++i) {
        out[i] = nr[i];
        out[4 + i] = nf[i];
        out[8 + i] = nu[i];
        out[12 + i] = cam[i];
    }
    if (!gow3_free_camera_valid(out)) return 0;
    memcpy(m, out, sizeof(out));
    return 1;
}

/* Why the boom is down (logged on change). */
enum { GOW3_TP_ON, GOW3_TP_SWITCHED_OFF, GOW3_TP_NOT_FIRST_PERSON, GOW3_TP_FREE_CAMERA, GOW3_TP_AIMING, GOW3_TP_BAD_POSE };
static inline const char *gow3_third_person_reason(int r) {
    static const char *names[] = {"on", "switched off", "the game is not in first-person play (cutscene, menu, death)",
                                  "free camera or photo mode", "aiming down sights", "the game's pose is not a rigid transform"};
    return r >= 0 && r <= GOW3_TP_BAD_POSE ? names[r] : "?";
}

/* One camera update (the free camera's visit, after the game wrote the pose and before refresh).
 * zoom: the camera's zoom this frame (aiming down sights narrows it below 1, see
 * gow3_third_person_zoom); first_person: the stubs' count. Returns the force flag for the stubs:
 * hide the arms and show the body while the boom is out far enough to see it. */
static inline int gow3_third_person_step(Gow3ThirdPersonState *st, const Gow3ThirdPersonSettings *s, int switched_on,
                                         uintptr_t view, float *pose, float zoom, uint32_t first_person,
                                         int free_camera, float seconds) {
    if (!isfinite(seconds) || seconds < 0) seconds = 0;
    if (view != st->view) { /* a new level or another camera: start in first person */
        st->view = view;
        st->weight = 0;
    }
    if (first_person != st->last_count) {
        st->last_count = first_person;
        st->since_first_person = 0;
    } else {
        st->since_first_person += seconds;
    }
    if (isfinite(zoom) && zoom > 0) st->ads = st->ads ? zoom < 0.97f : zoom < 0.95f;
    if (isfinite(zoom) && fabsf(zoom - st->logged_zoom) > 0.05f) {
        printf("Third person: camera zoom %.2f\n", zoom);
        st->logged_zoom = zoom;
    }
    int reason = GOW3_TP_ON;
    if (!switched_on) reason = GOW3_TP_SWITCHED_OFF;
    else if (free_camera) reason = GOW3_TP_FREE_CAMERA;
    else if (st->since_first_person > 0.3f && !s->nogate) reason = GOW3_TP_NOT_FIRST_PERSON;
    else if (!gow3_free_camera_valid(pose)) reason = GOW3_TP_BAD_POSE;
    else if (st->ads) reason = GOW3_TP_AIMING;
    if (reason != st->reason) {
        printf("Third person: %s%s (zoom %.2f)\n", reason == GOW3_TP_ON ? "" : "first person: ",
               gow3_third_person_reason(reason), zoom);
        st->reason = reason;
    }
    /* Into the shoulder view and back to the sights in ~0.2 s; cuts (cutscene, free camera, a bad
     * pose) snap back at once. */
    if (reason == GOW3_TP_ON) st->weight = fminf(1.f, st->weight + seconds * 5.f);
    else if (reason == GOW3_TP_AIMING || reason == GOW3_TP_SWITCHED_OFF) st->weight = fmaxf(0.f, st->weight - seconds * 5.f);
    else st->weight = 0;
    if (st->weight > 0 && !gow3_third_person_pose(pose, s, st->weight)) st->weight = 0;
    return st->weight > 0.25f;
}

/* Aiming down sights: [camera+0x1d0] is 1 from the hip and goes down to 0.2 at full zoom
 * (measured in game 2026-12-23, ch. 2.2 rifle: the view's FOV went 50.5 -> 40.6 degrees with it;
 * [camera+0x1d4]/[camera+0x1d8] stayed 1 at the visit). `camera` is 0xd92a00's first argument,
 * still in r14 at the visit (see the trampoline). */
static inline float gow3_third_person_zoom(uintptr_t camera) {
    if (camera < 0x10000) return 1.f;
    float z;
    memcpy(&z, (const void *)(camera + 0x1d0), sizeof(z));
    return isfinite(z) && z > 0.f && z <= 2.f ? z : 1.f;
}
/* The free camera's stub calls visit(view, refresh): with third person on it calls this
 * trampoline instead, which adds r14 (the camera, untouched by the stub) as the third argument:
 * mov rdx,r14; movabs rax,visit; jmp rax. */
enum { GOW3_THIRD_PERSON_TRAMPOLINE = 15 };
static inline unsigned gow3_third_person_build_trampoline(unsigned char *out, uintptr_t visit) {
    static const unsigned char code[GOW3_THIRD_PERSON_TRAMPOLINE] = {
        0x4c, 0x89, 0xf2, 0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    memcpy(out, code, sizeof(code));
    memcpy(out + 5, &visit, 8);
    return sizeof(code);
}

/* GOW3_THIRD_PERSON_FILE: "1" on, "0" off; read 4 times a second. */
static inline void gow3_third_person_poll(Gow3ThirdPersonState *st, Gow3ThirdPersonSettings *s, float seconds) {
    if (!s->file) return;
    st->poll -= seconds;
    if (st->poll > 0) return;
    st->poll = 0.25f;
    FILE *f = fopen(s->file, "rb");
    if (!f) return;
    const int c = fgetc(f);
    fclose(f);
    if (c == '0' || c == '1') s->wanted = c == '1';
}
#endif
