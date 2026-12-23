/* SPDX-License-Identifier: GPL-2.0-or-later
 * The OWL-tab recipe (src/runtime_owl_menu.c) on sample menus and, when GOW3_GAME_DIR (or the
 * default folder) holds the game, on the player's own options.gum and mainsettings.gum (read only).
 * Build: clang -std=c11 -Wall -Wextra -Werror -Isrc tests/test_owl_menu.c -o out/owl-menu-test -lpthread */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What the recipe needs from the rest of the runtime. */
const char *runtime_file_user_dir(void) { return "."; }
int gow3gpu_owl_menu_enabled(void) { return 1; }
static int opened_page = -1;
void gow3gpu_owl_page_open(int page) { opened_page = page; }
#define GOW3_OWL_MENU_TEST 1
#include "../src/runtime_owl_menu.c"

static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static int count(const char *text, const char *needle) {
    int n = 0;
    for (const char *p = text; (p = strstr(p, needle)); p += strlen(needle)) ++n;
    return n;
}

/* Opening and closing tags of `name` balance (attributes may lack spaces, as in the game's files;
 * self-closing tags count as both). */
static int balanced(const char *text, const char *name) {
    char open[64], close[64];
    snprintf(open, sizeof(open), "<%s", name);
    snprintf(close, sizeof(close), "</%s>", name);
    int opens = 0;
    const size_t n = strlen(open);
    for (const char *p = text; (p = strstr(p, open)); p += n) {
        const char c = p[n];
        if (c != ' ' && c != '>' && c != '\t' && c != '\r' && c != '\n' && c != '/') continue;
        const char *end = strchr(p, '>');
        if (end && end[-1] == '/') continue;
        ++opens;
    }
    return opens == count(text, close);
}

static void check_patched(const char *name, const char *original) {
    const char *problem = NULL;
    char *patched = owl_menu_patch(original, &problem);
    CHECK(patched != NULL);
    if (!patched) { printf("  %s: %s\n", name, problem); return; }
    CHECK(count(patched, "<tab id=\"tab_owl\"") == 1);
    CHECK(count(patched, "<tabpane id=\"tbp_owl\"") == 1);
    CHECK(count(patched, "<script id=\"owlmenuscript\">") == 1);
    CHECK(count(patched, "</tabheader>") == 1 && count(patched, "</tabbox>") == 1 && count(patched, "</gum>") == 1);
    /* The OWL tab is the last tab, its pane the last pane, the script inside <gum>. */
    CHECK(strstr(patched, "tab_owl") < strstr(patched, "</tabheader>"));
    CHECK(strstr(patched, "tbp_owl") < strstr(patched, "</tabbox>"));
    CHECK(strstr(patched, "tbp_owl") > strstr(patched, "</tabheader>"));
    CHECK(strstr(patched, "<script id=\"owlmenuscript\">") > strstr(patched, "</tabbox>"));
    /* One list item per OWL page and Check my setup, each with its script function. */
    for (int i = 0; i < OWL_PAGES; ++i) {
        char item[64], fn[64];
        snprintf(item, sizeof(item), "id=\"lsi_owl_p%d\"", i);
        snprintf(fn, sizeof(fn), "function OpenOwlP%d(inEvent)", i);
        CHECK(count(patched, item) == 1 && count(patched, fn) == 1);
        snprintf(fn, sizeof(fn), "script(owlmenuscript,OpenOwlP%d)", i);
        CHECK(count(patched, fn) == 1);
    }
    CHECK(count(patched, "function OpenOwlSetup(inEvent)") == 1 && count(patched, "id=\"lsi_owl_setup\"") == 1);
    static const char *const tags[] = {"tabbox", "tabheader", "tabpane", "list", "listitem", "panel", "script", "gum"};
    for (size_t i = 0; i < sizeof(tags) / sizeof(*tags); ++i) {
        if (!balanced(patched, tags[i])) printf("  %s: <%s> unbalanced\n", name, tags[i]);
        CHECK(balanced(patched, tags[i]));
    }
    /* Everything of the original is still there, in order (the recipe only inserts). */
    const char *o = original, *p = patched;
    while (*o && *p) { if (*o == *p) ++o; ++p; }
    CHECK(*o == 0);
    /* Line endings follow the file's. */
    if (strstr(original, "\r\n")) CHECK(count(patched, "\n") == count(patched, "\r\n"));
    /* A second pass refuses (already patched). */
    char *again = owl_menu_patch(patched, &problem);
    CHECK(again == NULL);
    free(again);
    printf("ok %s (%zu -> %zu bytes)\n", name, strlen(original), strlen(patched));
    free(patched);
}

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *t = malloc((size_t)n + 1);
    if (fread(t, 1, (size_t)n, f) != (size_t)n) n = 0;
    t[n] = 0;
    fclose(f);
    return t;
}

