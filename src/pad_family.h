/* SPDX-License-Identifier: GPL-2.0-or-later
 * Which button prompts a gamepad gets on Automatic (runtime_pad_prompt_set, src/prompt_hook.h).
 * Kept apart from runtime_pad.c so it is tested on its own (tests/test_pad_family.c) and so the
 * pad code only gains a call. The launcher's picture follows the same families
 * (launcher/kzsf_pads.py). */
#ifndef OWL_PAD_FAMILY_H
#define OWL_PAD_FAMILY_H
#include <stdint.h>
#include <string.h>
#include <SDL3/SDL_gamepad.h>

/* Pad families. */
enum { OWL_PAD_GENERIC, OWL_PAD_XBOX, OWL_PAD_PS4, OWL_PAD_PS5, OWL_PAD_NINTENDO, OWL_PAD_STEAM, OWL_PAD_FAMILIES };

/* The prompt sets (GOW3_PROMPT_SET_* of prompt_hook.h, -1 the game's own PS4 icons). */
enum { OWL_PROMPTS_PS4 = -1, OWL_PROMPTS_KEYBOARD = 0, OWL_PROMPTS_XBOX = 1, OWL_PROMPTS_NINTENDO = 2,
       OWL_PROMPTS_DUALSENSE = 3 };

/* Prompt icons past the game's 16 buttons (EIconType 0..15), which the prompt bindings
 * (runtime_pad_prompt_*_binding) also draw: the menus' images of two or four d-pad directions
 * (updown, leftright, leftrightupdown), of the sticks moved (LAnalog, RAnalog) and of the
 * touchpad (capacitor), and the HUD atlas's stick axes (its entries with an axis, LeftX LeftY
 * RightX RightY: OWL_ICON_AXIS + axis). Bits of a 32-bit mask (Gow3PromptAtlas.supported). */
enum { OWL_ICON_UPDOWN = 16, OWL_ICON_LEFTRIGHT = 17, OWL_ICON_DPAD = 18, OWL_ICON_LSTICK = 19, OWL_ICON_RSTICK = 20,
       OWL_ICON_TOUCHPAD = 21, OWL_ICON_AXIS = 24, OWL_ICON_AXES = 4, OWL_ICONS = 32 };

/* The family of a pad from SDL's type (the real one under Steam Input), its USB/Bluetooth ids and
 * the label SDL gives its bottom face button. SDL 3.4 as shipped has no Switch 2 driver (it needs
 * libusb), so a Switch 2 Pro Controller may arrive as an unknown type: its ids still say Nintendo. */
static inline int owl_pad_family(int type, uint16_t vendor, uint16_t product, int south_label) {
    switch (type) {
    case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: return OWL_PAD_PS4;
    case SDL_GAMEPAD_TYPE_PS5: return OWL_PAD_PS5;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return OWL_PAD_NINTENDO;
    case SDL_GAMEPAD_TYPE_STEAM: return OWL_PAD_STEAM;
    case SDL_GAMEPAD_TYPE_XBOX360: case SDL_GAMEPAD_TYPE_XBOXONE: return OWL_PAD_XBOX;
    default: break;
    }
    /* A pad that prints B at the bottom is laid out like a Nintendo one (SDL buttons are places). */
    if (south_label == SDL_GAMEPAD_BUTTON_LABEL_B) return OWL_PAD_NINTENDO;
    if (south_label == SDL_GAMEPAD_BUTTON_LABEL_CROSS) return product == 0x0ce6 || product == 0x0df2 ? OWL_PAD_PS5 : OWL_PAD_PS4;
    switch (vendor) {
    case 0x054c: return product == 0x0ce6 || product == 0x0df2 ? OWL_PAD_PS5 : OWL_PAD_PS4; /* Sony */
    case 0x057e: return type == SDL_GAMEPAD_TYPE_GAMECUBE ? OWL_PAD_GENERIC : OWL_PAD_NINTENDO;
    case 0x28de: return product == 0x11ff ? OWL_PAD_XBOX : OWL_PAD_STEAM; /* Valve; 11ff: Steam Input's virtual pad */
    case 0x045e: return OWL_PAD_XBOX; /* Microsoft */
    default: return OWL_PAD_GENERIC;
    }
}

/* The prompts a family gets on Automatic: PlayStation pads their own look, Nintendo pads their
 * letters (A right, B bottom), everything else (Xbox, Steam controllers, generic pads, GameCube)
 * Xbox's, which SDL's button names follow. */
static inline int owl_pad_family_prompts(int family) {
    switch (family) {
    case OWL_PAD_PS4: return OWL_PROMPTS_PS4;
    case OWL_PAD_PS5: return OWL_PROMPTS_DUALSENSE;
    case OWL_PAD_NINTENDO: return OWL_PROMPTS_NINTENDO;
    default: return OWL_PROMPTS_XBOX;
    }
}

/* The Button prompts setting (0 automatic, 1 keyboard and mouse, 2 PS4, 3 Xbox, 4 DualSense,
 * 5 Nintendo): its set, or -2 for Automatic. */
static inline int owl_prompt_style_set(int style) {
    switch (style) {
    case 1: return OWL_PROMPTS_KEYBOARD;
    case 2: return OWL_PROMPTS_PS4;
    case 3: return OWL_PROMPTS_XBOX;
    case 4: return OWL_PROMPTS_DUALSENSE;
    case 5: return OWL_PROMPTS_NINTENDO;
    default: return -2;
    }
}

static const char *const owl_pad_family_names[OWL_PAD_FAMILIES] = {
    "generic", "xbox", "ps4", "dualsense", "nintendo", "steam"};

/* GOW3_PROMPT_PAD=<family name>: the family Automatic assumes for any pad (tests on one pad). */
static inline int owl_pad_family_named(const char *name) {
    for (int i = 0; name && i < OWL_PAD_FAMILIES; ++i)
        if (!strcmp(name, owl_pad_family_names[i])) return i;
    return -1;
}
#endif
