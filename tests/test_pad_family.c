/* SPDX-License-Identifier: GPL-2.0-or-later
 * Button prompts per pad (src/pad_family.h, runtime_pad.c, src/prompt_art.h): which family a pad
 * is, which set Automatic and the setting pick, the Nintendo/DualSense labels, the new icons, and
 * that the keyboard and Xbox art did not change. Virtual SDL pads with real ids stand in for the
 * pads this PC does not have. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include "../src/runtime_pad.c"
#include "../src/prompt_art.h"
#include "../src/prompt_hook.h"
#ifdef _WIN32
#define setenv(name, value, overwrite) _putenv_s(name, value)
#endif

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
/* The overlay and the rest of the runtime: nothing to do here. */
int gow3gpu_overlay_captures_input(void) { return 0; }
int gow3gpu_vibration_percent(void) { return 100; }
void gow3gpu_mouse_configure(int look) { (void)look; }
void gow3gpu_input_settings(Gow3InputSettings *out) { (void)out; }
int gow3gpu_mouse_sample(float *dx, float *dy, uint32_t *buttons, int *wheel) {
    (void)dx; (void)dy; (void)buttons; (void)wheel;
    return 0;
}
int gow3gpu_adaptive_triggers(void) { return 0; }
/* claude/14-dualsense moves the DualSense effects to src/runtime_pad_ds5.c, which runtime_pad.c then
 * calls: weak stand-ins keep this test linking with or without it (the real ones win when linked). */
__attribute__((weak)) void runtime_ds5_update(void *gamepad, int level, uint64_t now_us) {
    (void)gamepad; (void)level; (void)now_us;
}
__attribute__((weak)) void runtime_ds5_note_r2(int held) { (void)held; }
__attribute__((weak)) void runtime_ds5_game_light(uint32_t rgb) { (void)rgb; }
void gow3gpu_quick_menu_open(void) {}
void gow3gpu_button_maps(char *keys, uint64_t keys_size, char *pad, uint64_t pad_size) {
    (void)keys_size; (void)pad_size;
    keys[0]=0; pad[0]=0;
}
uintptr_t runtime_lookup(const RuntimeExport *table, size_t count, const char *name) {
    (void)table; (void)count; (void)name;
    return 0;
}

static unsigned fnv(const uint32_t *p, size_t n) {
    unsigned h=2166136261u;
    for (size_t i=0;i<n;++i) { h^=p[i]; h*=16777619u; }
    return h;
}
/* gow3_prompt_art of the keyboard and Xbox icons before the Nintendo/DualSense icons were added
 * (rect, label, drawn, FNV-1a of a 256x128 page; K = key cap of kind 1, M2/M3 = mouse). */
