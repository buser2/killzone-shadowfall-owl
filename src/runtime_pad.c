/* libScePad on SDL3 gamepads, with a keyboard fallback. SDL events are pumped
 * by the window thread (gpu/shim/window.cpp); here state is only sampled.
 *
 * Default keyboard layout (GOW3_KEY_MAP changes the buttons, see apply_button_map):
 *   WASD left stick (move_*), mouse camera (left button R2, right button L2), Space Cross, C Circle,
 *   R Square, Q Triangle, 1 L1, 3 R1, LShift L3 (sprint), F R3, arrow keys d-pad,
 *   Enter Options, Tab left touchpad (photo mode), Backspace right touchpad (pause menu),
 *   Delete held + mouse = finger on the touchpad (the OWL's commands; swipe_* map a key or a
 *   button to one swipe).
 * OWL: the in-game menu rebinds too (gow3gpu_button_maps), applied at the next pad sample. */
#define _GNU_SOURCE
#include "runtime.h"
#include "gpu/gow3gpu.h"
#include "pad_dualsense.h"
#include "pad_gyro.h"
#include "pad_family.h"
#include "runtime_pad_ds5.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <SDL3/SDL.h>
#include <sys/stat.h>

#define ERR_INVALID_ARG ((int32_t)0x80920001)
#define ERR_INVALID_HANDLE ((int32_t)0x80920003)
#define ERR_ALREADY_OPENED ((int32_t)0x80920004)
#define ERR_NOT_INITIALIZED ((int32_t)0x80920005)
#define PAD_HANDLE 1

enum {
    BTN_L3=0x2, BTN_R3=0x4, BTN_OPTIONS=0x8, BTN_UP=0x10, BTN_RIGHT=0x20, BTN_DOWN=0x40, BTN_LEFT=0x80,
    BTN_L2=0x100, BTN_R2=0x200, BTN_L1=0x400, BTN_R1=0x800, BTN_TRIANGLE=0x1000, BTN_CIRCLE=0x2000,
    BTN_CROSS=0x4000, BTN_SQUARE=0x8000, BTN_TOUCHPAD=0x100000,
    /* Host-only sources, never shown to the game: a click on one side of the touchpad from a
     * button or key without a touch surface (play_click turns them into a touch and a click). */
    CLICK_LEFT=0x40000000, CLICK_RIGHT=0x80000000,
    /* Host-only too: the left stick's keys (move_*, WASD by default, issues #83/#89) and swipes
     * on the touchpad from a key or button (swipe_*, the OWL's commands, issue #92). */
    MOVE_FORWARD=0x00200000, MOVE_BACK=0x00400000, MOVE_LEFT=0x00800000, MOVE_RIGHT=0x01000000,
    MOVE_MASK=MOVE_FORWARD|MOVE_BACK|MOVE_LEFT|MOVE_RIGHT,
    SWIPE_UP=0x02000000, SWIPE_DOWN=0x04000000, SWIPE_LEFT=0x08000000, SWIPE_RIGHT=0x10000000,
    SWIPE_MASK=SWIPE_UP|SWIPE_DOWN|SWIPE_LEFT|SWIPE_RIGHT,
};
typedef struct { uint16_t x, y; uint8_t id, reserve[3]; } PadTouch;
typedef struct {
    uint32_t buttons;
    uint8_t left_x, left_y, right_x, right_y;
    uint8_t l2, r2, analog_padding[2];
    float orientation[4], acceleration[3], angular_velocity[3];
    uint8_t touch_count, touch_reserve[3];
    uint32_t touch_held_time;
    PadTouch touches[2];
    uint8_t connected, pad0[3];
    uint64_t timestamp;
    uint8_t extension[16];
    uint8_t connected_count, reserve[2], unique_length, unique[12];
} PadData;
typedef struct {
    float pixel_density; uint16_t resolution_x, resolution_y;
    uint8_t dead_zone_left, dead_zone_right, connection_type, connected_count;
    uint8_t connected, pad[3];
    int32_t device_class;
    uint8_t reserve[8];
} ControllerInfo;
_Static_assert(sizeof(PadData)==120,"OrbisPadData layout");
_Static_assert(sizeof(PadTouch)==8,"OrbisPadTouch layout");
_Static_assert(__builtin_offsetof(PadData,touches)==60,"OrbisPadData touch offset");
_Static_assert(__builtin_offsetof(PadData,timestamp)==80,"OrbisPadData timestamp offset");
_Static_assert(sizeof(ControllerInfo)==28,"OrbisPadControllerInformation layout");

static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static int initialized, opened, sdl_ready;
static SDL_Gamepad *gamepad;
static size_t reads;
static uint8_t connected_count;

static uint64_t now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u; }
static uint8_t axis(int16_t v) { int x=(v+32768)>>8; return (uint8_t)(x<0 ? 0 : x>255 ? 255 : x); }
static uint8_t trigger(int16_t v) { int x=v>>7; return (uint8_t)(x<0 ? 0 : x>255 ? 255 : x); }
static uint16_t touch_axis(float v, int max) {
    return (uint16_t)(v<=0.0f ? 0 : v>=1.0f ? max : (int)(v*max+0.5f));
}

/* A click without a touch surface (Back/View, Tab, Backspace, the pad file) is played like a
 * finger: the touch is reported CLICK_LEAD_US before the button, the button stays at least
 * CLICK_HOLD_US, and the touch lingers CLICK_TAIL_US after the release. God of War III opens
 * photo mode on the release of a left click with the finger still down, and ignores a touch
 * that comes and goes with the button. The side is chosen when the click starts and kept: the
 * right source with L1 held is a left click (photo mode on pads without a touchpad). */
enum { CLICK_LEAD_US=50000, CLICK_HOLD_US=50000, CLICK_TAIL_US=100000 };
static struct { int side; uint64_t pressed, released; } click={-1,0,0};
static void play_click(PadData *d) {
    const uint64_t now=d->timestamp;
    uint32_t sources=d->buttons & (CLICK_LEFT|CLICK_RIGHT);
    d->buttons&=~(CLICK_LEFT|CLICK_RIGHT);
    if ((d->buttons & BTN_TOUCHPAD) && !d->touch_count) { /* a replay, or a pad without fingers */
        d->buttons&=~BTN_TOUCHPAD;
        sources|=CLICK_LEFT;
    }
    const int side=(sources & CLICK_LEFT) ? 0 : (sources & CLICK_RIGHT) ? !(d->buttons & BTN_L1) : -1;
    if (side>=0 && (click.side<0 || click.released)) { click.side=side; click.pressed=now; click.released=0; }
    else if (side<0 && click.side>=0 && !click.released) click.released=now;
    if (click.side<0) return;
    const uint64_t down=click.pressed+CLICK_LEAD_US;
    uint64_t up=down+CLICK_HOLD_US;
    if (!click.released) up=UINT64_MAX;
    else if (click.released>up) up=click.released;
    if (now>=up && now-up>=CLICK_TAIL_US) { click.side=-1; return; }
    if (d->touch_count<2) {
        d->touches[d->touch_count]=(PadTouch){.x=click.side ? 1440 : 480,.y=471,.id=d->touch_count};
        ++d->touch_count;
    }
    if (now>=down && now<up) d->buttons|=BTN_TOUCHPAD;
}

/* A swipe source pressed plays one swipe across the touchpad, SWIPE_US long; holding it does not
 * repeat it. */
enum { SWIPE_US=200000 };
static struct { int dir; uint64_t start; uint32_t held; } swipe={-1,0,0};
static void play_swipe(PadData *d) {
    const uint32_t sources=d->buttons & SWIPE_MASK;
    d->buttons&=~SWIPE_MASK;
    const uint32_t pressed=sources & ~swipe.held;
    swipe.held=sources;
    if (pressed && swipe.dir<0) {
        swipe.dir=(pressed & SWIPE_UP) ? 0 : (pressed & SWIPE_DOWN) ? 1 : (pressed & SWIPE_LEFT) ? 2 : 3;
        swipe.start=d->timestamp;
    }
    if (swipe.dir<0) return;
    const uint64_t t=d->timestamp-swipe.start;
    if (t>=SWIPE_US) { swipe.dir=-1; return; }
    if (d->touch_count>=2) return;
    static const int dx[4]={0,0,-1,1}, dy[4]={-1,1,0,0};
    const float f=(float)t/SWIPE_US-0.5f;
    d->touches[d->touch_count]=(PadTouch){.x=(uint16_t)(960+dx[swipe.dir]*f*900.0f),
        .y=(uint16_t)(471+dy[swipe.dir]*f*600.0f),.id=(uint8_t)(0x60+d->touch_count)};
    ++d->touch_count;
}

/* Opens the first gamepad SDL knows about; called under lock. */
static SDL_Gamepad *current_gamepad(void) {
    if (!sdl_ready) sdl_ready = SDL_WasInit(SDL_INIT_GAMEPAD) ? 1 : SDL_InitSubSystem(SDL_INIT_GAMEPAD) ? 1 : -1;
    if (sdl_ready<0) return NULL;
    if (gamepad && !SDL_GamepadConnected(gamepad)) { SDL_CloseGamepad(gamepad); gamepad=NULL; }
    if (!gamepad) {
        int count=0;
        SDL_JoystickID *ids=SDL_GetGamepads(&count);
        if (ids && count>0) {
            gamepad=SDL_OpenGamepad(ids[0]);
            if (gamepad) { ++connected_count; printf("Runtime: gamepad connected: %s\n",SDL_GetGamepadName(gamepad)); }
        }
        SDL_free(ids);
    }
    return gamepad;
}
/* Button sources: a host button or key and the PS4 button it presses. The defaults below can be
 * changed per PS4 button with GOW3_PAD_MAP (gamepad) and GOW3_KEY_MAP (keyboard), e.g.
 * GOW3_KEY_MAP="cross=Q,square=Left Shift" or GOW3_PAD_MAP="cross=b,circle=a": comma-separated
 * <ps4 button>=<SDL key or gamepad button name>. A mapped PS4 button loses its default sources.
 * touchpad_left (alias touchpad) and touchpad_right are the two sides of the touchpad click:
 * photo mode and the pause menu. Back/View (Share on a DualSense) is the right click, and with
 * L1 held the left one. Sticks, triggers, the real touchpad click and the overlay shortcuts are
 * not remapped. */
