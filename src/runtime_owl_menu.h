/* SPDX-License-Identifier: GPL-2.0-or-later
 * OWL tab in the game's Options menus (src/runtime_owl_menu.c). */
#ifndef GOW3_RUNTIME_OWL_MENU_H
#define GOW3_RUNTIME_OWL_MENU_H
#include <stddef.h>

/* The patch recipe: the menu file with an OWL tab added, or NULL with *problem saying why (an
 * anchor missing or not unique: the caller serves the original). Free the result. */
char *owl_menu_patch(const char *original, const char **problem);
/* The page served for view/owl/<name>.gum. */
const char *owl_menu_page(void);
/* 1 when GOW3_LANGUAGE is Spanish (3 Spain, 20 Latin America). */
int owl_menu_spanish(void);

/* runtime_file.c translate(): a menu file OWL serves its own copy of: `host` (the game's file)
 * is replaced by that copy's path, returns 1. Off (owl_menu=0): always 0. */
int runtime_owl_menu_redirect(const char *guest, char *host, size_t size);
/* runtime_file.c open: the game opened `guest`; an OWL page opens the overlay's OWL page. */
void runtime_owl_menu_opened(const char *guest);
#endif