static const struct { unsigned rect; const char *label; int ok; unsigned hash; } baseline[]={
    {0,"A",1,0x620c3acbu},
    {0,"B",1,0x9e19603au},
    {0,"X",1,0x3af8e381u},
    {0,"Y",1,0xb7505e15u},
    {0,"LB",1,0x7e0510f2u},
    {0,"RB",1,0x65e85642u},
    {0,"LT",1,0xd201f5e1u},
    {0,"RT",1,0xf455248bu},
    {0,"LS",1,0x6d0f4ebdu},
    {0,"RS",1,0x75bb12c5u},
    {0,"MENU",1,0x5a29dbc1u},
    {0,"VIEW",1,0xf0f1f7d7u},
    {0,"UP",1,0x37b369adu},
    {0,"DOWN",1,0xdf2ee615u},
    {0,"LEFT",1,0x876b0eb1u},
    {0,"RIGHT",1,0x89348501u},
    {1,"A",1,0xbcb5bb27u},
    {1,"B",1,0x7ddd7de3u},
    {1,"X",1,0x359a86edu},
    {1,"Y",1,0x606383bbu},
    {1,"LB",1,0xafb0bfbbu},
    {1,"RB",1,0x56608d57u},
    {1,"LT",1,0xe7977c44u},
    {1,"RT",1,0x05ceccc5u},
    {1,"LS",1,0xf56ab651u},
    {1,"RS",1,0x158c8b9cu},
    {1,"MENU",1,0x727da235u},
    {1,"VIEW",1,0x962e2b10u},
    {1,"UP",1,0x4d3180e3u},
    {1,"DOWN",1,0x2419f6a3u},
    {1,"LEFT",1,0xa6d217e1u},
    {1,"RIGHT",1,0x1d877f49u},
    {2,"A",1,0x61b77dfdu},
    {2,"B",1,0x5cc8b7cdu},
    {2,"X",1,0x4805cc69u},
    {2,"Y",1,0x391cab65u},
    {2,"LB",1,0xdb425123u},
    {2,"RB",1,0x9291ae15u},
    {2,"LT",1,0x7a6d05f1u},
    {2,"RT",1,0x69a79b00u},
    {2,"LS",1,0x7eb3215cu},
    {2,"RS",1,0x098ed93fu},
    {2,"MENU",1,0x82e9a94du},
    {2,"VIEW",1,0x18577a2du},
    {2,"UP",1,0x9de72e5bu},
    {2,"DOWN",1,0x8aca496bu},
    {2,"LEFT",1,0x41811a8du},
    {2,"RIGHT",1,0xd7e3381du},
    {0,"KSPACE",1,0xc458e62du},
    {0,"KW",1,0xfaeb4511u},
    {0,"KKP8",1,0x7575bca1u},
    {0,"KSHIFT",1,0xdccb4e41u},
    {1,"KSPACE",1,0x68357525u},
    {1,"KW",1,0xb15fa3b1u},
    {1,"KKP8",1,0x45f2a7c1u},
    {1,"KSHIFT",1,0xa5c9e7c9u},
    {0,"M2",1,0xbca08c4eu},
    {0,"M3",1,0x3f4686c8u},
};
static const int32_t rects[3][4]={{0,0,64,64},{70,0,166,48},{0,70,40,110}};

/* A virtual pad with these ids, opened as a gamepad: its family through SDL as the game sees it. */
static int family_of(uint16_t vendor, uint16_t product, const char *name) {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes=SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
    desc.button_mask=(1u<<SDL_GAMEPAD_BUTTON_COUNT)-1;
    desc.axis_mask=(1u<<SDL_GAMEPAD_AXIS_COUNT)-1;
    desc.name=name;
    desc.vendor_id=vendor;
    desc.product_id=product;
    const SDL_JoystickID id=SDL_AttachVirtualJoystick(&desc);
    CHECK(id!=0);
    SDL_Gamepad *g=SDL_OpenGamepad(id);
    CHECK(g);
    const int family=prompt_family(g);
    SDL_CloseGamepad(g);
    SDL_DetachVirtualJoystick(id);
    return family;
}

/* A fake ImageMap in a small address space (src/prompt_hook.h gow3_prompt_prepare_menu). */
enum { FAKE_BASE=0x10000, FAKE_SIZE=0x8000, FAKE_MAP=FAKE_BASE, FAKE_LIST=FAKE_BASE+0x100, FAKE_RESOURCE=FAKE_BASE+0x400,
       FAKE_RENDER=FAKE_BASE+0x500, FAKE_STRINGS=FAKE_BASE+0x1000, FAKE_ITEMS=FAKE_BASE+0x4000 };
static unsigned char fake[FAKE_SIZE];
static int fake_read(uintptr_t address, void *out, size_t size) {
    if (address<FAKE_BASE || address+size>FAKE_BASE+FAKE_SIZE) return 0;
    memcpy(out,fake+(address-FAKE_BASE),size);
    return 1;
}
static void fake_put(uintptr_t address, const void *data, size_t size) { memcpy(fake+(address-FAKE_BASE),data,size); }
static unsigned fake_textures;
static uint64_t fake_create(const uint32_t *pixels, unsigned width, unsigned height) {
    (void)pixels; (void)width; (void)height;
    return 0xabc000+(++fake_textures);
}
static void fake_map(const char *const *ids, const int32_t (*image_rects)[4], int count) {
    memset(fake,0,sizeof(fake));
    const uint64_t list=FAKE_LIST, resource=FAKE_RESOURCE, render=FAKE_RENDER;
    const uint32_t dims[2]={256,256};
    fake_put(FAKE_MAP+0x18,&count,4);
    fake_put(FAKE_MAP+0x20,&list,8);
    fake_put(FAKE_RESOURCE+0x18,&render,8);
    fake_put(FAKE_RENDER+0x18,dims,8);
    for (int i=0;i<count;++i) {
        const uint64_t string=FAKE_STRINGS+(uint64_t)i*0x50, item=FAKE_ITEMS+(uint64_t)i*0x40;
        const int32_t length=(int32_t)strlen(ids[i]);
        fake_put(string+8,&length,4);
        fake_put(string+0x10,ids[i],(size_t)length);
        fake_put(item+0x18,&resource,8);
        fake_put(item+0x20,image_rects[i],16);
        const uint64_t entry[2]={string,item};
        fake_put(list+(uint64_t)i*16,entry,16);
    }
}