static const struct { const char *name; uint32_t ps; } ps_names[]={
    {"cross",BTN_CROSS}, {"circle",BTN_CIRCLE}, {"square",BTN_SQUARE}, {"triangle",BTN_TRIANGLE},
    {"l1",BTN_L1}, {"r1",BTN_R1}, {"l2",BTN_L2}, {"r2",BTN_R2}, {"l3",BTN_L3}, {"r3",BTN_R3},
    {"options",BTN_OPTIONS}, {"touchpad",CLICK_LEFT}, {"touchpad_left",CLICK_LEFT}, {"touchpad_right",CLICK_RIGHT},
    {"up",BTN_UP}, {"down",BTN_DOWN}, {"left",BTN_LEFT}, {"right",BTN_RIGHT},
    {"move_forward",MOVE_FORWARD}, {"move_back",MOVE_BACK}, {"move_left",MOVE_LEFT}, {"move_right",MOVE_RIGHT},
    {"swipe_up",SWIPE_UP}, {"swipe_down",SWIPE_DOWN}, {"swipe_left",SWIPE_LEFT}, {"swipe_right",SWIPE_RIGHT},
};
typedef struct { int source; uint32_t ps; } ButtonSource;
typedef struct { ButtonSource entries[48]; size_t count; } ButtonMap;
static ButtonMap pad_map={{
    {SDL_GAMEPAD_BUTTON_SOUTH,BTN_CROSS}, {SDL_GAMEPAD_BUTTON_EAST,BTN_CIRCLE},
    {SDL_GAMEPAD_BUTTON_WEST,BTN_SQUARE}, {SDL_GAMEPAD_BUTTON_NORTH,BTN_TRIANGLE},
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,BTN_L1}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,BTN_R1},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK,BTN_L3}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK,BTN_R3},
    {SDL_GAMEPAD_BUTTON_START,BTN_OPTIONS}, {SDL_GAMEPAD_BUTTON_BACK,CLICK_RIGHT},
    {SDL_GAMEPAD_BUTTON_TOUCHPAD,BTN_TOUCHPAD},
    {SDL_GAMEPAD_BUTTON_DPAD_UP,BTN_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN,BTN_DOWN},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT,BTN_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT,BTN_RIGHT},
},15};
static ButtonMap key_map={{
    {SDL_SCANCODE_SPACE,BTN_CROSS}, {SDL_SCANCODE_C,BTN_CIRCLE}, {SDL_SCANCODE_R,BTN_SQUARE},
    {SDL_SCANCODE_Q,BTN_TRIANGLE}, {SDL_SCANCODE_1,BTN_L1}, {SDL_SCANCODE_3,BTN_R1},
    {SDL_SCANCODE_LSHIFT,BTN_L3}, {SDL_SCANCODE_F,BTN_R3},
    {SDL_SCANCODE_RETURN,BTN_OPTIONS}, {SDL_SCANCODE_TAB,CLICK_LEFT}, {SDL_SCANCODE_BACKSPACE,CLICK_RIGHT},
    {SDL_SCANCODE_UP,BTN_UP}, {SDL_SCANCODE_DOWN,BTN_DOWN}, {SDL_SCANCODE_LEFT,BTN_LEFT}, {SDL_SCANCODE_RIGHT,BTN_RIGHT},
    {SDL_SCANCODE_W,MOVE_FORWARD}, {SDL_SCANCODE_S,MOVE_BACK}, {SDL_SCANCODE_A,MOVE_LEFT}, {SDL_SCANCODE_D,MOVE_RIGHT},
},19};

static char *trim(char *text) {
    while (*text==' ' || *text=='\t') ++text;
    char *end=text+strlen(text);
    while (end>text && (end[-1]==' ' || end[-1]=='\t' || end[-1]=='\r' || end[-1]=='\n')) *--end=0;
    return text;
}

/* Keyboard-map sources beyond SDL scancodes: mouse buttons (MOUSE_SOURCE | bit) and wheel steps. */
enum { MOUSE_SOURCE=0x10000, WHEEL_UP_SOURCE=0x20000, WHEEL_DOWN_SOURCE=0x20001 };
static int key_source(const char *name) {
    static const struct { const char *name; int source; } mouse[]={
        {"Mouse Left",MOUSE_SOURCE|1}, {"Mouse Right",MOUSE_SOURCE|2}, {"Mouse Middle",MOUSE_SOURCE|4},
        {"Mouse 4",MOUSE_SOURCE|8}, {"Mouse 5",MOUSE_SOURCE|16},
        {"Wheel Up",WHEEL_UP_SOURCE}, {"Wheel Down",WHEEL_DOWN_SOURCE},
    };
    for (size_t i=0;i<sizeof(mouse)/sizeof(*mouse);++i) if (!SDL_strcasecmp(name,mouse[i].name)) return mouse[i].source;
    if (!SDL_strcasecmp(name,"Comma")) return SDL_SCANCODE_COMMA; /* "," separates the entries */
    return (int)SDL_GetScancodeFromName(name);
}

/* A controller-map source: SDL's button names, and the launcher's positional and paddle names,
 * which SDL does not read (south was "a" there). */
static int pad_source(const char *name) {
    static const struct { const char *name; int source; } aliases[]={
        {"south",SDL_GAMEPAD_BUTTON_SOUTH}, {"east",SDL_GAMEPAD_BUTTON_EAST},
        {"west",SDL_GAMEPAD_BUTTON_WEST}, {"north",SDL_GAMEPAD_BUTTON_NORTH},
        {"right_paddle1",SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1}, {"left_paddle1",SDL_GAMEPAD_BUTTON_LEFT_PADDLE1},
        {"right_paddle2",SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2}, {"left_paddle2",SDL_GAMEPAD_BUTTON_LEFT_PADDLE2},
    };
    for (size_t i=0;i<sizeof(aliases)/sizeof(*aliases);++i) if (!SDL_strcasecmp(name,aliases[i].name)) return aliases[i].source;
    return (int)SDL_GetGamepadButtonFromString(name);
}

/* Mouse look (GOW3_MOUSE_LOOK=1, launcher): the mouse turns the camera as the right stick, its
 * buttons fire (left: R2) and aim (right: L2) besides the keys. Sensitivity and invert Y come
 * live from the settings (launcher, in-game menu: gow3gpu_input_settings). The game reads a
 * stick, so the mouse's filtered speed becomes a deflection: past the game's dead zone as soon as
 * it moves, full at GOW3_MOUSE_FULL_SPEED pixels per second (sensitivity 1), along a curve
 * (GOW3_MOUSE_CURVE) that keeps small motions fine. */
static struct { int look; float dead_zone, full_speed, curve; } mouse_cfg;
static float mouse_vx, mouse_vy;
static uint64_t mouse_last_us, wheel_until_us[2];
/* The live controls, refreshed at every pad sample. */
static Gow3InputSettings input={.mouse_sens=1.0f,.mouse_turn_boost=6.0f,.quick_menu=1,.mouse_ads=1.0f,
    .mouse_sprint_turn=100,.pad_look_ramp=1,.pad_aim_assist=1,.pad_ads=1.0f,.pad_sprint_turn=100};
static int free_camera; /* runtime_pad_free_camera */
static float env_float(const char *name, float fallback) {
    const char *v=getenv(name);
    float f=v && *v ? (float)atof(v) : fallback;
    return f>0.0f ? f : fallback;
}
static void load_mouse(void) {
    static int loaded;
    if (loaded) return;
    loaded=1;
    const char *look=getenv("GOW3_MOUSE_LOOK");
    mouse_cfg.look=look && look[0]=='1';
    mouse_cfg.dead_zone=env_float("GOW3_MOUSE_DEAD_ZONE",0.16f);
    mouse_cfg.full_speed=env_float("GOW3_MOUSE_FULL_SPEED",2400.0f);
    mouse_cfg.curve=env_float("GOW3_MOUSE_CURVE",0.65f);
    if (mouse_cfg.dead_zone>0.9f) mouse_cfg.dead_zone=0.9f;
    gow3gpu_mouse_configure(mouse_cfg.look);
    gow3gpu_input_settings(&input);
    if (mouse_cfg.look) printf("Runtime: mouse look on (sensitivity %.2f%s)\n",input.mouse_sens,input.mouse_invert ? ", inverted Y" : "");
}
static uint8_t mouse_axis(float speed) {
    const float s=speed<0 ? -speed : speed;
    if (s<1.0f) return 128;
    float x=SDL_powf(s/mouse_cfg.full_speed,mouse_cfg.curve);
    x=mouse_cfg.dead_zone+(1.0f-mouse_cfg.dead_zone)*(x>1.0f ? 1.0f : x);
    const int v=(int)(128.0f+(speed<0 ? -x : x)*127.5f);
    return (uint8_t)(v<0 ? 0 : v>255 ? 255 : v);
}
/* Direct mouse look (with mouse look on, unless GOW3_MOUSE_DIRECT=0; src/mouse_hook.h): the game's
 * look input routine is wrapped and the mouse's speed is added to its x/y, linear and without the
 * stick's dead zone, curve or limit (x = speed * sensitivity / full speed, so sensitivity 1
 * matches the emulated stick's full deflection at GOW3_MOUSE_FULL_SPEED). The mouse then no
 * longer moves the emulated right stick; the gamepad's stick still goes through the game. Games
 * without that routine keep the emulated stick. */
static volatile int mouse_direct;
/* Speed for direct look (pixels per second, invert applied), smoothed over GOW3_MOUSE_DIRECT_SMOOTH
 * seconds (0.012): raw per-sample motion stutters (samples without a mouse report turn by 0, the
 * next by double) and lets tiny vertical jitter tilt the view; a shorter window than the stick's
 * 25 ms keeps flicks crisp. */
static float mouse_raw_vx, mouse_raw_vy;
/* OWL controller look (2026-12-14 stick test): the game's own right-stick curve turns 6 deg/s at
 * half deflection, 55 at 95% and jumps to 123 at the edge, so most of the stick does little and
 * full tilt is a switch. With pad_look on (and the direct look routine found) the right stick goes
 * through the same linear path as the mouse instead: radial dead zone, |t|^curve, full deflection
 * = PAD_LOOK_FULL x sensitivity (look x 1 = about 125 deg/s). The game's stick is then centred
 * while the look routine runs (gameplay); menus keep the stick. */
#define PAD_LOOK_FULL 1.6f
static float pad_look_x, pad_look_y;
/* OWL aiming: the device last used to look (1 mouse, 2 controller stick or gyro, 0 none yet) and
 * whether the player aims down sights (L2 after the key map: the right mouse button, a trigger). */
static volatile int look_device, aiming_down_sights;
static volatile uint64_t look_routine_us;
/* OWL: gyro aiming look input for the game's look routine (pad_gyro.h), from the last pad sample. */
static volatile float gyro_x, gyro_y;
/* Last mouse motion, last on-foot limits call (gow3_mouse_look_limits) and its speed factor. */
static volatile uint64_t mouse_moved_us, mouse_limits_us;
static volatile float mouse_speed_boost;
int gow3_mouse_direct_wanted(void) {
    const char *look=getenv("GOW3_MOUSE_LOOK"), *direct=getenv("GOW3_MOUSE_DIRECT");
    return look && look[0]=='1' && !(direct && direct[0]=='0');
}
void gow3_mouse_direct_status(int ready) { mouse_direct=ready; }
static float mouse_direct_axis(const char *name) {
    const char *v=getenv(name);
    return v && *v ? (float)atof(v) : 1.0f;
}
/* Issue #3 diagnosis: GOW3_MOUSE_TEST="0.5,1,2,4,8,16" adds each value to the look x for 3 s, in
 * turn, starting 20 s after the look routine first runs (a loaded checkpoint), as if the mouse
 * moved that fast; probe.c logs the view's turn rate per value ("Mouse test:"). */
