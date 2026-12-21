#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../src/runtime_pad.c"
#include "../src/prompt_art.h"
#include "../src/prompt_hook.h"
#ifdef _WIN32
#define setenv(name, value, overwrite) _putenv_s(name, value)
#endif

/* No assert() here: on Windows a failed one raises a modal dialog. Say what failed and exit. */
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
static int capture;
static int vibration_percent=100;
static uint16_t rumble_low, rumble_high;
int gow3gpu_overlay_captures_input(void) { return capture; }
int gow3gpu_vibration_percent(void) { return vibration_percent; }
/* The rest of the overlay: nothing rebound or changed, no mouse. */
void gow3gpu_mouse_configure(int look) { (void)look; }
void gow3gpu_input_settings(Gow3InputSettings *out) { (void)out; }
int gow3gpu_mouse_sample(float *dx, float *dy, uint32_t *buttons, int *wheel) {
    (void)dx; (void)dy; (void)buttons; (void)wheel;
    return 0;
}
int gow3gpu_adaptive_triggers(void) { return 0; }
static int quick_menu_opened;
void gow3gpu_quick_menu_open(void) { ++quick_menu_opened; }
static const char *menu_keys=""; /* the keyboard bindings the menu hands over */
void gow3gpu_button_maps(char *keys, uint64_t keys_size, char *pad, uint64_t pad_size) {
    (void)pad_size;
    snprintf(keys,(size_t)keys_size,"%s",menu_keys);
    pad[0]=0;
}

static bool SDLCALL record_rumble(void *userdata, uint16_t low, uint16_t high) {
    (void)userdata;
    rumble_low=low;
    rumble_high=high;
    return true;
}
uintptr_t runtime_lookup(const RuntimeExport *table, size_t count, const char *name) {
    (void)table; (void)count; (void)name;
    return 0;
}

static void inject(const char *path, const char *tokens) {
    FILE *f=fopen(path,"w");
    CHECK(f);
    fputs(tokens,f);
    fclose(f);
    usleep(25000);
}
static PadData read_pad(void) {
    PadData d;
    CHECK(pad_read_state(1,&d)==0);
    return d;
}
/* One finger in the middle of the left (480) or right (1440) half of the touchpad. */
static int touch_at(const PadData *d, int x) {
    return d->touch_count==1 && d->touches[0].x==x && d->touches[0].y==471;
}
static void pump(void) { SDL_UpdateJoysticks(); SDL_UpdateGamepads(); }