int main(void) {
    /* The table, without SDL objects. */
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_PS4,0x054c,0x09cc,SDL_GAMEPAD_BUTTON_LABEL_CROSS)==OWL_PAD_PS4);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_PS3,0x054c,0x0268,SDL_GAMEPAD_BUTTON_LABEL_CROSS)==OWL_PAD_PS4);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_PS5,0x054c,0x0ce6,SDL_GAMEPAD_BUTTON_LABEL_CROSS)==OWL_PAD_PS5);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_PS5,0x054c,0x0df2,SDL_GAMEPAD_BUTTON_LABEL_CROSS)==OWL_PAD_PS5);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_XBOXONE,0x045e,0x0b12,SDL_GAMEPAD_BUTTON_LABEL_A)==OWL_PAD_XBOX);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_XBOX360,0x045e,0x028e,SDL_GAMEPAD_BUTTON_LABEL_A)==OWL_PAD_XBOX);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO,0x057e,0x2009,SDL_GAMEPAD_BUTTON_LABEL_B)==OWL_PAD_NINTENDO);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR,0x057e,0x2008,SDL_GAMEPAD_BUTTON_LABEL_B)==OWL_PAD_NINTENDO);
    /* Switch 2 Pro without a driver for it: unknown type, Nintendo's ids. */
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_UNKNOWN,0x057e,0x2069,SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN)==OWL_PAD_NINTENDO);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_STANDARD,0x057e,0x2069,SDL_GAMEPAD_BUTTON_LABEL_A)==OWL_PAD_NINTENDO);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_GAMECUBE,0x057e,0x0337,SDL_GAMEPAD_BUTTON_LABEL_A)==OWL_PAD_GENERIC);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_STEAM,0x28de,0x1302,SDL_GAMEPAD_BUTTON_LABEL_A)==OWL_PAD_STEAM);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_STANDARD,0x28de,0x1205,SDL_GAMEPAD_BUTTON_LABEL_A)==OWL_PAD_STEAM);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_STANDARD,0x28de,0x11ff,SDL_GAMEPAD_BUTTON_LABEL_A)==OWL_PAD_XBOX);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_STANDARD,0x2dc8,0x3106,SDL_GAMEPAD_BUTTON_LABEL_B)==OWL_PAD_NINTENDO);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_STANDARD,0x1d50,0x6189,SDL_GAMEPAD_BUTTON_LABEL_A)==OWL_PAD_GENERIC);
    CHECK(owl_pad_family(SDL_GAMEPAD_TYPE_UNKNOWN,0x054c,0x05c4,SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN)==OWL_PAD_PS4);
    CHECK(owl_pad_family_prompts(OWL_PAD_PS4)==-1 && owl_pad_family_prompts(OWL_PAD_PS5)==GOW3_PROMPT_SET_DUALSENSE);
    CHECK(owl_pad_family_prompts(OWL_PAD_NINTENDO)==GOW3_PROMPT_SET_NINTENDO);
    CHECK(owl_pad_family_prompts(OWL_PAD_XBOX)==GOW3_PROMPT_SET_XBOX && owl_pad_family_prompts(OWL_PAD_STEAM)==GOW3_PROMPT_SET_XBOX);
    CHECK(owl_pad_family_prompts(OWL_PAD_GENERIC)==GOW3_PROMPT_SET_XBOX);
    CHECK(owl_pad_family_named("nintendo")==OWL_PAD_NINTENDO && owl_pad_family_named("steam")==OWL_PAD_STEAM);
    CHECK(owl_pad_family_named("dualsense")==OWL_PAD_PS5 && owl_pad_family_named("x")==-1 && owl_pad_family_named(NULL)==-1);

    /* The setting: 0 automatic, then keyboard, PS4, Xbox (as before), DualSense, Nintendo. */
    static const int sets[6]={-2,GOW3_PROMPT_SET_KEYBOARD,-1,GOW3_PROMPT_SET_XBOX,GOW3_PROMPT_SET_DUALSENSE,GOW3_PROMPT_SET_NINTENDO};
    for (int style=0;style<6;++style) {
        CHECK(owl_prompt_style_set(style)==sets[style]);
        input.prompt_style=style;
        if (style) CHECK(runtime_pad_prompt_set()==sets[style]);
    }
    input.prompt_style=0;
    prompt_device=2;
    gamepad=(SDL_Gamepad *)1; /* the device used last is a pad; the pointer is not read */
    for (int family=0;family<OWL_PAD_FAMILIES;++family) {
        prompt_pad_set=owl_pad_family_prompts(family);
        CHECK(runtime_pad_prompt_set()==owl_pad_family_prompts(family));
    }
    prompt_device=1;
    CHECK(runtime_pad_prompt_set()==GOW3_PROMPT_SET_KEYBOARD);
    gamepad=NULL;
    prompt_device=0;

    /* The labels on the default pad map (EIconType 0 Triangle, 1 Circle, 2 Cross, 3 Square, 4 L2,
     * 5 R2, 6 L1, 7 R1, 8 Options, 9 the touchpad, 10/11 the stick presses). */
    static const char *const xbox[16]={"Y","B","A","X","LT","RT","LB","RB","MENU","VIEW","LS","RS","UP","RIGHT","DOWN","LEFT"};
    static const char *const nintendo[16]={"X","A","B","Y","ZL","ZR","L","R","PLUS","MINUS","LS","RS","UP","RIGHT","DOWN","LEFT"};
    for (unsigned icon=0;icon<16;++icon) {
        char label[16];
        CHECK(runtime_pad_prompt_xbox_binding(icon,label,sizeof(label))==4 && !strcmp(label,xbox[icon]));
        CHECK(runtime_pad_prompt_nintendo_binding(icon,label,sizeof(label))==4 && !strcmp(label,nintendo[icon]));
        const int kind=runtime_pad_prompt_dualsense_binding(icon,label,sizeof(label));
        if (icon==8) CHECK(kind==4 && !strcmp(label,"OPT5"));
        else if (icon==9) CHECK(kind==4 && !strcmp(label,"TOUCH5"));
        else CHECK(kind==0);
    }
    { char tiny[4]; CHECK(runtime_pad_prompt_dualsense_binding(8,tiny,sizeof(tiny))==0); }

    /* Past the 16 buttons (OWL_ICON_*): the d-pad pairs, the sticks moved and the touchpad image. */
    static const struct { unsigned icon; const char *pad, *nintendo, *dualsense, *keys; int key_kind; } more[]={
        {OWL_ICON_UPDOWN,"UD","UD",NULL,"\x01|\x02",6}, {OWL_ICON_LEFTRIGHT,"LR","LR",NULL,"\x03|\x04",6},
        {OWL_ICON_DPAD,"UDLR","UDLR",NULL,"\x01|\x03|\x02|\x04",6}, {OWL_ICON_LSTICK,"LSTICK","LSTICK",NULL,"W|A|S|D",6},
        {OWL_ICON_RSTICK,"RSTICK","RSTICK",NULL,"",5}, {OWL_ICON_TOUCHPAD,"VIEW","MINUS","TOUCH5","TAB",1},
        {OWL_ICON_AXIS,"LSTICKX","LSTICKX",NULL,"A|D",6}, {OWL_ICON_AXIS+1,"LSTICKY","LSTICKY",NULL,"W|S",6},
        {OWL_ICON_AXIS+2,"RSTICKX","RSTICKX",NULL,"",5}, {OWL_ICON_AXIS+3,"RSTICKY","RSTICKY",NULL,"",5},
        {22,NULL,NULL,NULL,NULL,0}, {OWL_ICON_AXIS+OWL_ICON_AXES,NULL,NULL,NULL,NULL,0}, {OWL_ICONS,NULL,NULL,NULL,NULL,0}};
    for (size_t i=0;i<sizeof(more)/sizeof(*more);++i) {
        char label[24];
        const unsigned icon=more[i].icon;
        int kind=runtime_pad_prompt_xbox_binding(icon,label,sizeof(label));
        CHECK(more[i].pad ? kind==4 && !strcmp(label,more[i].pad) : kind==0);
        kind=runtime_pad_prompt_nintendo_binding(icon,label,sizeof(label));
        CHECK(more[i].nintendo ? kind==4 && !strcmp(label,more[i].nintendo) : kind==0);
        kind=runtime_pad_prompt_dualsense_binding(icon,label,sizeof(label));
        CHECK(more[i].dualsense ? kind==4 && !strcmp(label,more[i].dualsense) : kind==0);
        kind=runtime_pad_prompt_binding(icon,label,sizeof(label));
        if (kind!=more[i].key_kind || (more[i].keys && kind!=5 && strcmp(label,more[i].keys)))
            fprintf(stderr,"keys for icon %u: kind %d label %s\n",icon,kind,label);
        CHECK(kind==more[i].key_kind && (!more[i].keys || kind==5 || !strcmp(label,more[i].keys)));
    }
    /* The d-pad on the arrow keys: each drawn as its arrow. */
    {
        static const char arrows[4]={1,4,2,3}; /* icons 12 up, 13 right, 14 down, 15 left */
        for (unsigned k=0;k<4;++k) {
            char label[24];
            CHECK(runtime_pad_prompt_binding(12+k,label,sizeof(label))==1 && label[0]==arrows[k] && !label[1]);
        }
    }
    /* A key group needs room for its label; a d-pad pair needs the d-pad on the d-pad. */
    { char small[9]; CHECK(runtime_pad_prompt_binding(OWL_ICON_DPAD,small,9)==6 && runtime_pad_prompt_binding(OWL_ICON_DPAD,small,8)==0); }
    {
        const ButtonMap saved=pad_map;
        for (size_t i=0;i<pad_map.count;++i) if (pad_map.entries[i].ps==BTN_UP) pad_map.entries[i].ps=BTN_TRIANGLE;
        char label[24];
        CHECK(runtime_pad_prompt_xbox_binding(OWL_ICON_UPDOWN,label,sizeof(label))==0);
        CHECK(runtime_pad_prompt_xbox_binding(OWL_ICON_LEFTRIGHT,label,sizeof(label))==4 && !strcmp(label,"LR"));
        pad_map=saved;
    }

    /* The keyboard and Xbox art is what it was (built with clang -O2, like the game). */
    uint32_t *px=calloc(256*128,4);
    CHECK(px);