static float mouse_test_values[16], mouse_test_accel[16];
static int mouse_test_count=-1, mouse_test_pulse_ms, mouse_test_stick;
static uint64_t mouse_test_start_us;
int runtime_pad_mouse_test(float *value) {
    if (mouse_test_count<=0 || !mouse_test_start_us) return -1;
    const uint64_t t=now_us();
    if (t<mouse_test_start_us) return -1;
    const int i=(int)((t-mouse_test_start_us)/3000000u);
    if (i>=mouse_test_count) return -2;
    if (value) *value=mouse_test_values[i];
    return i;
}
int runtime_pad_mouse_test_stick(void) { return mouse_test_stick; }
void runtime_pad_aim_options(int *ramp, int *assist, int *sprint) {
    int device=look_device;
    if (!device) device=gamepad ? 2 : 1;
    if (device==1) { *ramp=input.mouse_look_ramp; *assist=input.mouse_aim_assist; *sprint=input.mouse_sprint_turn; }
    else { *ramp=input.pad_look_ramp; *assist=input.pad_aim_assist; *sprint=input.pad_sprint_turn; }
}
static float mouse_test_x(void) {
    if (mouse_test_count<0) {
        mouse_test_count=0;
        const char *e=getenv("GOW3_MOUSE_TEST");
        for (const char *p=e;p && *p && mouse_test_count<16;) {
            mouse_test_values[mouse_test_count++]=(float)atof(p);
            p=strchr(p,','); if (p) ++p;
        }
        /* GOW3_MOUSE_TEST_ACCEL: the accelerations factor per value (else GOW3_MOUSE_DIRECT_ACCEL);
         * GOW3_MOUSE_TEST_PULSE=ms: short flicks (on for ms, off for the rest of each second). */
        int n=0;
        e=getenv("GOW3_MOUSE_TEST_ACCEL");
        for (const char *p=e;p && *p && n<16;) { mouse_test_accel[n++]=(float)atof(p); p=strchr(p,','); if (p) ++p; }
        e=getenv("GOW3_MOUSE_TEST_PULSE");
        mouse_test_pulse_ms=e ? atoi(e) : 0;
        /* GOW3_MOUSE_TEST_STICK=1: the values deflect the right stick (0..1) instead, for the
         * controller's own turn speed and ramp. */
        e=getenv("GOW3_MOUSE_TEST_STICK");
        mouse_test_stick=e && atoi(e)>0;
        if (mouse_test_count) printf("Runtime: mouse test with %d values from GOW3_MOUSE_TEST (pulse %d ms)\n",mouse_test_count,mouse_test_pulse_ms);
    }
    if (!mouse_test_count) return 0.0f;
    if (mouse_test_stick) { if (!mouse_test_start_us) mouse_test_start_us=now_us()+20000000u; return 0.0f; }
    if (!mouse_test_start_us) mouse_test_start_us=now_us()+20000000u;
    float v=0.0f;
    if (runtime_pad_mouse_test(&v)<0) return 0.0f;
    if (mouse_test_pulse_ms>0 && (now_us()-mouse_test_start_us)/1000u%1000u>=(uint64_t)mouse_test_pulse_ms) return 0.0f;
    mouse_moved_us=now_us(); /* the limits hook treats it as mouse motion */
    return v;
}
ABI void gow3_mouse_look_adjust(float *x, float *y) {
    /* GOW3_MOUSE_DIRECT_X/_Y scale (and flip, if negative) each axis; 1 by default. The routine's
     * y grows upwards (the stick's byte grows downwards), hence the minus. */
    static float sign_x, sign_y;
    if (!mouse_direct) return;
    look_routine_us=now_us();
    *x+=pad_look_x; *y-=pad_look_y;
    *x+=gyro_x; *y+=gyro_y;
    *x+=mouse_test_x();
    if (mouse_raw_vx==0.0f && mouse_raw_vy==0.0f) return;
    if (sign_x==0.0f) { sign_x=mouse_direct_axis("GOW3_MOUSE_DIRECT_X"); sign_y=mouse_direct_axis("GOW3_MOUSE_DIRECT_Y"); }
    /* The turn rate is x times a speed of its own (test 2026-10-22: scaling x down by the limits'
     * speed factor slowed the turn by as much), so x keeps the plain gain. */
    const float gain=input.mouse_sens/mouse_cfg.full_speed*(aiming_down_sights && input.mouse_ads>0.0f ? input.mouse_ads : 1.0f);
    *x+=mouse_raw_vx*gain*sign_x;
    *y-=mouse_raw_vy*gain*sign_y;
}
/* On foot, the player's turn speeds (limits +0x0c heading, +0x1c pitch) cap how fast the view
 * turns and the accelerations (+0x10, +0x20) ramp a stick up to them: a mouse flick hits both.
 * For 0.3 s after the mouse last moved, speeds are raised by the "fast turns" setting (6x) and
 * accelerations by that times GOW3_MOUSE_DIRECT_ACCEL (1000x); a gamepad keeps the game's own. */
ABI void gow3_mouse_look_limits(float *limits) {
    static float accel;
    if (!mouse_direct || now_us()-mouse_moved_us>300000) return;
    if (accel==0.0f) {
        const char *a=getenv("GOW3_MOUSE_DIRECT_ACCEL");
        /* 1000 (2026-12-13 flick test, issue #3): 150 ms flicks turned 466 deg vs 360 at the old
         * 50, and 835-867 deg either way at twice the speed: no ramp left for a mouse. */
        accel=a && *a && atof(a)>0 ? (float)atof(a) : 1000.0f;
    }
    const int test=runtime_pad_mouse_test(NULL);
    const float ramp=test>=0 && mouse_test_accel[test]>0 ? mouse_test_accel[test] : accel;
    mouse_speed_boost=input.mouse_turn_boost>=1.0f ? input.mouse_turn_boost : 1.0f;
    limits[3]*=mouse_speed_boost;
    limits[7]*=mouse_speed_boost;
    limits[4]*=ramp*mouse_speed_boost;
    limits[8]*=ramp*mouse_speed_boost;
    mouse_limits_us=now_us();
}

/* Physical stick dead zone (0..0.3, launcher Controls and in-game menu, live): radial, rescaled so
 * the stick still reaches full deflection; worn sticks stop drifting. Off (0) by default: the
 * game keeps its own dead zone after this one. Gamepad sticks only, not mouse look or keys. */
static void stick_axes(SDL_Gamepad *g, SDL_GamepadAxis ax, SDL_GamepadAxis ay, uint8_t *x, uint8_t *y) {
    const float dead_zone=input.pad_dead_zone<0.0f ? 0.0f : input.pad_dead_zone>0.3f ? 0.3f : input.pad_dead_zone;
    int16_t vx=SDL_GetGamepadAxis(g,ax), vy=SDL_GetGamepadAxis(g,ay);
    if (dead_zone>0.0f) {
        const float fx=vx/32767.0f, fy=vy/32767.0f, m=SDL_sqrtf(fx*fx+fy*fy);
        float scale=m<=dead_zone ? 0.0f : (m-dead_zone)/(1.0f-dead_zone)/m;
        if (m*scale>1.0f) scale=1.0f/m;
        vx=(int16_t)SDL_clamp(fx*scale*32767.0f,-32768.0f,32767.0f);
        vy=(int16_t)SDL_clamp(fy*scale*32767.0f,-32768.0f,32767.0f);
    }
    *x=axis(vx); *y=axis(vy);
}
static int source_down(int source, const bool *k, uint32_t mouse, uint64_t now) {
    if (source>=WHEEL_UP_SOURCE) return now<wheel_until_us[source-WHEEL_UP_SOURCE];
    if (source>=MOUSE_SOURCE) return (mouse & (uint32_t)(source & 0xff))!=0;
    return k && source>0 && source<SDL_SCANCODE_COUNT && k[source];
}

/* Applies a GOW3_PAD_MAP/GOW3_KEY_MAP value; returns how many entries were used. Bad entries are
 * logged and skipped, so their PS4 button keeps its default. */
static int apply_button_map(ButtonMap *map, const char *spec, bool keyboard) {
    if (!spec || !*spec) return 0;
    char copy[2048];
    snprintf(copy,sizeof(copy),"%s",spec);
    int used=0;
    char *entry=copy;
    while (entry) {
        char *next=strchr(entry,',');
        if (next) *next++=0;
        char *eq=strchr(entry,'=');
        if (!eq) {
            if (*trim(entry)) printf("Runtime: pad map: ignored '%s' (expected button=name)\n",trim(entry));
            entry=next;
            continue;
        }
        *eq=0;
        const char *button=trim(entry), *name=trim(eq+1);
        entry=next;
        uint32_t ps=0;
        for (size_t i=0;i<sizeof(ps_names)/sizeof(*ps_names);++i) if (!SDL_strcasecmp(button,ps_names[i].name)) ps=ps_names[i].ps;
        const int source=!*name ? -1 : keyboard ? key_source(name) : pad_source(name);
        if (ps && !*name) { /* "button=": no source at all (its key went to another button) */
            size_t kept=0;
            for (size_t i=0;i<map->count;++i) if (map->entries[i].ps!=ps) map->entries[kept++]=map->entries[i];
            map->count=kept;
            ++used;
            continue;
        }
        if (!ps || source<=(keyboard ? (int)SDL_SCANCODE_UNKNOWN : (int)SDL_GAMEPAD_BUTTON_INVALID)) {
            printf("Runtime: pad map: ignored '%s=%s'\n",button,name);
            continue;
        }
        size_t kept=0;
        for (size_t i=0;i<map->count;++i) if (map->entries[i].ps!=ps) map->entries[kept++]=map->entries[i];
        map->count=kept;
        if (map->count<sizeof(map->entries)/sizeof(*map->entries)) map->entries[map->count++]=(ButtonSource){source,ps};
        ++used;
    }
    return used;
}

/* The maps: the defaults, mouse look's buttons, then the bindings that differ. Built at the first
 * call and again when the menu rebinds. Called under lock. */
static void load_button_maps(void) {
    static ButtonMap key_defaults, pad_defaults;
    static unsigned applied;
    static bool loaded;
    load_mouse();
    if (loaded && applied==input.bindings_generation) return;
    if (!loaded) key_defaults=key_map, pad_defaults=pad_map;
    const bool again=loaded;
    loaded=true;
    applied=input.bindings_generation;
    char key_spec[2048]="", pad_spec[2048]="";
    const char *keys_text=key_spec, *pad_text=pad_spec;
    if (applied) gow3gpu_button_maps(key_spec,sizeof(key_spec),pad_spec,sizeof(pad_spec));
    else keys_text=getenv("GOW3_KEY_MAP"), pad_text=getenv("GOW3_PAD_MAP"); /* no settings (tests) */
    ButtonMap keys_map=key_defaults, pads_map=pad_defaults;
    const int pad=apply_button_map(&pads_map,pad_text,false);
    /* Mouse look: the left button fires (R2) and the right one aims (L2), unless the map moves them. */
    if (mouse_cfg.look && keys_map.count+2<=sizeof(keys_map.entries)/sizeof(*keys_map.entries)) {
        keys_map.entries[keys_map.count++]=(ButtonSource){MOUSE_SOURCE|1,BTN_R2};
        keys_map.entries[keys_map.count++]=(ButtonSource){MOUSE_SOURCE|2,BTN_L2};
    }
    const int keys=apply_button_map(&keys_map,keys_text,true);
    key_map=keys_map; pad_map=pads_map;
    if (again) printf("Runtime: pad map changed: %d gamepad and %d keyboard buttons remapped\n",pad,keys);
    else if (pad || keys) printf("Runtime: pad map: %d gamepad and %d keyboard buttons remapped\n",pad,keys);
}

static void key_axis(uint8_t *axis, bool negative, bool positive) {
    if (negative || positive) *axis=(uint8_t)(128-(negative ? 128 : 0)+(positive ? 127 : 0));
}
/* Quick menu (issue #49): holding Select/Back/Share QUICK_MENU_HOLD_US opens the host quick menu
 * (Resume / Settings / Exit game). While the button is down the game does not see it; released
 * sooner, it is played as a short press of its usual PS4 button (the touchpad click). A held press
 * that opened the menu, or a pad lost while holding, never reaches the game. */
enum { QUICK_MENU_HOLD_US=1000000, QUICK_MENU_TAP_US=120000 };
static struct { uint64_t since, tap_until; int opened; } back_hold;
static uint32_t quick_menu_buttons(SDL_Gamepad *g, uint64_t now) {
    uint32_t ps=0;
    for (size_t i=0;i<pad_map.count;++i)
        if (pad_map.entries[i].source==SDL_GAMEPAD_BUTTON_BACK) ps|=pad_map.entries[i].ps;
    if (!g || !input.quick_menu) { back_hold.since=0; back_hold.opened=0; return 0; }
    if (SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_BACK)) {
        if (!back_hold.since) back_hold.since=now;
        if (!back_hold.opened && now-back_hold.since>=QUICK_MENU_HOLD_US) {
            back_hold.opened=1;
            gow3gpu_quick_menu_open();
        }
    } else if (back_hold.since) {
        if (!back_hold.opened) back_hold.tap_until=now+QUICK_MENU_TAP_US;
        back_hold.since=0;
        back_hold.opened=0;
    }
    return now<back_hold.tap_until ? ps : 0;
}
/* Button prompts (src/prompt_hook.h): the device last used, 1 keyboard/mouse, 2 gamepad (0 none
 * yet: keyboard unless a gamepad is connected), and the set that gamepad gets on Automatic
 * (src/pad_family.h: PS4 for a DualShock 4, DualSense, Nintendo, Xbox for the others). */