int main(void) {
#ifdef _WIN32
    /* MSYS2's shell sets TMPDIR=/tmp, which a native Windows program cannot use: TEMP comes first. */
    const char *tmp=getenv("TEMP") ? getenv("TEMP") : getenv("TMP") ? getenv("TMP") : getenv("TMPDIR") ? getenv("TMPDIR") : ".";
#else
    const char *tmp=getenv("TMPDIR") ? getenv("TMPDIR") : getenv("TEMP") ? getenv("TEMP") : "/tmp";
#endif
    char path[1024];
    snprintf(path,sizeof(path),"%s/gow3-pad-test-XXXXXX",tmp);
    int fd=mkstemp(path);
    if (fd<0) fprintf(stderr,"cannot create %s (set TMPDIR to a folder the program can use)\n",path);
    CHECK(fd>=0);
    close(fd);
    setenv("GOW3_PAD_FILE",path,1);
    setenv("SDL_VIDEODRIVER","dummy",1);
    /* Only the virtual test controller is a gamepad, whatever is plugged in. */
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT,"0x1d50/0x6189");
    CHECK(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMEPAD));
    CHECK(pad_init()==0 && pad_open(1,0,0,NULL)==1);

    /* The on-screen key prompt of a keypad key (Lesca issue #112): SDL3 names them "Keypad 8",
     * "Keypad +", longer than the 8 characters a label may have, so they had no label. The first
     * call loads the maps; then Cross's key is set to each keypad key in turn. */
    {
        char label[16];
        (void)runtime_pad_prompt_binding(2,label,sizeof(label));
        CHECK(key_map.entries[0].ps==BTN_CROSS);
        static const struct { int scancode; const char *label; } keypad[]={
            {SDL_SCANCODE_KP_0,"KP0"}, {SDL_SCANCODE_KP_1,"KP1"}, {SDL_SCANCODE_KP_2,"KP2"}, {SDL_SCANCODE_KP_3,"KP3"},
            {SDL_SCANCODE_KP_4,"KP4"}, {SDL_SCANCODE_KP_5,"KP5"}, {SDL_SCANCODE_KP_6,"KP6"}, {SDL_SCANCODE_KP_7,"KP7"},
            {SDL_SCANCODE_KP_8,"KP8"}, {SDL_SCANCODE_KP_9,"KP9"}, {SDL_SCANCODE_KP_PLUS,"KP+"}, {SDL_SCANCODE_KP_MINUS,"KP-"},
            {SDL_SCANCODE_KP_MULTIPLY,"KP*"}, {SDL_SCANCODE_KP_DIVIDE,"KP/"}, {SDL_SCANCODE_KP_PERIOD,"KP."},
            {SDL_SCANCODE_KP_DECIMAL,"KP."}, {SDL_SCANCODE_KP_ENTER,"ENTER"},
            /* Keys that were labelled before keep their labels; others without one keep the PS4 icon. */
            {SDL_SCANCODE_SPACE,"SPACE"}, {SDL_SCANCODE_Q,"Q"}, {SDL_SCANCODE_KP_EQUALS,NULL},
            {SDL_SCANCODE_KP_000,NULL}, {SDL_SCANCODE_KP_MEMSTORE,NULL}};
        for (size_t i=0;i<sizeof(keypad)/sizeof(*keypad);++i) {
            key_map.entries[0].source=keypad[i].scancode;
            const int kind=runtime_pad_prompt_binding(2,label,sizeof(label));
            if (keypad[i].label) {
                CHECK(kind==1 && !strcmp(label,keypad[i].label));
                /* Every character of the label has pixels in the art's font, so it is drawn. */
                for (const char *c=label;*c;++c) {
                    unsigned bits=0;
                    for (unsigned row=0;row<7;++row) bits|=gow3_prompt_font_row(*c,row);
                    CHECK(bits);
                }
            } else CHECK(kind==0);
        }
        key_map.entries[0].source=SDL_SCANCODE_SPACE;
    }

    /* A rebind in the menu (Lesca issue #112): the bindings' generation moves, the prompt reads the
     * new key at once, and the prompt copies already in use take the new art in place. */
    {
        char label[16];
        const unsigned before=runtime_pad_bindings_generation();
        menu_keys="cross=Keypad 8";
        input.bindings_generation=before+1;
        CHECK(runtime_pad_bindings_generation()==before+1);
        CHECK(runtime_pad_prompt_binding(2,label,sizeof(label))==1 && !strcmp(label,"KP8"));
        menu_keys="";
        input.bindings_generation=before+2;
        CHECK(runtime_pad_prompt_binding(2,label,sizeof(label))==1 && !strcmp(label,"SPACE"));

        static Gow3PromptAtlas live, fresh;
        live.holder[0]=0x1000; live.glyphs=1; live.supported=1u<<2; live.uv[0][0]=0.5f;
        for (unsigned k=0;k<GOW3_PROMPT_HOLDERS;++k) live.pc_holders[k][0]=0x1000;
        live.original_holders[0]=0x77; live.resource[0]=0xaa; live.resource[3]=0x1000;
        fresh.holder[0]=0x2000; fresh.glyphs=2; fresh.supported=(1u<<2)|(1u<<3); fresh.uv[1][0]=0.25f;
        gow3_prompt_refresh(&live,&fresh);
        CHECK(live.glyphs==2 && live.supported==fresh.supported && live.uv[1][0]==0.25f);
        CHECK(live.holder[0]==0x2000 && live.resource[3]==0x2000 && live.resource[0]==0xaa);
        for (unsigned k=0;k<GOW3_PROMPT_HOLDERS;++k) CHECK(live.pc_holders[k][0]==0x2000);
        CHECK(live.original_holders[0]==0x77); /* commands still find their way back */
        CHECK(gow3_prompt_owns(&live,0x1000) && gow3_prompt_owns(&live,0x2000) && !gow3_prompt_owns(&live,0x3000));
        gow3_prompt_refresh(&live,NULL); /* nothing has art now: every quad goes back to the PS4 icon */
        CHECK(live.glyphs==0 && live.supported==0 && live.holder[0]==0x2000);
        for (uint64_t t=0x3000;t<0x3000+10*0x100;t+=0x100) {
            fresh.holder[0]=t;
            gow3_prompt_refresh(&live,&fresh);
        }
        CHECK(gow3_prompt_owns(&live,0x3900) && gow3_prompt_owns(&live,0x3100) && !gow3_prompt_owns(&live,0x1000));

        static Gow3PromptMenu menu, again;
        menu.sheets=2;
        menu.sheet[0].original_texture=0xa0; menu.sheet[0].holder[0]=0xa1; menu.sheet[0].glyphs=1;
        menu.sheet[1].original_texture=0xb0; menu.sheet[1].holder[0]=0xb1; menu.sheet[1].glyphs=1;
        menu.images=2; menu.image[0]=0x10; menu.image_sheet[0]=0; menu.image[1]=0x11; menu.image_sheet[1]=1;
        /* Drawn again: sheet a has no key now, b has new art, c has keys only now. */
        again.sheets=3;
        again.sheet[0].original_texture=0xb0; again.sheet[0].holder[0]=0xb2; again.sheet[0].glyphs=1;
        again.sheet[1].original_texture=0xa0;
        again.sheet[2].original_texture=0xc0; again.sheet[2].holder[0]=0xc2; again.sheet[2].glyphs=1;
        again.images=2; again.image[0]=0x11; again.image_sheet[0]=0; again.rect[0][0]=5;
        again.image[1]=0x12; again.image_sheet[1]=2;
        gow3_prompt_refresh_menu(&menu,&again);
        CHECK(menu.sheets==3 && menu.sheet[0].glyphs==0 && menu.sheet[1].holder[0]==0xb2 && menu.sheet[1].glyphs==1);
        CHECK(menu.sheet[2].original_texture==0xc0 && menu.sheet[2].holder[0]==0xc2);
        CHECK(menu.images==2 && menu.image[0]==0x11 && menu.image_sheet[0]==1 && menu.rect[0][0]==5);
        CHECK(menu.image[1]==0x12 && menu.image_sheet[1]==2);
        CHECK(gow3_prompt_owns(&menu.sheet[1],0xb1)); /* a widget still on the old art is found */
        gow3_prompt_refresh_menu(&menu,NULL);
        CHECK(menu.images==0 && !menu.sheet[1].glyphs && !menu.sheet[2].glyphs);
    }

    /* A click without a touch surface (Back, Tab, Backspace, the pad file) plays like a finger:
     * the touch comes first, the button CLICK_LEAD_US later, and the touch stays CLICK_TAIL_US
     * after the release. God of War III opens photo mode on the release of a left click with
     * the finger still down; a touch that appears and vanishes with the button is ignored. */
    inject(path,"cross l3 touchpad_left");
    PadData data=read_pad();
    CHECK((data.buttons & (BTN_CROSS|BTN_L3))==(BTN_CROSS|BTN_L3));
    CHECK(!(data.buttons & BTN_TOUCHPAD) && touch_at(&data,480));
    usleep(60000);
    data=read_pad();
    CHECK((data.buttons & BTN_TOUCHPAD) && touch_at(&data,480));
    usleep(60000);
    inject(path,"");
    data=read_pad();
    CHECK(data.buttons==0 && touch_at(&data,480)); /* released: the finger lingers */
    usleep(220000);
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0);

    /* A tap shorter than the lead still clicks, for CLICK_HOLD_US. */
    inject(path,"touchpad_right");
    data=read_pad();
    CHECK(!(data.buttons & BTN_TOUCHPAD) && touch_at(&data,1440));
    inject(path,"");
    data=read_pad();
    CHECK(!(data.buttons & BTN_TOUCHPAD) && touch_at(&data,1440));
    usleep(60000);
    data=read_pad();
    CHECK((data.buttons & BTN_TOUCHPAD) && touch_at(&data,1440));
    usleep(60000);
    data=read_pad();
    CHECK(!(data.buttons & BTN_TOUCHPAD) && touch_at(&data,1440));
    usleep(220000);
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0);

    /* L1 + the right click is a left click (photo mode on a pad without a touchpad). The side
     * is chosen when the click starts and kept until it ends. */
    inject(path,"l1 touchpad_right");
    data=read_pad();
    CHECK((data.buttons & BTN_L1) && touch_at(&data,480));
    inject(path,"touchpad_right");
    data=read_pad();
    CHECK(!(data.buttons & BTN_L1) && touch_at(&data,480));
    inject(path,"");
    data=read_pad(); /* the release is seen here: the tail starts */
    usleep(220000);
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0);

    /* The settings menu takes the input and ends a click; the source starts a new one after. */
    inject(path,"touchpad_right");
    usleep(60000);
    data=read_pad();
    CHECK(touch_at(&data,1440));
    capture=1;
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0);
    capture=0;
    data=read_pad();
    CHECK(!(data.buttons & BTN_TOUCHPAD) && touch_at(&data,1440));
    inject(path,"");
    data=read_pad(); /* the release is seen here: the tail starts */
    usleep(220000);
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0);

    SDL_VirtualJoystickTouchpadDesc touch={.nfingers=2};
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes=SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
    desc.button_mask=(1u<<SDL_GAMEPAD_BUTTON_COUNT)-1;
    desc.axis_mask=(1u<<SDL_GAMEPAD_AXIS_COUNT)-1;
    desc.name="gow3 test controller";
    desc.vendor_id=0x1d50;
    desc.product_id=0x6189;
    desc.ntouchpads=1;
    desc.touchpads=&touch;
    desc.Rumble=record_rumble;
    SDL_JoystickID id=SDL_AttachVirtualJoystick(&desc);
    CHECK(id!=0);
    SDL_Joystick *joystick=SDL_OpenJoystick(id);
    CHECK(joystick);
    /* A real touchpad: the fingers and the click go to the game as they are. */
    CHECK(SDL_SetJoystickVirtualTouchpad(joystick,0,0,true,0.75f,0.5f,1.0f));
    CHECK(SDL_SetJoystickVirtualTouchpad(joystick,0,1,true,0.25f,1.0f,1.0f));
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_TOUCHPAD,true));
    pump();
    data=read_pad();
    CHECK(gamepad && data.touch_count==2 && (data.buttons & BTN_TOUCHPAD));
    const uint8_t motors[]={255,128};
    CHECK(pad_vibration(1,motors)==0);
    CHECK(rumble_low==65535 && rumble_high==32896);
    vibration_percent=50;
    CHECK(pad_vibration(1,motors)==0);
    CHECK(rumble_low==32767 && rumble_high==16448);
    vibration_percent=0;
    CHECK(pad_vibration(1,motors)==0);
    CHECK(rumble_low==0 && rumble_high==0);
    vibration_percent=100;
    CHECK(data.touches[0].x==1439 && data.touches[0].y==471 && data.touches[0].id==0);
    CHECK(data.touches[1].x==480 && data.touches[1].y==942 && data.touches[1].id==1);
    capture=1;
    data=read_pad();
    CHECK(data.touch_count==0 && data.buttons==0);
    capture=0;
    /* The click without a finger is played as a left click. */
    CHECK(SDL_SetJoystickVirtualTouchpad(joystick,0,0,false,0,0,0));
    CHECK(SDL_SetJoystickVirtualTouchpad(joystick,0,1,false,0,0,0));
    pump();
    data=read_pad();
    CHECK(!(data.buttons & BTN_TOUCHPAD) && touch_at(&data,480));
    usleep(60000);
    data=read_pad();
    CHECK((data.buttons & BTN_TOUCHPAD) && touch_at(&data,480));
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_TOUCHPAD,false));
    pump();
    data=read_pad();
    usleep(220000);
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0);
    /* Back (Share, View) is the right click: the pause menu. With L1 it is the left click.
     * With the quick menu off it acts at once. */
    input.quick_menu=0;
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_BACK,true));
    pump();
    data=read_pad();
    CHECK(!(data.buttons & BTN_TOUCHPAD) && touch_at(&data,1440));
    usleep(60000);
    data=read_pad();
    CHECK((data.buttons & BTN_TOUCHPAD) && touch_at(&data,1440));
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_BACK,false));
    pump();
    data=read_pad();
    usleep(220000);
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,true));
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_BACK,true));
    pump();
    data=read_pad();
    CHECK((data.buttons & BTN_L1) && !(data.buttons & BTN_TOUCHPAD) && touch_at(&data,480));
    usleep(60000);
    data=read_pad();
    CHECK((data.buttons & (BTN_L1|BTN_TOUCHPAD))==(BTN_L1|BTN_TOUCHPAD) && touch_at(&data,480));
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,false));
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_BACK,false));
    pump();
    data=read_pad();
    usleep(220000);
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0);
    /* With the quick menu on (the default), a short press of Back clicks when released... */
    input.quick_menu=1;
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_BACK,true));
    pump();
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0 && !quick_menu_opened);
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_BACK,false));
    pump();
    data=read_pad();
    CHECK(touch_at(&data,1440));
    usleep(60000);
    data=read_pad();
    CHECK((data.buttons & BTN_TOUCHPAD) && touch_at(&data,1440));
    usleep(100000);
    data=read_pad();
    usleep(220000);
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0);
    /* ...and holding it opens the menu, with nothing for the game. */
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_BACK,true));
    pump();
    data=read_pad();
    usleep(1100000);
    data=read_pad();
    CHECK(quick_menu_opened==1 && data.buttons==0 && data.touch_count==0);
    CHECK(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_BACK,false));
    pump();
    data=read_pad();
    CHECK(data.buttons==0 && data.touch_count==0);
    /* GOW3_FLY_ROUTE: the free camera switches itself on (the F9 toggle), follows the segments, and off;
     * GOW3_FLY_RECORD writes what flew it in the same format. */
    {
        char route[1100], record[1100];
        snprintf(route,sizeof(route),"%s.route",path);
        snprintf(record,sizeof(record),"%s.record",path);
        FILE *f=fopen(route,"w");
        CHECK(f);
        fputs("# a comment\n0.4 0 0 1 0.5 0 9\nnot a segment\n0.4 1 0 0 0 -0.25\n",f);
        fclose(f);
        setenv("GOW3_FLY_ROUTE",route,1);
        setenv("GOW3_FLY_DELAY","0",1);
        setenv("GOW3_FLY_RECORD",record,1);
        float move[3], look[4], speed;
        unsigned keys;
        CHECK(runtime_pad_free_camera_input(move,look,&speed,&keys)==0 && (keys&1));
        runtime_pad_free_camera(1); /* what the camera hook does with that toggle */
        CHECK(runtime_pad_free_camera_input(move,look,&speed,&keys)==1 && !keys);
        CHECK(move[2]==1 && move[0]==0 && look[2]==0.5f && speed==9);
        int saw_second=0, finished=0;
        for (int i=0;i<60 && !finished;++i) {
            usleep(20000);
            const int active=runtime_pad_free_camera_input(move,look,&speed,&keys);
            if (active && move[0]==1) { CHECK(move[2]==0 && look[3]==-0.25f && speed==6); saw_second=1; }
            if (!active && (keys&1)) { finished=1; runtime_pad_free_camera(0); }
        }
        CHECK(saw_second && finished);
        CHECK(runtime_pad_free_camera_input(move,look,&speed,&keys)==0 && !keys); /* closes the recording */
        f=fopen(record,"r");
        CHECK(f);
        float seconds, total=0, forward_time=0, right_time=0;
        float m[3], yaw, pitch, sp;
        while (fscanf(f,"%f %f %f %f %f %f %f",&seconds,&m[0],&m[1],&m[2],&yaw,&pitch,&sp)==7) {
            total+=seconds; forward_time+=seconds*m[2]; right_time+=seconds*m[0];
        }
        fclose(f);
        CHECK(total>0.5f && total<1.0f);
        CHECK(forward_time>0.25f && forward_time<0.5f && right_time>0.25f && right_time<0.5f);
        unlink(route);
        unlink(record);
    }
    SDL_CloseJoystick(joystick);
    if (gamepad) SDL_CloseGamepad(gamepad);
    gamepad=NULL;
    CHECK(SDL_DetachVirtualJoystick(id));
    SDL_Quit();
    unlink(path);
    puts("PASS: pad ABI, staged left/right clicks, L1 chord, SDL touch coordinates, overlay capture");
}
