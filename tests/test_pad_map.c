/* GOW3_PAD_MAP / GOW3_KEY_MAP parsing (src/runtime_pad.c). */
#define _GNU_SOURCE
#include "../src/runtime_pad.c"
#include <stdio.h>
#include <stdlib.h>
/* No assert() here: on Windows a failed one can raise a modal dialog. */
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)

int gow3gpu_overlay_captures_input(void) { return 0; }
int gow3gpu_vibration_percent(void) { return 100; }
void gow3gpu_mouse_configure(int look) { (void)look; }
void gow3gpu_input_settings(Gow3InputSettings *out) { memset(out,0,sizeof(*out)); }
int gow3gpu_mouse_sample(float *dx, float *dy, uint32_t *buttons, int *wheel) {
    (void)dx; (void)dy; (void)buttons; (void)wheel;
    return 0;
}
int gow3gpu_adaptive_triggers(void) { return 0; }
void gow3gpu_quick_menu_open(void) {}
void gow3gpu_button_maps(char *keys, uint64_t keys_size, char *pad, uint64_t pad_size) {
    (void)keys_size; (void)pad_size;
    keys[0]=pad[0]=0;
}
uintptr_t runtime_lookup(const RuntimeExport *table, size_t count, const char *name) {
    (void)table; (void)count; (void)name;
    return 0;
}

/* PS4 buttons a host source presses in `map`. */
static uint32_t pressed_by(const ButtonMap *map, int source) {
    uint32_t ps=0;
    for (size_t i=0;i<map->count;++i) if (map->entries[i].source==source) ps|=map->entries[i].ps;
    return ps;
}

int main(void) {
    ButtonMap keys=key_map;
    CHECK(apply_button_map(&keys,NULL,true)==0 && apply_button_map(&keys,"",true)==0);
    CHECK(keys.count==key_map.count);

    /* Swap: Q presses Cross, Space presses Triangle; Space no longer presses Cross. */
    CHECK(apply_button_map(&keys," cross = Q , triangle=Space",true)==2);
    CHECK(pressed_by(&keys,SDL_SCANCODE_Q)==BTN_CROSS);
    CHECK(pressed_by(&keys,SDL_SCANCODE_SPACE)==BTN_TRIANGLE);
    CHECK(pressed_by(&keys,SDL_SCANCODE_R)==BTN_SQUARE);

    /* Names with spaces, any case; the last entry for a button wins. */
    ButtonMap again=key_map;
    CHECK(apply_button_map(&again,"CIRCLE=left shift,circle=Left Ctrl",true)==2);
    CHECK(pressed_by(&again,SDL_SCANCODE_LCTRL)==BTN_CIRCLE);
    CHECK(pressed_by(&again,SDL_SCANCODE_C)==0);

    /* Bad entries are skipped and leave the defaults alone. */
    ButtonMap bad=key_map;
    CHECK(apply_button_map(&bad,"bogus=Q,cross=NotAKey,circle,=Q,,",true)==0);
    CHECK(bad.count==key_map.count && pressed_by(&bad,SDL_SCANCODE_SPACE)==BTN_CROSS);

    /* "button=" leaves it unbound (its key went to another button). */
    ButtonMap unbound=key_map;
    CHECK(apply_button_map(&unbound,"square=",true)==1 && pressed_by(&unbound,SDL_SCANCODE_R)==0);

    /* Gamepad: Xbox layout swap; 'touchpad' is the left click, Back stays the right click and
     * the real touchpad click keeps its fingers. */
    ButtonMap pad=pad_map;
    CHECK(apply_button_map(&pad,"cross=b,circle=a,touchpad=misc1",false)==3);
    CHECK(pressed_by(&pad,SDL_GAMEPAD_BUTTON_EAST)==BTN_CROSS);
    CHECK(pressed_by(&pad,SDL_GAMEPAD_BUTTON_SOUTH)==BTN_CIRCLE);
    CHECK(pressed_by(&pad,SDL_GAMEPAD_BUTTON_MISC1)==CLICK_LEFT);
    CHECK(pressed_by(&pad,SDL_GAMEPAD_BUTTON_BACK)==CLICK_RIGHT);
    CHECK(pressed_by(&pad,SDL_GAMEPAD_BUTTON_TOUCHPAD)==BTN_TOUCHPAD);
    CHECK(apply_button_map(&pad,"touchpad_right=guide,touchpad_left=paddle1",false)==2);
    CHECK(pressed_by(&pad,SDL_GAMEPAD_BUTTON_BACK)==0 && pressed_by(&pad,SDL_GAMEPAD_BUTTON_GUIDE)==CLICK_RIGHT);
    CHECK(pressed_by(&pad,SDL_GAMEPAD_BUTTON_MISC1)==0 && pressed_by(&pad,SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1)==CLICK_LEFT);
    CHECK(apply_button_map(&pad,"cross=Space",false)==0); /* a key name is no gamepad button */
    /* Keyboard: each side has a key of its own. */
    CHECK(pressed_by(&key_map,SDL_SCANCODE_TAB)==CLICK_LEFT && pressed_by(&key_map,SDL_SCANCODE_BACKSPACE)==CLICK_RIGHT);
    ButtonMap sides=key_map;
    CHECK(apply_button_map(&sides,"touchpad_right=Delete",true)==1);
    CHECK(pressed_by(&sides,SDL_SCANCODE_BACKSPACE)==0 && pressed_by(&sides,SDL_SCANCODE_DELETE)==CLICK_RIGHT);
    /* The launcher's and the in-game menu's names: positional buttons, paddles, the comma key. */
    ButtonMap named=pad_map;
    CHECK(apply_button_map(&named,"cross=east,circle=south,square=north,triangle=west,l1=right_paddle1,r1=left_paddle2",false)==6);
    CHECK(pressed_by(&named,SDL_GAMEPAD_BUTTON_EAST)==BTN_CROSS && pressed_by(&named,SDL_GAMEPAD_BUTTON_SOUTH)==BTN_CIRCLE);
    CHECK(pressed_by(&named,SDL_GAMEPAD_BUTTON_NORTH)==BTN_SQUARE && pressed_by(&named,SDL_GAMEPAD_BUTTON_WEST)==BTN_TRIANGLE);
    CHECK(pressed_by(&named,SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1)==BTN_L1 && pressed_by(&named,SDL_GAMEPAD_BUTTON_LEFT_PADDLE2)==BTN_R1);
    ButtonMap comma=key_map;
    CHECK(apply_button_map(&comma,"cross=Comma",true)==1 && pressed_by(&comma,SDL_SCANCODE_COMMA)==BTN_CROSS);
    puts("PASS: pad and key maps");
}