static int prompt_device;
static int prompt_pad_set=OWL_PROMPTS_PS4;
/* A Button prompts setting from the pad file (token prompts=0..5, kept until the next one), so a
 * scripted run can switch sets live; -1: the setting's own. */
static int injected_prompt_style=-1;
static int far_from_center(uint8_t x, uint8_t y) { return x<64 || x>192 || y<64 || y>192; }

/* The icons gameplay prompts show (the menu's Button prompts setting: 0 auto, 1 keyboard, 2 PS4,
 * 3 Xbox, 4 DualSense, 5 Nintendo): a GOW3_PROMPT_SET_* or -1 for the game's PS4 ones. Auto
 * follows the device last used, and a gamepad's own family. */
int runtime_pad_prompt_set(void) {
    const int injected=__atomic_load_n(&injected_prompt_style,__ATOMIC_RELAXED);
    const int chosen=owl_prompt_style_set(injected>=0 ? injected : input.prompt_style);
    if (chosen!=-2) return chosen;
    const int device=__atomic_load_n(&prompt_device,__ATOMIC_RELAXED);
    if (device ? device==1 : !gamepad) return 0;
    return __atomic_load_n(&prompt_pad_set,__ATOMIC_RELAXED);
}

/* The family of a gamepad (GOW3_PROMPT_PAD names one for every pad, to test a set's Automatic
 * pick with the pad at hand). */
static int prompt_family(SDL_Gamepad *g) {
    static int forced=-2;
    if (forced==-2) forced=owl_pad_family_named(getenv("GOW3_PROMPT_PAD"));
    const int family=forced>=0 ? forced :
        owl_pad_family(SDL_GetGamepadType(g),SDL_GetGamepadVendor(g),SDL_GetGamepadProduct(g),
                       SDL_GetGamepadButtonLabel(g,SDL_GAMEPAD_BUTTON_SOUTH));
    printf("Runtime: gamepad %s (type %d, %04x:%04x): %s family%s\n",SDL_GetGamepadName(g) ? SDL_GetGamepadName(g) : "?",
           (int)SDL_GetGamepadType(g),SDL_GetGamepadVendor(g),SDL_GetGamepadProduct(g),owl_pad_family_names[family],
           forced>=0 ? " (GOW3_PROMPT_PAD)" : "");
    return family;
}

/* The first key-map source pressing `ps`, 0 when none. */
static int prompt_key_source(uint32_t ps) {
    for (size_t i=0;i<key_map.count;++i) if (key_map.entries[i].ps==ps) return key_map.entries[i].source;
    return 0;
}
static int prompt_key_name(int source, char *label, size_t size);
/* Keys drawn together (gow3_prompt_art kind 6): the keys pressing each of `ps`, joined by '|';
 * 0 when one is unbound, a mouse button or over 4 characters. */
static int prompt_key_cluster(const uint32_t *ps, unsigned count, char *label, size_t size) {
    size_t used=0;
    for (unsigned i=0;i<count;++i) {
        char part[16];
        if (prompt_key_name(prompt_key_source(ps[i]),part,sizeof(part))!=1) return 0;
        /* The arrow keys as arrows (prompt_art.h's characters 1 to 4). */
        static const char *const arrows[4]={"UP","DOWN","LEFT","RIGHT"};
        for (int a=0;a<4;++a) if (!strcmp(part,arrows[a])) part[0]=(char)(a+1), part[1]=0;
        const size_t n=strlen(part);
        if (n>4 || used+n+2>size) return 0;
        if (i) label[used++]='|';
        memcpy(label+used,part,n);
        used+=n;
    }
    label[used]=0;
    return 6;
}

/* The key or mouse button bound to a prompt icon (the game's EIconType, not the pad bits): 1 and
 * an upper-case label of up to 8 characters for a key, 2/3 for the left/right mouse button, 0
 * when it keeps the PS4 icon (unbound, a label the art cannot draw). Past the 16 buttons
 * (OWL_ICON_*): the d-pad and move keys together (6, "W|A|S|D"), the mouse for the right stick (5). */
static int prompt_key_binding(unsigned icon, char *label, size_t size) {
    /* EIconType 9 Select (the touchpad on PS4), 10/11 the stick presses (Left_Analog/Right_Analog). */
    static const uint32_t buttons[16]={BTN_TRIANGLE,BTN_CIRCLE,BTN_CROSS,BTN_SQUARE,
        BTN_L2,BTN_R2,BTN_L1,BTN_R1,BTN_OPTIONS,BTN_TOUCHPAD,BTN_L3,BTN_R3,BTN_UP,BTN_RIGHT,BTN_DOWN,BTN_LEFT};
    if (!label || size<9) return 0;
    label[0]=0;
    if (icon==OWL_ICON_TOUCHPAD) icon=9;
    if (icon>=16) {
        static const uint32_t updown[2]={BTN_UP,BTN_DOWN}, leftright[2]={BTN_LEFT,BTN_RIGHT},
            dpad[4]={BTN_UP,BTN_LEFT,BTN_DOWN,BTN_RIGHT}, move[4]={MOVE_FORWARD,MOVE_LEFT,MOVE_BACK,MOVE_RIGHT},
            move_x[2]={MOVE_LEFT,MOVE_RIGHT}, move_y[2]={MOVE_FORWARD,MOVE_BACK};
        load_button_maps();
        switch (icon) {
        case OWL_ICON_UPDOWN: return prompt_key_cluster(updown,2,label,size);
        case OWL_ICON_LEFTRIGHT: return prompt_key_cluster(leftright,2,label,size);
        case OWL_ICON_DPAD: return prompt_key_cluster(dpad,4,label,size);
        case OWL_ICON_LSTICK: return prompt_key_cluster(move,4,label,size);
        case OWL_ICON_AXIS: return prompt_key_cluster(move_x,2,label,size);
        case OWL_ICON_AXIS+1: return prompt_key_cluster(move_y,2,label,size);
        /* The mouse turns the camera (the right stick) on the keyboard. */
        case OWL_ICON_RSTICK: case OWL_ICON_AXIS+2: case OWL_ICON_AXIS+3: return 5;
        default: return 0;
        }
    }
    if (!buttons[icon]) return 0;
    load_button_maps();
    int source=prompt_key_source(buttons[icon]);
    /* The keyboard reaches the touchpad as its clicks (Tab, Backspace by default). */
    if (!source && buttons[icon]==BTN_TOUCHPAD) source=prompt_key_source(CLICK_LEFT);
    if (!source && buttons[icon]==BTN_TOUCHPAD) source=prompt_key_source(CLICK_RIGHT);
    const int kind=prompt_key_name(source,label,size);
    /* An arrow key is drawn as its arrow (prompt_art.h's characters 1 to 4), not as a word. */
    static const char *const arrows[4]={"UP","DOWN","LEFT","RIGHT"};
    for (int a=0;kind==1 && a<4;++a) if (!strcmp(label,arrows[a])) { label[0]=(char)(a+1); label[1]=0; }
    return kind;
}
/* The label of a key-map source (see prompt_key_binding). */
static int prompt_key_name(int source, char *label, size_t size) {
    if (!label || size<9) return 0;
    label[0]=0;
    if (source==(MOUSE_SOURCE|1)) return 2;
    if (source==(MOUSE_SOURCE|2)) return 3;
    static const struct { int source; const char *label; } mouse[]={
        {MOUSE_SOURCE|4,"MMB"}, {MOUSE_SOURCE|8,"M4"}, {MOUSE_SOURCE|16,"M5"},
        {WHEEL_UP_SOURCE,"WHEEL"}, {WHEEL_DOWN_SOURCE,"WHEEL"}};
    const char *name=NULL;
    for (size_t i=0;i<sizeof(mouse)/sizeof(*mouse);++i) if (source==mouse[i].source) name=mouse[i].label;
    if (!name && source>0 && source<SDL_SCANCODE_COUNT) name=SDL_GetScancodeName((SDL_Scancode)source);
    if (!name || !*name) return 0;
    static const struct { const char *name, *label; } short_names[]={
        {"Left Ctrl","CTRL"}, {"Right Ctrl","CTRL"}, {"Left Shift","SHIFT"}, {"Right Shift","SHIFT"},
        {"Left Alt","ALT"}, {"Right Alt","ALT"}, {"Left GUI","WIN"}, {"Right GUI","WIN"},
        {"Return","ENTER"}, {"Keypad Enter","ENTER"}, {"Space","SPACE"}, {"Backspace","BKSP"},
        {"PageUp","PGUP"}, {"PageDown","PGDN"}, {"CapsLock","CAPS"}, {"Escape","ESC"},
        {"Up","UP"}, {"Down","DOWN"}, {"Left","LEFT"}, {"Right","RIGHT"}, {"Delete","DEL"}, {"Insert","INS"},
        /* The keypad: SDL3 names its keys "Keypad 8", "Keypad +", "Keypad ." (over 8 characters, and the
         * signs are drawn by the label font only since they were added there). */
        {"Keypad 0","KP0"}, {"Keypad 1","KP1"}, {"Keypad 2","KP2"}, {"Keypad 3","KP3"}, {"Keypad 4","KP4"},
        {"Keypad 5","KP5"}, {"Keypad 6","KP6"}, {"Keypad 7","KP7"}, {"Keypad 8","KP8"}, {"Keypad 9","KP9"},
        {"Keypad +","KP+"}, {"Keypad -","KP-"}, {"Keypad *","KP*"}, {"Keypad /","KP/"},
        {"Keypad .","KP."}, {"Keypad Decimal","KP."},
    };
    for (size_t i=0;i<sizeof(short_names)/sizeof(*short_names);++i)
        if (!SDL_strcasecmp(name,short_names[i].name)) { name=short_names[i].label; break; }
    const size_t n=strlen(name);
    if (n>8) return 0;
    for (size_t i=0;i<n;++i) {
        char c=name[i];
        if (c>='a' && c<='z') c=(char)(c-'a'+'A');
        if (!((c>='A' && c<='Z') || (c>='0' && c<='9') || c=='-' || c=='.' || c=='+' || c=='*' || c=='/')) { label[0]=0; return 0; }
        label[i]=c;
    }
    label[n]=0;
    return 1;
}

/* The Xbox button pressing a prompt icon's PS4 button (the pad map, GOW3_PAD_MAP): 4 and its
 * label (A B X Y LB RB LT RT LS RS MENU VIEW UP DOWN LEFT RIGHT), 0 when it keeps the PS4 icon. */
typedef struct { int source; const char *label; } PromptName;
static const PromptName xbox_names[]={
    {SDL_GAMEPAD_BUTTON_SOUTH,"A"}, {SDL_GAMEPAD_BUTTON_EAST,"B"}, {SDL_GAMEPAD_BUTTON_WEST,"X"},
    {SDL_GAMEPAD_BUTTON_NORTH,"Y"}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,"LB"}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,"RB"},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK,"LS"}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK,"RS"}, {SDL_GAMEPAD_BUTTON_START,"MENU"},
    {SDL_GAMEPAD_BUTTON_BACK,"VIEW"}, {SDL_GAMEPAD_BUTTON_TOUCHPAD,"VIEW"},
    {SDL_GAMEPAD_BUTTON_DPAD_UP,"UP"}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN,"DOWN"},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT,"LEFT"}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT,"RIGHT"}, {0,NULL}};
/* A Nintendo pad prints its letters the other way round: B at the bottom (SDL's south), A on the
 * right, Y on the left, X on top; L/R and ZL/ZR, + and -. */