#if defined(__clang__)
    for (size_t i=0;i<sizeof(baseline)/sizeof(*baseline);++i) {
        memset(px,0,256*128*4);
        const char *label=baseline[i].label;
        int ok;
        if (label[0]=='K') ok=gow3_prompt_art(px,256,128,rects[baseline[i].rect],1,label+1);
        else if (label[0]=='M' && label[1]>='2' && label[1]<='3') ok=gow3_prompt_art(px,256,128,rects[0],label[1]-'0',"");
        else ok=gow3_prompt_art(px,256,128,rects[baseline[i].rect],4,label);
        if (ok!=baseline[i].ok || fnv(px,256*128)!=baseline[i].hash)
            fprintf(stderr,"art changed: rect %u %s\n",baseline[i].rect,label);
        CHECK(ok==baseline[i].ok && fnv(px,256*128)==baseline[i].hash);
    }
#endif
    /* The new icons draw something, each different, in every rectangle shape. */
    static const char *const added[]={"L","R","ZL","ZR","PLUS","MINUS","OPT5","TOUCH5"};
    unsigned hashes[3][8];
    for (unsigned r=0;r<3;++r) for (unsigned i=0;i<8;++i) {
        memset(px,0,256*128*4);
        CHECK(gow3_prompt_art(px,256,128,rects[r],4,added[i])==1);
        size_t lit=0;
        for (size_t k=0;k<256*128;++k) lit+=px[k]>>24 ? 1 : 0;
        CHECK(lit>50);
        hashes[r][i]=fnv(px,256*128);
        for (unsigned j=0;j<i;++j) CHECK(hashes[r][j]!=hashes[r][i]);
    }
    /* The art of the icons past the buttons: something drawn, each different, in every rectangle. */
    static const struct { int kind; const char *label; } extra[]={
        {4,"UD"}, {4,"LR"}, {4,"UDLR"}, {4,"LSTICK"}, {4,"RSTICK"}, {4,"LSTICKX"}, {4,"LSTICKY"}, {4,"RSTICKX"},
        {4,"RSTICKY"}, {4,"SWIPEU"}, {4,"SWIPED"}, {4,"SWIPEL"}, {4,"SWIPER"}, {6,"W|A|S|D"}, {6,"A|D"},
        {6,"\x01|\x03|\x02|\x04"}, {6,"PGUP|PGDN"}, {5,""}};
    enum { EXTRA=sizeof(extra)/sizeof(*extra) };
    unsigned extra_hashes[3][EXTRA];
    for (unsigned r=0;r<3;++r) for (unsigned i=0;i<EXTRA;++i) {
        memset(px,0,256*128*4);
        CHECK(gow3_prompt_art(px,256,128,rects[r],extra[i].kind,extra[i].label)==1);
        size_t lit=0;
        for (size_t k=0;k<256*128;++k) lit+=px[k]>>24 ? 1 : 0;
        if (lit<=50) fprintf(stderr,"little art: rect %u %s\n",r,extra[i].label);
        CHECK(lit>50);
        /* Nothing outside the rectangle. */
        for (int y=0;y<128;++y) for (int x=0;x<256;++x)
            if (x<rects[r][0] || x>=rects[r][2] || y<rects[r][1] || y>=rects[r][3]) CHECK(!(px[y*256+x]>>24));
        extra_hashes[r][i]=fnv(px,256*128);
        for (unsigned j=0;j<i;++j) CHECK(extra_hashes[r][j]!=extra_hashes[r][i]);
    }
    /* Labels the art refuses: unknown ways, a group of 3 or of 5-character keys, kind 7. */
    static const struct { int kind; const char *label; } refused[]={
        {4,"LSTICKZ"}, {4,"SWIPEX"}, {6,"A|B|C"}, {6,"SHIFT|A"}, {6,"A||B"}, {6,""}, {7,"A"}};
    for (size_t i=0;i<sizeof(refused)/sizeof(*refused);++i)
        CHECK(gow3_prompt_art(px,256,128,rects[0],refused[i].kind,refused[i].label)==0);
    /* The menus' small touchpad image (21x18): pad buttons and short keys draw, a 4-letter key does
     * not fit, nothing below 16 pixels. */
    {
        const int32_t small[4]={10,10,31,28}, tiny[4]={10,10,25,40};
        CHECK(gow3_prompt_art(px,256,128,small,4,"VIEW")==1 && gow3_prompt_art(px,256,128,small,4,"TOUCH5")==1);
        CHECK(gow3_prompt_art(px,256,128,small,1,"TAB")==1 && gow3_prompt_art(px,256,128,small,1,"BKSP")==0);
        CHECK(gow3_prompt_art(px,256,128,tiny,4,"A")==0);
    }
    free(px);
    CHECK(gow3_prompt_font_row('Z',0)==31);
    CHECK(gow3_prompt_font_row(1,0)==4 && gow3_prompt_font_row(4,3)==31);
    /* The menus' images (ImageMap ids) for the icons past the buttons. */
    CHECK(gow3_prompt_legend_icon("updown")==OWL_ICON_UPDOWN && gow3_prompt_legend_icon("leftright")==OWL_ICON_LEFTRIGHT);
    CHECK(gow3_prompt_legend_icon("leftrightupdown")==OWL_ICON_DPAD && gow3_prompt_legend_icon("LAnalog")==OWL_ICON_LSTICK);
    CHECK(gow3_prompt_legend_icon("RAnalog")==OWL_ICON_RSTICK && gow3_prompt_legend_icon("capacitor")==OWL_ICON_TOUCHPAD);
    CHECK(gow3_prompt_legend_icon("up")==12 && gow3_prompt_legend_icon("familylogo")==-1 && gow3_prompt_legend_icon("cursor")==-1);
    /* A menu's ImageMap: the buttons and the touchpad get art; an image past the buttons that shares
     * its rect with other images (Killzone's updown, LAnalog... with the cursor and logos) keeps it. */
    {
        static const char *const ids[]={"cross","updown","cursor","LAnalog","capacitor","leftright","familylogo"};
        static const int32_t image_rects[][4]={{123,98,175,140},{123,186,155,228},{123,186,155,228},{123,186,155,228},
                                               {228,0,249,18},{200,200,230,230},{0,230,20,250}};
        fake_map(ids,image_rects,7);
        static Gow3PromptMenu menu;
        CHECK(gow3_prompt_prepare_menu(&menu,FAKE_MAP,fake_read,runtime_pad_prompt_xbox_binding,fake_create)==1);
        if (menu.images!=3) fprintf(stderr,"menu images %u: %s / others %s\n",menu.images,menu.buttons,menu.others);
        CHECK(menu.images==3 && menu.sheets==1 && menu.sheet[0].glyphs==3);
        CHECK(strstr(menu.buttons,"cross@123,98") && strstr(menu.buttons,"capacitor@228,0") &&
              strstr(menu.buttons,"leftright@200,200") && !strstr(menu.buttons,"updown") && !strstr(menu.buttons,"LAnalog"));
        CHECK(strstr(menu.others,"cursor") && strstr(menu.others,"familylogo"));
        const int32_t shared[4]={123,186,155,228}, pad[4]={228,0,249,18};
        CHECK(!gow3_prompt_menu_image(&menu,FAKE_RENDER,shared) && gow3_prompt_menu_image(&menu,FAKE_RENDER,pad));
        /* The DualSense set: its touchpad only (the face buttons stay the game's). */
        CHECK(gow3_prompt_prepare_menu(&menu,FAKE_MAP,fake_read,runtime_pad_prompt_dualsense_binding,fake_create)==1);
        CHECK(menu.images==1 && strstr(menu.buttons,"capacitor@228,0"));
    }

    /* SDL's view of real pads' ids (virtual pads; GOW3_PROMPT_PAD unset). */
    setenv("SDL_VIDEODRIVER","dummy",1);
    CHECK(SDL_Init(SDL_INIT_GAMEPAD));
    static const struct { uint16_t vendor, product; const char *name; int family; } pads[]={
        {0x054c,0x05c4,"Wireless Controller",OWL_PAD_PS4}, {0x054c,0x0ce6,"DualSense Wireless Controller",OWL_PAD_PS5},
        {0x045e,0x0b12,"Xbox Series X Controller",OWL_PAD_XBOX}, {0x057e,0x2009,"Pro Controller",OWL_PAD_NINTENDO},
        {0x057e,0x2069,"Switch 2 Pro Controller",OWL_PAD_NINTENDO}, {0x28de,0x1302,"Steam Controller",OWL_PAD_STEAM},
        {0x28de,0x1205,"Steam Deck",OWL_PAD_STEAM}, {0x1d50,0x6189,"gow3 test controller",OWL_PAD_GENERIC}};
    for (size_t i=0;i<sizeof(pads)/sizeof(*pads);++i) {
        const int family=family_of(pads[i].vendor,pads[i].product,pads[i].name);
        if (family!=pads[i].family) fprintf(stderr,"%04x:%04x: %s\n",pads[i].vendor,pads[i].product,owl_pad_family_names[family]);
        CHECK(family==pads[i].family);
    }
    SDL_Quit();
    printf("pad family tests passed\n");
    return 0;
}