int main(void) {
    static const char sample[] =
        "<gum default-focus=\"lst_game\">\r\n\t<panel>\r\n\t\t<tabbox id=\"tbx\">\r\n"
        "\t\t\t<tabheader width=\"910\">\r\n\t\t\t\t<tab id=\"a\" label=\"A\"/>\r\n\t\t\t</tabheader>\r\n"
        "\t\t\t<tabpane id=\"tbp_a\"><list id=\"l\"></list></tabpane>\r\n\t\t</tabbox>\r\n\t</panel>\r\n</gum>\r\n";
    check_patched("sample (CRLF)", sample);
    static const char sample_lf[] =
        "<gum>\n<tabbox>\n<tabheader>\n<tab label=\"A\"/>\n</tabheader>\n<tabpane id=\"x\"/>\n</tabbox>\n</gum>\n";
    check_patched("sample (LF)", sample_lf);
    /* Anchors missing or repeated: refused, the caller serves the original. */
    const char *problem = NULL;
    CHECK(owl_menu_patch("<gum><panel/></gum>", &problem) == NULL && problem);
    CHECK(owl_menu_patch("<gum><tabbox><tabheader></tabheader></tabbox><tabbox><tabheader></tabheader></tabbox></gum>",
                         &problem) == NULL);
    /* The page served under view/owl/ is a page of its own with Back. */
    CHECK(strstr(owl_menu_page(), "oncancel=\"back()\"") != NULL);
    /* Opening an OWL page tells the overlay which one. */
    runtime_owl_menu_opened("/app0/interface/menu/view/owl/setup_3.gum");
    CHECK(opened_page == 100);
    runtime_owl_menu_opened("/app0/interface/menu/view/owl/settings_4.gum");
    CHECK(opened_page == 0);
    runtime_owl_menu_opened("/app0/interface/menu/view/owl/p5_12.gum");
    CHECK(opened_page == 5);
    runtime_owl_menu_opened("/app0/interface/menu/view/owl/p7_2.gum");
    CHECK(opened_page == 7);
    runtime_owl_menu_opened("/app0/interface/menu/view/owl/p9_2.gum");
    CHECK(opened_page == 0);
    opened_page = -1;
    runtime_owl_menu_opened("/app0/interface/menu/view/campaign/options.gum");
    CHECK(opened_page == -1);

    const char *game = getenv("GOW3_GAME_DIR");
    if (!game || !*game) game = "E:/Games/Killzone Shadow Fall";
    static const char *const files[] = {"interface/menu/view/campaign/options.gum",
                                        "interface/menu/view/settings/mainsettings.gum"};
    for (size_t i = 0; i < 2; ++i) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", game, files[i]);
        char *text = slurp(path);
        if (!text) { printf("skip %s (no game files)\n", files[i]); continue; }
        check_patched(files[i], text);
        free(text);
        /* The file layer: a lookup of a copy that does not exist (the game probing its patch
         * folder first) leaves that path alone and does not stop the real file from getting the
         * tab afterwards (it used to: the tab never showed in the main menu Settings). */
        char guest[1024], host[1024];
        snprintf(guest, sizeof(guest), "/app0/localcachepink/%s", files[i]);
        snprintf(host, sizeof(host), "%s/no-such-folder/%s", game, files[i]);
        CHECK(runtime_owl_menu_redirect(guest, host, sizeof(host)) == 0);
        CHECK(strstr(host, "no-such-folder") != NULL);
        snprintf(guest, sizeof(guest), "/app0/%s", files[i]);
        CHECK(runtime_owl_menu_redirect(guest, path, sizeof(path)) == 1);
        CHECK(strstr(path, "owl-ui") != NULL);
        char *served = slurp(path);
        CHECK(served && count(served, "OWL") > 0);
        free(served);
    }
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    puts("owl menu test: all passed");
    return 0;
}