static const PromptName nintendo_names[]={
    {SDL_GAMEPAD_BUTTON_SOUTH,"B"}, {SDL_GAMEPAD_BUTTON_EAST,"A"}, {SDL_GAMEPAD_BUTTON_WEST,"Y"},
    {SDL_GAMEPAD_BUTTON_NORTH,"X"}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,"L"}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,"R"},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK,"LS"}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK,"RS"}, {SDL_GAMEPAD_BUTTON_START,"PLUS"},
    {SDL_GAMEPAD_BUTTON_BACK,"MINUS"}, {SDL_GAMEPAD_BUTTON_TOUCHPAD,"MINUS"},
    {SDL_GAMEPAD_BUTTON_DPAD_UP,"UP"}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN,"DOWN"},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT,"LEFT"}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT,"RIGHT"}, {0,NULL}};
static int prompt_names_binding(unsigned icon, char *label, size_t size, const PromptName *names,
                                const char *left_trigger, const char *right_trigger) {
    static const uint32_t buttons[16]={BTN_TRIANGLE,BTN_CIRCLE,BTN_CROSS,BTN_SQUARE,
        BTN_L2,BTN_R2,BTN_L1,BTN_R1,BTN_OPTIONS,BTN_TOUCHPAD,BTN_L3,BTN_R3,BTN_UP,BTN_RIGHT,BTN_DOWN,BTN_LEFT};
    if (!label || size<8) return 0;
    label[0]=0;
    if (icon==OWL_ICON_TOUCHPAD) icon=9;
    if (icon>=16) {
        /* The sticks are the sticks; the d-pad pairs only while the d-pad presses the d-pad. */
        static const char *const sticks[]={"LSTICKX","LSTICKY","RSTICKX","RSTICKY"};
        const char *name=icon==OWL_ICON_LSTICK ? "LSTICK" : icon==OWL_ICON_RSTICK ? "RSTICK" :
            icon>=OWL_ICON_AXIS && icon<OWL_ICON_AXIS+OWL_ICON_AXES ? sticks[icon-OWL_ICON_AXIS] : NULL;
        if (!name) {
            static const char *const pairs[3]={"UD","LR","UDLR"};
            static const unsigned char want[3]={0x5,0xa,0xf}; /* d-pad icons 12 up 13 right 14 down 15 left */
            if (icon<OWL_ICON_UPDOWN || icon>OWL_ICON_DPAD) return 0;
            static const char *const dirs[4]={"UP","RIGHT","DOWN","LEFT"};
            for (unsigned k=0;k<4;++k) {
                char d[16];
                if (!(want[icon-OWL_ICON_UPDOWN] & 1u<<k)) continue;
                if (prompt_names_binding(12+k,d,sizeof(d),names,left_trigger,right_trigger)!=4 || strcmp(d,dirs[k])) return 0;
            }
            name=pairs[icon-OWL_ICON_UPDOWN];
        }
        memcpy(label,name,strlen(name)+1);
        return 4;
    }
    load_button_maps();
    const char *name=NULL;
    /* The triggers always press L2/R2 through their axes. */
    if (buttons[icon]==BTN_L2) name=left_trigger;
    if (buttons[icon]==BTN_R2) name=right_trigger;
    /* The touchpad is clicked with View (its right side) on pads without one. */
    for (int pass=0;pass<3 && !name;++pass) {
        const uint32_t ps=pass==0 ? buttons[icon] : buttons[icon]!=BTN_TOUCHPAD ? 0 : pass==1 ? CLICK_LEFT : CLICK_RIGHT;
        for (size_t i=0;ps && i<pad_map.count && !name;++i) {
            if (pad_map.entries[i].ps!=ps) continue;
            for (size_t j=0;names[j].label;++j)
                if (names[j].source==pad_map.entries[i].source) { name=names[j].label; break; }
        }
    }
    if (!name) return 0;
    memcpy(label,name,strlen(name)+1);
    return 4;
}
static int prompt_xbox_binding(unsigned icon, char *label, size_t size) {
    return prompt_names_binding(icon,label,size,xbox_names,"LT","RT");
}
static int prompt_nintendo_binding(unsigned icon, char *label, size_t size) {
    return prompt_names_binding(icon,label,size,nintendo_names,"ZL","ZR");
}

/* The maps can be rebuilt by a pad sample (rebinding in the menu): read them under the lock. */
int runtime_pad_prompt_binding(unsigned icon, char *label, size_t size) {
    pthread_mutex_lock(&lock);
    const int kind=prompt_key_binding(icon,label,size);
    pthread_mutex_unlock(&lock);
    return kind;
}
int runtime_pad_prompt_xbox_binding(unsigned icon, char *label, size_t size) {
    pthread_mutex_lock(&lock);
    const int kind=prompt_xbox_binding(icon,label,size);
    pthread_mutex_unlock(&lock);
    return kind;
}
int runtime_pad_prompt_nintendo_binding(unsigned icon, char *label, size_t size) {
    pthread_mutex_lock(&lock);
    const int kind=prompt_nintendo_binding(icon,label,size);
    pthread_mutex_unlock(&lock);
    return kind;
}
/* The DualSense set: the game's PS4 icons, but its Options button and touchpad drawn as the
 * DualSense's (EIconType 8 Start, 9 Select, the menus' touchpad image); the face buttons, sticks
 * and d-pad look the same. */
int runtime_pad_prompt_dualsense_binding(unsigned icon, char *label, size_t size) {
    const char *name=icon==8 ? "OPT5" : icon==9 || icon==OWL_ICON_TOUCHPAD ? "TOUCH5" : NULL;
    if (!label || size<7 || !name) return 0;
    memcpy(label,name,strlen(name)+1);
    return 4;
}
/* Read on every icon lookup: no lock (a pad sample rewrites `input` whole, an aligned word). */
unsigned runtime_pad_bindings_generation(void) {
    return __atomic_load_n(&input.bindings_generation,__ATOMIC_RELAXED);
}

/* OWL: adaptive trigger effects and player lights on a DualSense (src/runtime_pad_ds5.c), sent
 * only when the pad or the wanted effect changes. Triggers off while the menu is open, which
 * includes the way out through "Exit game". Called under lock. */
static void apply_triggers(SDL_Gamepad *g) {
    if (!g || SDL_GetGamepadType(g)!=SDL_GAMEPAD_TYPE_PS5) return;
    runtime_ds5_update(g,gow3gpu_overlay_captures_input() ? 0 : gow3gpu_adaptive_triggers(),now_us());
}

/* OWL: gyro aiming (pad_gyro.h). The sensor is switched on once per pad while the setting is on;
 * GOW3_GYRO_X/_Y scale (or flip) each axis. Called under lock. */
static void sample_gyro(SDL_Gamepad *g, int aiming) {
    static SDL_JoystickID enabled_id;
    static float sign_x, sign_y;
    float rate[3]={0,0,0}, out[2]={0,0};
    if (g && input.gyro_aim && SDL_GamepadHasSensor(g,SDL_SENSOR_GYRO)) {
        const SDL_JoystickID id=SDL_GetGamepadID(g);
        if (id!=enabled_id && SDL_SetGamepadSensorEnabled(g,SDL_SENSOR_GYRO,true)) {
            enabled_id=id;
            printf("Runtime: gyro aiming on (mode %d, sensitivity %.1f)\n",input.gyro_aim,input.gyro_sens);
        }
        if (sign_x==0.0f) { sign_x=mouse_direct_axis("GOW3_GYRO_X"); sign_y=mouse_direct_axis("GOW3_GYRO_Y"); }
        if (id==enabled_id && SDL_GetGamepadSensorData(g,SDL_SENSOR_GYRO,rate,3))
            gyro_look(rate,input.gyro_aim,aiming,input.gyro_sens,input.gyro_invert,sign_x,sign_y,out);
    }
    gyro_x=out[0]; gyro_y=out[1];
    if (out[0]!=0.0f || out[1]!=0.0f) { mouse_moved_us=now_us(); look_device=2; } /* raised turn limits, as for the mouse */
}

/* OWL: the light strip of a DualSense or DualShock 4 (setting light_strip): the game's colour
 * (scePadSetLightBar, as before), the player's own, or dark. Sent only when the pad or the wanted
 * colour changes, so a new pad and a change in the menu take effect at once. Called under lock. */
static struct { uint32_t colour; int known; } game_light;
static void apply_light_strip(SDL_Gamepad *g) {
    static SDL_JoystickID sent_id;
    static uint32_t sent;
    static int sent_mode, logged;
    if (!g) return;
    uint32_t wanted;
    if (input.light_strip==1) wanted=input.light_strip_color&0xffffffu;
    else if (input.light_strip==2) wanted=0;
    else if (game_light.known) wanted=game_light.colour;
    else return; /* the game has not set one yet: the pad keeps what it shows */
    const SDL_JoystickID id=SDL_GetGamepadID(g);
    const int mode_changed=input.light_strip!=sent_mode;
    if (id==sent_id && wanted==sent && !mode_changed) return;
    const uint8_t r=(uint8_t)(wanted>>16), green=(uint8_t)(wanted>>8), b=(uint8_t)wanted;
    const bool ok=SDL_SetGamepadLED(g,r,green,b);
    sent_id=id; sent=wanted; sent_mode=input.light_strip;
    if (mode_changed || logged<8) {
        if (!mode_changed) ++logged;
        printf("Runtime: light bar %u %u %u (%s)%s\n",r,green,b,
               input.light_strip==1 ? "custom" : input.light_strip==2 ? "off" : "game",ok ? "" : " (not supported)");
    }
}

/* GOW3_LIGHTBAR_LOG=1: every change of the colour the game asks for (whatever the setting, pad or
 * not), with the seconds since the first one and "new" the first time a colour shows up. */
static int lightbar_log(void) {
    static int log=-1;
    if (log<0) { const char *e=getenv("GOW3_LIGHTBAR_LOG"); log=e && e[0]=='1'; }
    return log;
}
static void log_game_light(uint32_t colour) {
    static uint32_t seen[512];
    static size_t seen_count;
    static uint64_t first;
    if (!lightbar_log()) return;
    if (!first) first=now_us();
    size_t i=0;
    while (i<seen_count && seen[i]!=colour) ++i;
    const int fresh=i==seen_count;
    if (fresh && seen_count<sizeof(seen)/sizeof(*seen)) seen[seen_count++]=colour;
    printf("Light bar log: %.3f s game colour %u %u %u #%06x%s\n",(double)(now_us()-first)/1e6,
           colour>>16,(colour>>8)&0xff,colour&0xff,colour,fresh ? " new" : "");
    fflush(stdout);
}

static void sample_host(PadData *d) {
    memset(d,0,sizeof(*d));
    d->left_x=d->left_y=d->right_x=d->right_y=128;
    d->orientation[3]=1.0f;
    d->connected=1; d->connected_count=connected_count ? connected_count : 1;
    d->timestamp=now_us();
    SDL_Gamepad *g=current_gamepad();
    gow3gpu_input_settings(&input);
    apply_triggers(g);
    apply_light_strip(g);
    gyro_x=gyro_y=0.0f; /* until this sample's gyro (none with the menu open or no pad) */
    if (gow3gpu_overlay_captures_input()) { /* settings menu open: neutral input */
        if (back_hold.since) back_hold.opened=1; /* the press that opened it stays with the menu */
        return;
    }
    const bool *k=SDL_WasInit(SDL_INIT_VIDEO) ? SDL_GetKeyboardState(NULL) : NULL;
    load_button_maps();
    if (!g) back_hold.since=0, back_hold.opened=0, back_hold.tap_until=0;
    if (g) {
        const uint32_t quick_tap=quick_menu_buttons(g,d->timestamp);
        for (size_t i=0;i<pad_map.count;++i) {
            if (input.quick_menu && pad_map.entries[i].source==SDL_GAMEPAD_BUTTON_BACK) continue;
            if (SDL_GetGamepadButton(g,(SDL_GamepadButton)pad_map.entries[i].source)) d->buttons|=pad_map.entries[i].ps;
        }
        d->buttons|=quick_tap;
        const uint32_t mapped=d->buttons;
        stick_axes(g,SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,&d->left_x,&d->left_y);
        stick_axes(g,SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY,&d->right_x,&d->right_y);
        if (abs((int)d->right_x-128)>24 || abs((int)d->right_y-128)>24) look_device=2;
        d->l2=trigger(SDL_GetGamepadAxis(g,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)); d->r2=trigger(SDL_GetGamepadAxis(g,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
        if (d->l2>30) d->buttons|=BTN_L2;
        if (d->r2>30) d->buttons|=BTN_R2;
        if (mapped & BTN_L2) d->l2=255;
        if (mapped & BTN_R2) d->r2=255;
        sample_gyro(g,(d->buttons & BTN_L2)!=0);
        if (d->buttons || d->l2>30 || d->r2>30 || far_from_center(d->left_x,d->left_y) ||
            far_from_center(d->right_x,d->right_y))
            __atomic_store_n(&prompt_device,2,__ATOMIC_RELAXED);
        static SDL_Gamepad *typed;
        if (typed!=g) {
            __atomic_store_n(&prompt_pad_set,owl_pad_family_prompts(prompt_family(g)),__ATOMIC_RELAXED);
            typed=g;
        }
        if (SDL_GetNumGamepadTouchpads(g)>0) {
            const int fingers=SDL_GetNumGamepadTouchpadFingers(g,0);
            for (int finger=0;finger<fingers && d->touch_count<2;++finger) {
                bool down=false;
                float x=0, y=0;
                if (SDL_GetGamepadTouchpadFinger(g,0,finger,&down,&x,&y,NULL) && down) {
                    d->touches[d->touch_count++]=(PadTouch){.x=touch_axis(x,1919),
                        .y=touch_axis(y,942),.id=(uint8_t)finger};
                }
            }
        }
    }
    /* Free camera: the game gets a neutral pad (the quick menu above still opens) and the mouse
     * is left to runtime_pad_free_camera_input. */
    if (__atomic_load_n(&free_camera,__ATOMIC_RELAXED)) {
        d->buttons=0; d->l2=d->r2=0; d->touch_count=0;
        d->left_x=d->left_y=d->right_x=d->right_y=128;
        mouse_vx=mouse_vy=mouse_raw_vx=mouse_raw_vy=0.0f;
        mouse_last_us=0;
        return;
    }
    /* The keyboard works with or without a gamepad: its buttons add to the pad's, and a stick
     * follows the keys only while one of them is held. */
    if (!k) return;
    /* Delete held: the mouse is a finger on the touchpad (as in shadPS4), for pads without one
     * (Killzone steers the OWL with swipes). The cursor's place in the game window is the place
     * on the touchpad; each press is a new touch id. */
    static bool mouse_touch_down;
    static uint8_t mouse_touch_id;
    SDL_Window *w=SDL_GetKeyboardFocus();
    if (k[SDL_SCANCODE_DELETE] && w && d->touch_count<2) {
        if (!mouse_touch_down) mouse_touch_id=(uint8_t)((mouse_touch_id+1)&0x7f);
        mouse_touch_down=true;
        float mx=0, my=0;
        int wx=0, wy=0, ww=0, wh=0;
        SDL_GetGlobalMouseState(&mx,&my);
        SDL_GetWindowPosition(w,&wx,&wy);
        SDL_GetWindowSize(w,&ww,&wh);
        if (ww>0 && wh>0)
            d->touches[d->touch_count++]=(PadTouch){.x=touch_axis((mx-wx)/ww,1919),
                .y=touch_axis((my-wy)/wh,942),.id=mouse_touch_id};
    } else {
        mouse_touch_down=false;
    }
    /* Mouse look: motion to the right stick, buttons and wheel to the mapped PS4 buttons. */
    float mdx=0, mdy=0;
    uint32_t mbuttons=0;
    int wheel=0;
    const uint64_t now=now_us();
    const int captured=mouse_cfg.look && gow3gpu_mouse_sample(&mdx,&mdy,&mbuttons,&wheel);
    if (wheel>0) wheel_until_us[0]=now+60000;
    if (wheel<0) wheel_until_us[1]=now+60000;
    int host_used=mdx!=0.0f || mdy!=0.0f;
    for (size_t i=0;i<key_map.count;++i)
        if (source_down(key_map.entries[i].source,k,captured ? mbuttons : 0,now)) {
            d->buttons|=key_map.entries[i].ps;
            host_used=1;
        }
    if (host_used) __atomic_store_n(&prompt_device,1,__ATOMIC_RELAXED);
    if (captured) {
        float dt=mouse_last_us ? (float)(now-mouse_last_us)*1e-6f : 1.0f/60.0f;
        if (dt<1.0f/1000.0f) dt=1.0f/1000.0f;
        if (dt>0.1f) dt=0.1f;
        /* Speed in pixels per second, smoothed over about 25 ms: the game reads the pad once a
         * frame, the mouse reports far more often and unevenly. */
        const float keep=SDL_expf(-dt/0.025f);
        mouse_vx=mouse_vx*keep+(mdx/dt)*(1.0f-keep);
        mouse_vy=mouse_vy*keep+((input.mouse_invert ? -mdy : mdy)/dt)*(1.0f-keep);
        if (mdx==0.0f && SDL_fabsf(mouse_vx)<30.0f) mouse_vx=0.0f;
        if (mdy==0.0f && SDL_fabsf(mouse_vy)<30.0f) mouse_vy=0.0f;
        if (mdx!=0.0f || mdy!=0.0f) { mouse_moved_us=now; look_device=1; }
        static float direct_smooth=-1.0f;
        if (direct_smooth<0.0f) direct_smooth=env_float("GOW3_MOUSE_DIRECT_SMOOTH",0.012f);
        const float keep_direct=SDL_expf(-dt/direct_smooth);
        mouse_raw_vx=mouse_raw_vx*keep_direct+(mdx/dt)*(1.0f-keep_direct);
        mouse_raw_vy=mouse_raw_vy*keep_direct+((input.mouse_invert ? -mdy : mdy)/dt)*(1.0f-keep_direct);
        if (mdx==0.0f && SDL_fabsf(mouse_raw_vx)<30.0f) mouse_raw_vx=0.0f;
        if (mdy==0.0f && SDL_fabsf(mouse_raw_vy)<30.0f) mouse_raw_vy=0.0f;
        if (!mouse_direct) {
            const uint8_t rx=mouse_axis(mouse_vx*input.mouse_sens), ry=mouse_axis(mouse_vy*input.mouse_sens);
            if (rx!=128) d->right_x=rx;
            if (ry!=128) d->right_y=ry;
        }
    } else {
        mouse_vx=mouse_vy=mouse_raw_vx=mouse_raw_vy=0.0f;
    }
    mouse_last_us=now;
    if (mouse_test_stick) {
        float v=0.0f;
        if (runtime_pad_mouse_test(&v)>=0 && !(mouse_test_pulse_ms>0 && (now-mouse_test_start_us)/1000u%1000u>=(uint64_t)mouse_test_pulse_ms))
            d->right_x=(uint8_t)SDL_clamp(128.0f+v*127.0f,0.0f,255.0f);
    }
    pad_look_x=pad_look_y=0.0f;
    aiming_down_sights=(d->buttons & BTN_L2)!=0;
    if (input.pad_look && mouse_direct) {
        const float fx=((float)d->right_x-128.0f)/127.0f, fy=((float)d->right_y-128.0f)/127.0f;
        const float m=SDL_sqrtf(fx*fx+fy*fy), dz=0.06f;
        if (m>dz) {
            float t=(m-dz)/(1.0f-dz);
            if (t>1.0f) t=1.0f;
            const float curve=input.pad_look_curve>=1.0f ? input.pad_look_curve : 1.6f;
            const float sens=(input.pad_look_sens>0.0f ? input.pad_look_sens : 1.0f)*
                             (aiming_down_sights && input.pad_ads>0.0f ? input.pad_ads : 1.0f);
            const float c=SDL_powf(t,curve)*PAD_LOOK_FULL*sens/m;
            pad_look_x=fx*c; pad_look_y=fy*c;
            mouse_moved_us=now; /* no turn ramp, like the mouse */
        }
        if (now-look_routine_us<200000) d->right_x=d->right_y=128;
    }
    if (d->buttons & BTN_L2) d->l2=255;
    if (d->buttons & BTN_R2) d->r2=255;
}

void runtime_pad_free_camera(int active) { __atomic_store_n(&free_camera,active!=0,__ATOMIC_RELAXED); }

/* GOW3_FLY_ROUTE=<file>: a scripted free-camera flight for unattended runs (shader coverage, tools/
 * shader_coverage.ps1). One segment per line: "seconds right up forward yaw_rate pitch_rate [speed]"
 * (move amounts -1..1 as on the sticks, rates in rad/s, speed in game units per second, default 6;
 * '#' starts a comment). GOW3_FLY_DELAY seconds (default 8) after the first camera update the free
 * camera switches on by itself (the F9 toggle), flies the route relative to where the player stands,
 * and switches off again; game.log gets "Fly route: started" and "Fly route: finished". It does
 * not need the window to have the keyboard focus. */
typedef struct { float seconds, move[3], yaw_rate, pitch_rate, speed; } FlySegment;
static int fly_route(float move[3], float look[4], float *speed, unsigned *keys) {
    static FlySegment *route; static size_t count;
    static float total; static int state; /* 0 unread, 1 waiting, 2 flying, 3 done, -1 off */
    static uint64_t t0;
    if (state<0 || state==3) return 0;
    if (state==0) {
        const char *path=getenv("GOW3_FLY_ROUTE");
        FILE *f=path && *path ? fopen(path,"r") : NULL;
        if (!f) { state=-1; if (path && *path) printf("Fly route: cannot read %s\n",path); return 0; }
        char line[256]; size_t cap=0;
        while (fgets(line,sizeof(line),f)) {
            char *hash=strchr(line,'#'); if (hash) *hash=0;
            FlySegment g={0,{0,0,0},0,0,6.0f};
            const int n=sscanf(line,"%f %f %f %f %f %f %f",&g.seconds,&g.move[0],&g.move[1],&g.move[2],&g.yaw_rate,&g.pitch_rate,&g.speed);
            if (n<6 || !(g.seconds>0) || g.seconds>600) continue;
            if (count==cap && !(route=realloc(route,(cap=cap ? cap*2 : 64)*sizeof(*route)))) { count=0; break; }
            route[count++]=g; total+=g.seconds;
        }
        fclose(f);
        if (!count) { state=-1; puts("Fly route: no segments in the file"); return 0; }
        const char *delay=getenv("GOW3_FLY_DELAY");
        const double wait=delay && *delay ? atof(delay) : 8.0;
        t0=now_us()+(uint64_t)(wait*1e6);
        state=1;
        printf("Fly route: %zu segments, %.0f s; starts %.0f s after the first camera update\n",count,total,wait);
    }
    const uint64_t now=now_us();
    if (state==1) {
        if (now<t0) return 0;
        *keys|=1; state=2; t0=now;
        puts("Fly route: started");
        return 0;
    }
    float t=(float)(now-t0)/1e6f;
    if (t>=total) {
        *keys|=1; state=3;
        puts("Fly route: finished");
        return 0;
    }
    size_t i=0;
    while (i+1<count && t>=route[i].seconds) { t-=route[i].seconds; ++i; }
    memcpy(move,route[i].move,3*sizeof(float));
    look[2]=route[i].yaw_rate; look[3]=route[i].pitch_rate;
    *speed=route[i].speed;
    return 1;
}

/* Keyboard: WASD move, Q/E down/up, arrows look, Shift faster, Ctrl slower. Mouse: look (the
 * menu's sensitivity and invert). Gamepad: left stick moves, right stick looks, L1/R1 down/up,
 * R2 faster, L2 slower. */
/* GOW3_FLY_RECORD=<file>: while the free camera is on, whatever flies it (keyboard, mouse, pad or a
 * route) is written in GOW3_FLY_ROUTE's format, one averaged segment per quarter second: fly a level
 * once by hand (F9 starts the camera, WASD/QE/mouse, F9 ends it) and replay the file in unattended
 * runs. Mouse turns become turn rates over their segment. */
static void fly_record(int active, const float move[3], const float look[4], float speed) {
    static FILE *file; static int checked, opened, seen; static uint64_t last; static float elapsed, sum_move[3], sum_yaw, sum_pitch, sum_speed;
    if (!checked) { checked=1; const char *path=getenv("GOW3_FLY_RECORD"); if (path && *path) file=fopen(path,"w"); opened=file!=NULL; }
    if (!opened) return;
    const int camera=__atomic_load_n(&free_camera,__ATOMIC_RELAXED);
    const uint64_t now=now_us();
    float dt=last ? (float)(now-last)/1e6f : 0.0f;
    last=now;
    if (dt>0.1f) dt=0.1f;
    if (camera) seen=1;
    if (active && camera && file) {
        for (int i=0;i<3;++i) sum_move[i]+=move[i]*dt;
        sum_yaw+=look[0]+look[2]*dt; sum_pitch+=look[1]+look[3]*dt; sum_speed+=speed*dt;
        elapsed+=dt;
    }
    if (file && elapsed>0 && (elapsed>=0.25f || (seen && !camera && !active))) {
        fprintf(file,"%.3f %.3f %.3f %.3f %.4f %.4f %.2f\n",elapsed,sum_move[0]/elapsed,sum_move[1]/elapsed,sum_move[2]/elapsed,
                sum_yaw/elapsed,sum_pitch/elapsed,sum_speed/elapsed);
        fflush(file);
        elapsed=sum_move[0]=sum_move[1]=sum_move[2]=sum_yaw=sum_pitch=sum_speed=0;
    }
    if (file && seen && !camera && !active) { /* the camera went off: the file is complete */
        fclose(file); file=NULL;
        puts("Fly route: recording written");
    }
}
static int free_camera_input_raw(float move[3], float look[4], float *speed, unsigned *keys);
int runtime_pad_free_camera_input(float move[3], float look[4], float *speed, unsigned *keys) {
    const int active=free_camera_input_raw(move,look,speed,keys);
    fly_record(active,move,look,*speed);
    return active;
}
static int free_camera_input_raw(float move[3], float look[4], float *speed, unsigned *keys) {
    static int f9_was_down, f10_was_down, f8_was_down;
    memset(move,0,3*sizeof(float)); memset(look,0,4*sizeof(float));
    *speed=4.0f; *keys=0;
    if (fly_route(move,look,speed,keys)) return 1;
    if (*keys) return 0; /* the route's own toggle */
    if (!SDL_WasInit(SDL_INIT_VIDEO)) return 0;
    const bool *k=SDL_GetKeyboardState(NULL);
    const int f9=k[SDL_SCANCODE_F9], f10=k[SDL_SCANCODE_F10], f8=k[SDL_SCANCODE_F8];
    const int allowed=SDL_GetKeyboardFocus()!=NULL && !gow3gpu_overlay_captures_input();
    if (allowed && f9 && !f9_was_down) *keys|=1;
    if (allowed && f10 && !f10_was_down) *keys|=2;
    if (allowed && f8 && !f8_was_down) *keys|=4; /* photo mode (probe.c) */
    f9_was_down=f9; f10_was_down=f10; f8_was_down=f8;
    if (!__atomic_load_n(&free_camera,__ATOMIC_RELAXED)) return 0; /* the mouse stays the game's */
    float mdx=0, mdy=0;
    uint32_t mbuttons=0;
    int wheel=0;
    const int captured=gow3gpu_mouse_sample(&mdx,&mdy,&mbuttons,&wheel); /* taken even when unused */
    if (!allowed) return 0;
    move[0]=(float)(k[SDL_SCANCODE_D]-k[SDL_SCANCODE_A]);
    move[1]=(float)(k[SDL_SCANCODE_E]-k[SDL_SCANCODE_Q]);
    move[2]=(float)(k[SDL_SCANCODE_W]-k[SDL_SCANCODE_S]);
    look[2]=1.5f*(k[SDL_SCANCODE_RIGHT]-k[SDL_SCANCODE_LEFT]);
    look[3]=1.5f*(k[SDL_SCANCODE_UP]-k[SDL_SCANCODE_DOWN]);
    if (captured) {
        const float gain=0.0025f*input.mouse_sens;
        look[0]=mdx*gain;
        look[1]=(input.mouse_invert ? mdy : -mdy)*gain;
    }
    float fast=k[SDL_SCANCODE_LSHIFT]||k[SDL_SCANCODE_RSHIFT] ? 1.0f : 0.0f;
    float slow=k[SDL_SCANCODE_LCTRL]||k[SDL_SCANCODE_RCTRL] ? 1.0f : 0.0f;
    pthread_mutex_lock(&lock);
    SDL_Gamepad *g=current_gamepad();
    if (g) {
        const float dead=0.15f;
        float a[4];
        static const SDL_GamepadAxis axes[4]={SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,
                                              SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY};
        for (int i=0;i<4;++i) {
            a[i]=SDL_GetGamepadAxis(g,axes[i])/32767.0f;
            a[i]=a[i]>dead ? (a[i]-dead)/(1.0f-dead) : a[i]<-dead ? (a[i]+dead)/(1.0f-dead) : 0.0f;
        }
        move[0]+=a[0]; move[2]-=a[1];
        move[1]+=(float)(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)-
                         SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER));
        look[2]+=2.5f*a[2];
        look[3]-=2.5f*(input.mouse_invert ? -a[3] : a[3]);
        fast=SDL_max(fast,SDL_GetGamepadAxis(g,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)/32767.0f);
        slow=SDL_max(slow,SDL_GetGamepadAxis(g,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)/32767.0f);
    }
    pthread_mutex_unlock(&lock);
    *speed=4.0f*(1.0f+3.0f*fast)*(1.0f-0.85f*slow);
    return 1;
}

/* GOW3_PAD_FILE=<file>: scripted input for automated runs. The file holds whitespace-separated
 * tokens, re-read when it changes: button names (cross circle square triangle l1 r1 l2 r2 l3 r3
 * options touchpad touchpad_left touchpad_right up down left right) are held while listed;
 * touchpad is the left side; lx= ly= rx= ry= (0..255) override the sticks; prompts=0..5 sets the
 * Button prompts setting until the next prompts= (tests of the icon sets). An empty file releases
 * everything else. */
static struct { uint32_t buttons; int stick[4]; } injected={0,{-1,-1,-1,-1}};
static int replay_armed;      /* 1 while a GOW3_PAD_REPLAY recording plays, 2 once it ended */
static uint64_t replay_start; /* 0: (re)start at the next sample */
static void read_inject(void) {
    static const char *path; static int checked; static uint64_t last_check; static struct timespec mtime;
    if (!checked) { path=getenv("GOW3_PAD_FILE"); checked=1; }
    if (!path || !*path) return;
    uint64_t now=now_us();
    if (now-last_check<20000) return;
    last_check=now;
    struct stat st;
    if (stat(path,&st)!=0) return;
#ifdef _WIN32
    /* Whole-second mtimes: the size tells two edits within a second apart. */
    if (st.st_mtime==mtime.tv_sec && st.st_size==mtime.tv_nsec) return;
    mtime=(struct timespec){st.st_mtime,(long)st.st_size};
#else
    if (st.st_mtim.tv_sec==mtime.tv_sec && st.st_mtim.tv_nsec==mtime.tv_nsec) return;
    mtime=st.st_mtim;
#endif
    FILE *f=fopen(path,"r");
    if (!f) return;
    static const char *sticks[]={"lx=","ly=","rx=","ry="};
    injected.buttons=0;
    for (int i=0;i<4;++i) injected.stick[i]=-1;
    char token[64];
    while (fscanf(f,"%63s",token)==1) {
        if (!strcmp(token,"replay") && replay_armed!=1) { replay_armed=1; replay_start=0; } /* GOW3_PAD_REPLAY */
        for (size_t i=0;i<sizeof(ps_names)/sizeof(*ps_names);++i) if (!strcmp(token,ps_names[i].name)) injected.buttons|=ps_names[i].ps;
        for (int i=0;i<4;++i) if (!strncmp(token,sticks[i],3)) { int v=atoi(token+3); injected.stick[i]=v<0 ? 0 : v>255 ? 255 : v; }
        if (!strncmp(token,"prompts=",8) && token[8]>='0' && token[8]<='5' && !token[9]) {
            __atomic_store_n(&injected_prompt_style,token[8]-'0',__ATOMIC_RELAXED);
            printf("Runtime: pad file: Button prompts setting %c\n",token[8]);
        }
    }
    fclose(f);
    printf("Runtime: pad file: buttons 0x%x sticks %d %d %d %d\n",injected.buttons,
           injected.stick[0],injected.stick[1],injected.stick[2],injected.stick[3]);
}
/* GOW3_PAD_RECORD=<file>: F9 starts and stops recording the pad state (gamepad or keyboard) with
 * the time since F9; GOW3_PAD_REPLAY=<file> plays such a recording back, started by the token
 * "replay" in GOW3_PAD_FILE (scripted tests repeat a route the player ran once). Lines: ms buttons
 * lx ly rx ry l2 r2, written when the state changes. */
typedef struct { uint32_t ms, buttons; uint8_t axes[4], l2, r2; } PadSample;
static FILE *record_file;
static uint64_t record_start;
static PadSample record_last;
static void record_sample(const PadData *d) {
    static const char *path; static int checked, f9_was_down;
    if (!checked) { path=getenv("GOW3_PAD_RECORD"); checked=1; }
    if (!path || !*path || !sdl_ready) return;
    const bool *k=SDL_GetKeyboardState(NULL);
    const int f9=k && k[SDL_SCANCODE_F9];
    if (f9 && !f9_was_down) {
        if (record_file) {
            fclose(record_file); record_file=NULL;
            printf("Runtime: pad recording stopped (%s)\n",path);
        } else if ((record_file=fopen(path,"w"))) {
            record_start=now_us();
            memset(&record_last,0xff,sizeof(record_last));
            printf("Runtime: pad recording started (%s, F9 stops)\n",path);
        }
    }
    f9_was_down=f9;
    if (!record_file) return;
    PadSample s={(uint32_t)((now_us()-record_start)/1000),d->buttons,
                 {d->left_x,d->left_y,d->right_x,d->right_y},d->l2,d->r2};
    if (s.buttons==record_last.buttons && !memcmp(s.axes,record_last.axes,4) &&
        s.l2==record_last.l2 && s.r2==record_last.r2) return;
    record_last=s;
    fprintf(record_file,"%u %u %u %u %u %u %u %u\n",s.ms,s.buttons,s.axes[0],s.axes[1],s.axes[2],
            s.axes[3],s.l2,s.r2);
    fflush(record_file);
}
static PadSample *replay; static size_t replay_count, replay_next;
static void replay_sample(PadData *d) {
    if (!replay_armed) return;
    if (!replay_start) {
        static int loaded;
        if (!loaded) {
            loaded=1;
            const char *path=getenv("GOW3_PAD_REPLAY");
            FILE *f=path ? fopen(path,"r") : NULL;
            PadSample s; unsigned v[8]; size_t cap=0;
            while (f && fscanf(f,"%u %u %u %u %u %u %u %u",&v[0],&v[1],&v[2],&v[3],&v[4],&v[5],&v[6],&v[7])==8) {
                s=(PadSample){v[0],v[1],{(uint8_t)v[2],(uint8_t)v[3],(uint8_t)v[4],(uint8_t)v[5]},(uint8_t)v[6],(uint8_t)v[7]};
                if (replay_count==cap && !(replay=realloc(replay,(cap=cap ? cap*2 : 1024)*sizeof(*replay)))) break;
                replay[replay_count++]=s;
            }
            if (f) fclose(f);
            printf("Runtime: pad replay of %zu samples from %s\n",replay_count,path ? path : "(unset)");
        }
        replay_start=now_us();
        replay_next=0;
    }
    const uint32_t ms=(uint32_t)((now_us()-replay_start)/1000);
    while (replay_next<replay_count && replay[replay_next].ms<=ms) ++replay_next;
    if (!replay_next) return;
    if (replay_next==replay_count && ms>replay[replay_count-1].ms+500) {
        if (replay_armed==1) { puts("Runtime: pad replay finished"); replay_armed=2; }
        return;
    }
    const PadSample *s=&replay[replay_next-1];
    d->buttons=s->buttons;
    d->left_x=s->axes[0]; d->left_y=s->axes[1]; d->right_x=s->axes[2]; d->right_y=s->axes[3];
    d->l2=s->l2; d->r2=s->r2;
}
/* After the menu or the text dialog closes, buttons still held (the Cross that accepted a
 * name) stay hidden until released: the game would take them as a new press. */
static int hold_after_capture;
static void sample(PadData *d) {
    sample_host(d);
    if (gow3gpu_overlay_captures_input()) {
        hold_after_capture=1; click.side=-1;
        /* GOW3_PAD_FILE also drives the OWL page (src/runtime_owl_menu.c) while it is open:
         * D-pad or left stick, Cross, Circle. */
        read_inject();
        const int ly=injected.stick[1], lx=injected.stick[0];
        gow3gpu_owl_pad_file(((injected.buttons & BTN_UP) || (ly>=0 && ly<64) ? 1 : 0) |
                             ((injected.buttons & BTN_DOWN) || ly>192 ? 2 : 0) |
                             ((injected.buttons & BTN_LEFT) || (lx>=0 && lx<64) ? 4 : 0) |
                             ((injected.buttons & BTN_RIGHT) || lx>192 ? 8 : 0) |
                             (injected.buttons & BTN_CROSS ? 16 : 0) | (injected.buttons & BTN_CIRCLE ? 32 : 0));
        return;
    }
    record_sample(d); /* the click sources as they are: a replay plays them again */
    read_inject();
    replay_sample(d);
    d->buttons|=injected.buttons;
    if (injected.buttons & BTN_L2) d->l2=255;
    if (injected.buttons & BTN_R2) d->r2=255;
    uint8_t *axes[4]={&d->left_x,&d->left_y,&d->right_x,&d->right_y};
    for (int i=0;i<4;++i) if (injected.stick[i]>=0) *axes[i]=(uint8_t)injected.stick[i];
    /* The movement sources (keys, or pad buttons mapped to them) drive the left stick. */
    const uint32_t move=d->buttons & MOVE_MASK;
    d->buttons&=~MOVE_MASK;
    key_axis(&d->left_x,move & MOVE_LEFT,move & MOVE_RIGHT);
    key_axis(&d->left_y,move & MOVE_FORWARD,move & MOVE_BACK);
    play_swipe(d);
    play_click(d);
    if (hold_after_capture) {
        if (d->buttons) d->buttons=0;
        else hold_after_capture=0;
    }
    /* OWL page in the game's Options closed (src/runtime_owl_menu.c): one Circle press so the
     * game's own page under it goes back to Options. */
    if (gow3gpu_owl_back_tap()) d->buttons|=BTN_CIRCLE;
}

static ABI int32_t pad_init(void) { pthread_mutex_lock(&lock); initialized=1; pthread_mutex_unlock(&lock); return 0; }
static ABI int32_t pad_open(int32_t user, int32_t type, int32_t index, const void *param) {
    (void)param;
    if (!initialized) return ERR_NOT_INITIALIZED;
    if (user!=1) return ERR_INVALID_ARG;
    if (type!=0 && type!=2) return ERR_INVALID_ARG; /* standard / special port */
    if (index) return ERR_INVALID_ARG;
    pthread_mutex_lock(&lock);
    int already=opened; opened=1;
    pthread_mutex_unlock(&lock);
    if (already) return ERR_ALREADY_OPENED;
    puts("Runtime: pad opened for user 1 (SDL gamepad or keyboard)");
    return PAD_HANDLE;
}
static ABI int32_t pad_close(int32_t handle) {
    if (handle!=PAD_HANDLE || !opened) return ERR_INVALID_HANDLE;
    opened=0; return 0;
}
static ABI int32_t pad_read_state(int32_t handle, PadData *data) {
    if (handle!=PAD_HANDLE || !opened) return ERR_INVALID_HANDLE;
    if (!data) return ERR_INVALID_ARG;
    pthread_mutex_lock(&lock);
    sample(data); ++reads;
    runtime_ds5_note_r2((data->buttons & BTN_R2)!=0); /* R2 as the game sees it (pad, mouse, pad file) */
    pthread_mutex_unlock(&lock);
    return 0;
}
/* Buffered read: the port samples once per call, so one entry is returned. */
static ABI int32_t pad_read(int32_t handle, PadData *data, int32_t count) {
    if (handle!=PAD_HANDLE || !opened) return ERR_INVALID_HANDLE;
    if (!data || count<1 || count>64) return ERR_INVALID_ARG;
    pad_read_state(handle,data);
    return 1;
}
static ABI int32_t pad_info(int32_t handle, ControllerInfo *info) {
    if (handle!=PAD_HANDLE || !opened) return ERR_INVALID_HANDLE;
    if (!info) return ERR_INVALID_ARG;
    memset(info,0,sizeof(*info));
    info->pixel_density=44.86f; info->resolution_x=1920; info->resolution_y=943;
    info->dead_zone_left=info->dead_zone_right=2;
    info->connection_type=0; info->connected=1; info->device_class=0;
    pthread_mutex_lock(&lock);
    current_gamepad();
    info->connected_count=connected_count ? connected_count : 1;
    pthread_mutex_unlock(&lock);
    return 0;
}
static ABI int32_t pad_vibration(int32_t handle, const uint8_t *param) {
    if (handle!=PAD_HANDLE || !opened) return ERR_INVALID_HANDLE;
    if (!param) return ERR_INVALID_ARG;
    pthread_mutex_lock(&lock);
    SDL_Gamepad *g=current_gamepad();
    /* The menu's vibration strength scales the game's motors (0: off). */
    const unsigned percent=(unsigned)gow3gpu_vibration_percent();
    if (g) SDL_RumbleGamepad(g,(uint16_t)(param[0]*257u*percent/100u),(uint16_t)(param[1]*257u*percent/100u),1000);
    pthread_mutex_unlock(&lock);
    return 0;
}
static ABI int32_t pad_ok_handle(int32_t handle) { return handle==PAD_HANDLE && opened ? 0 : ERR_INVALID_HANDLE; }
static ABI int32_t pad_ok_handle_flag(int32_t handle, uint8_t flag) { (void)flag; return pad_ok_handle(handle); }

/* OWL: the game's light bar colour reaches the controller (it was accepted and ignored), unless
 * the light_strip setting says otherwise (apply_light_strip). The game may set it every frame. */
static ABI int32_t pad_light_bar(int32_t handle, const uint8_t *rgb) {
    if (handle!=PAD_HANDLE || !opened) return ERR_INVALID_HANDLE;
    if (!rgb) return ERR_INVALID_ARG;
    pthread_mutex_lock(&lock);
    const uint32_t colour=(uint32_t)rgb[0]<<16|(uint32_t)rgb[1]<<8|rgb[2];
    if (!game_light.known || colour!=game_light.colour) log_game_light(colour);
    runtime_ds5_game_light(colour); /* the player lights' health */
    game_light.colour=colour; game_light.known=1;
    gow3gpu_input_settings(&input);
    apply_light_strip(current_gamepad());
    pthread_mutex_unlock(&lock);
    return 0;
}
/* Accepted and ignored, as before; logged with the colours. */
static ABI int32_t pad_light_bar_reset(int32_t handle) {
    if (handle!=PAD_HANDLE || !opened) return ERR_INVALID_HANDLE;
    static int logged;
    if (lightbar_log() && logged<100) { ++logged; puts("Light bar log: the game reset the light bar"); fflush(stdout); }
    return 0;
}
static const RuntimeExport exports[]={
    {"scePadSetLightBar",pad_light_bar}, {"scePadResetLightBar",pad_light_bar_reset},
    {"scePadInit",pad_init}, {"scePadOpen",pad_open}, {"scePadClose",pad_close},
    {"scePadReadState",pad_read_state}, {"scePadRead",pad_read},
    {"scePadGetControllerInformation",pad_info}, {"scePadSetVibration",pad_vibration},
    {"scePadResetOrientation",pad_ok_handle},
    {"scePadSetAngularVelocityDeadbandState",pad_ok_handle_flag}, {"scePadSetTiltCorrectionState",pad_ok_handle_flag},
    {"scePadSetMotionSensorState",pad_ok_handle_flag},
};
uintptr_t runtime_pad_resolve(const char *name) { return RUNTIME_LOOKUP(exports,name); }
void runtime_pad_report(void) { printf("Runtime: pad reads=%zu, gamepad=%s\n",reads,gamepad ? SDL_GetGamepadName(gamepad) : "none"); }

/* probe --gamepad: runs before any game state exists, so it uses its own SDL gamepad and leaves
 * the lock and statics above alone. run.py parses this line; keep the format. */
static const char *label_name(SDL_GamepadButtonLabel label) {
    switch (label) {
    case SDL_GAMEPAD_BUTTON_LABEL_A: return "a";
    case SDL_GAMEPAD_BUTTON_LABEL_B: return "b";
    case SDL_GAMEPAD_BUTTON_LABEL_X: return "x";
    case SDL_GAMEPAD_BUTTON_LABEL_Y: return "y";
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "cross";
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "circle";
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "square";
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "triangle";
    default: return "unknown";
    }
}
int runtime_pad_describe(void) {
    SDL_Gamepad *g=NULL;
    const bool ready=SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    /* No event loop yet, so pads show up only after a pump: poll for about 300 ms. */
    for (int waited=0; ready && !g && waited<30; ++waited) {
        SDL_PumpEvents();
        int count=0;
        SDL_JoystickID *ids=SDL_GetGamepads(&count);
        if (ids && count>0) g=SDL_OpenGamepad(ids[0]);
        SDL_free(ids);
        if (!g) SDL_Delay(10);
    }
    if (!g) puts("Gamepad: none");
    else {
        const char *type=SDL_GetGamepadStringForType(SDL_GetGamepadType(g));
        const char *name=SDL_GetGamepadName(g);
        printf("Gamepad: type=%s south=%s east=%s west=%s north=%s name=%s\n",
               type ? type : "unknown",
               label_name(SDL_GetGamepadButtonLabel(g,SDL_GAMEPAD_BUTTON_SOUTH)),
               label_name(SDL_GetGamepadButtonLabel(g,SDL_GAMEPAD_BUTTON_EAST)),
               label_name(SDL_GetGamepadButtonLabel(g,SDL_GAMEPAD_BUTTON_WEST)),
               label_name(SDL_GetGamepadButtonLabel(g,SDL_GAMEPAD_BUTTON_NORTH)),
               name ? name : "unknown");
        SDL_CloseGamepad(g);
    }
    if (ready) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    return g!=NULL;
}
