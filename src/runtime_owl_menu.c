/* SPDX-License-Identifier: GPL-2.0-or-later
 * OWL in the game's own Options menu (on by default; owl_menu=0 in settings.ini or
 * GOW3_OWL_MENU=0 turns it off: the launcher's toggle).
 *
 * Killzone Shadow Fall builds its menus at run time from loose text files, interface/menu/view/
 * *.gum: an XML layout (tabbox, tabheader, tabpane, list, listitem, selectview...) with Lua
 * scripts (gMenu:DoAction("open(file:///campaign/newspaper.gum)") opens another page). The game
 * reads them through the guest file layer (runtime_file.c), so OWL can hand it a patched copy:
 *
 *   view/campaign/options.gum   the pause menu's Options (Game / Collectibles / Controller /
 *                               Audio / Display): an OWL tab is added at the end
 *   view/settings/mainsettings.gum  the main menu's Settings: the same OWL tab
 *
 * The copy is made from the player's own file each launch (nothing of the game ships: only this
 * recipe), written to <data>/out/owl-ui/ and served in place of the original. Each insertion
 * needs its anchor exactly once; if one is missing (another game version, a mod) the original is
 * served unchanged and the log says why. The OWL tab's two items open a page under view/owl/,
 * which does not exist: this file serves a small native page there (the game's blurred
 * background, Back closes it) and tells the overlay to draw the OWL page over it
 * (gow3gpu_owl_page_open). When the player leaves the OWL page, runtime_pad.c taps Circle once so
 * the game's page goes back to Options (gow3gpu_owl_back_tap). */
#define _GNU_SOURCE
#include "runtime.h"
#include "../gpu/gow3gpu.h"
#include <ctype.h>
#include <stdarg.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include "runtime_owl_menu.h"

/* ---- The recipe (pure text, unit-tested in tests/test_owl_menu.c) ---- */

static const char owl_tab_fmt[] = "\t\t\t\t<tab id=\"tab_owl\" label=\"%s\"/>%s";

/* One list item in the game's own settings style (as controllersettings.gum / options.gum). */
static void owl_item(char **out, size_t *len, size_t *cap, const char *id, const char *action,
                     const char *caption, const char *description, const char *nl);

static int append(char **out, size_t *len, size_t *cap, const char *text, size_t n) {
    if (*len + n + 1 > *cap) {
        size_t c = *cap ? *cap : 4096;
        while (*len + n + 1 > c) c *= 2;
        char *grown = realloc(*out, c);
        if (!grown) return -1;
        *out = grown; *cap = c;
    }
    memcpy(*out + *len, text, n);
    *len += n;
    (*out)[*len] = 0;
    return 0;
}
static int appends(char **out, size_t *len, size_t *cap, const char *text) {
    return append(out, len, cap, text, strlen(text));
}
static int appendf(char **out, size_t *len, size_t *cap, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static int appendf(char **out, size_t *len, size_t *cap, const char *fmt, ...) {
    char buffer[2048];
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof(buffer)) return -1;
    return append(out, len, cap, buffer, (size_t)n);
}

static void owl_item(char **out, size_t *len, size_t *cap, const char *id, const char *action,
                     const char *caption, const char *description, const char *nl) {
    appendf(out, len, cap,
        "\t\t\t\t\t<listitem id=\"%s\" class=\"settings\" width=\"1080\" height=\"80\" onaccept=\"%s\" no_cursor_support=\"true\">%s"
        "\t\t\t\t\t\t<panel class=\"box_bg\" height=\"70\"/>%s"
        "\t\t\t\t\t\t<panel width=\"510\" height=\"70\">%s"
        "\t\t\t\t\t\t\t<panel class=\"h_anchors_top\"/>%s"
        "\t\t\t\t\t\t\t<panel class=\"h_anchors_bottom_line\"/>%s"
        "\t\t\t\t\t\t\t<panel class=\"button_settings\" width=\"440\" height=\"50\" valign=\"middle\">%s"
        "\t\t\t\t\t\t\t\t<text class=\"button_caption_large\" valign=\"middle\" x=\"20\">%s</text>%s"
        "\t\t\t\t\t\t\t</panel>%s"
        "\t\t\t\t\t\t</panel>%s"
        "\t\t\t\t\t\t<panel x=\"520\" width=\"560\" height=\"70\">%s"
        "\t\t\t\t\t\t\t<panel class=\"h_anchors_top\"/>%s"
        "\t\t\t\t\t\t\t<panel class=\"h_anchors_bottom_line\"/>%s"
        "\t\t\t\t\t\t\t<text x=\"10\" class=\"title_h_anchors\" valign=\"middle\">%s</text>%s"
        "\t\t\t\t\t\t</panel>%s"
        "\t\t\t\t\t\t<panel class=\"h_anchors_bottom\" width=\"1080\"/>%s"
        "\t\t\t\t\t</listitem>%s",
        id, action, nl, nl, nl, nl, nl, nl, caption, nl, nl, nl, nl, nl, nl, description, nl, nl, nl, nl);
}

static int count_of(const char *text, const char *needle) {
    int n = 0;
    for (const char *p = text; (p = strstr(p, needle)); p += strlen(needle)) ++n;
    return n;
}

/* The OWL tab's list: one item per OWL page, grouped as the launcher groups its settings (the
 * overlay draws page n for the file owl/p<n>_<count>.gum, gow3_overlay.cpp OwlPageId; the last
 * item is Check my setup, owl/setup_<count>.gum). English and Spanish (GOW3_LANGUAGE 3 / 20); plain
 * text: the game's localisation tables have no OWL keys. */
typedef struct { const char *label, *desc; } OwlItemText;
#define OWL_PAGES 8
static const OwlItemText owl_items[2][OWL_PAGES + 1] = {
    {{"Display", "Screen mode, window, resolution, field of view, frame rate, HDR"},
     {"Graphics", "Preset, video memory, textures, detail, sharpening, effects"},
     {"Upscaling and frame generation", "FSR / DLSS / XeSS, upscaling quality, frame generation, Reflex"},
     {"Performance", "Shaders, GPU waits, frames queued, the performance overlay"},
     {"Keyboard and mouse", "Mouse aiming, sensitivity, aim assist, icons; photo mode (F8), free camera (F9/F10)"},
     {"Controller and DualSense", "Sticks, aiming, vibration, light strip, adaptive triggers"},
     {"Interface and sound", "Quick menu, trophies, camera, language, music, sound output"},
     {"Cheats", "God mode, ammo, reload, sprint, Tactical Echo, chapters"},
     {"Check my setup", "What OWL is using on this PC (read only)"}},
    {{"Pantalla", "Modo de pantalla, ventana, resoluci\xc3\xb3n, campo de visi\xc3\xb3n, FPS, HDR"},
     {"Gr\xc3\xa1""ficos", "Ajuste, memoria de video, texturas, detalle, nitidez, efectos"},
     {"Escalado y generaci\xc3\xb3n de fotogramas", "FSR / DLSS / XeSS, calidad, generaci\xc3\xb3n de fotogramas, Reflex"},
     {"Rendimiento", "Shaders, esperas de la GPU, frames en cola, overlay de rendimiento"},
     {"Teclado y mouse", "Apuntar con el mouse, sensibilidad, ayuda de apuntado, iconos; modo foto (F8), c\xc3\xa1mara libre (F9/F10)"},
     {"Mando y DualSense", "Sticks, apuntado, vibraci\xc3\xb3n, barra de luz, gatillos adaptativos"},
     {"Interfaz y sonido", "Men\xc3\xba r\xc3\xa1pido, trofeos, c\xc3\xa1mara, idioma, m\xc3\xbasica, salida de sonido"},
     {"Trucos", "Modo dios, munici\xc3\xb3n, recarga, sprint, Eco t\xc3\xa1""ctico, cap\xc3\xadtulos"},
     {"Revisar mi equipo", "Lo que OWL usa en este PC (solo lectura)"}},
};

int owl_menu_spanish(void) {
    const char *v = getenv("GOW3_LANGUAGE");
    const int id = v ? atoi(v) : 1;
    return id == 3 || id == 20;
}

char *owl_menu_patch(const char *original, const char **problem) {
    static const char tabheader_end[] = "</tabheader>", tabbox_end[] = "</tabbox>", gum_end[] = "</gum>";
    *problem = NULL;
    if (count_of(original, tabheader_end) != 1) { *problem = "no single </tabheader>"; return NULL; }
    if (count_of(original, tabbox_end) != 1) { *problem = "no single </tabbox>"; return NULL; }
    if (count_of(original, gum_end) != 1) { *problem = "no single </gum>"; return NULL; }
    if (strstr(original, "tab_owl")) { *problem = "already has an OWL tab"; return NULL; }
    const char *nl = strstr(original, "\r\n") ? "\r\n" : "\n";
    const OwlItemText *items = owl_items[owl_menu_spanish()];
    char *out = NULL;
    size_t len = 0, cap = 0;
    const char *header = strstr(original, tabheader_end);
    /* The tab goes on its own line before </tabheader>; the text before it ends with the indent
     * of </tabheader>, which stays in front of it. */
    const char *line_start = header;
    while (line_start > original && (line_start[-1] == '\t' || line_start[-1] == ' ')) --line_start;
    append(&out, &len, &cap, original, (size_t)(line_start - original));
    appendf(&out, &len, &cap, owl_tab_fmt, "OWL", nl);
    const char *box = strstr(header, tabbox_end);
    if (!box) { free(out); *problem = "</tabbox> before </tabheader>"; return NULL; }
    const char *box_line = box;
    while (box_line > header && (box_line[-1] == '\t' || box_line[-1] == ' ')) --box_line;
    append(&out, &len, &cap, line_start, (size_t)(box_line - line_start));
    appendf(&out, &len, &cap, "\t\t\t<!-- OWL (PC port): added at run time, the game's file is unchanged -->%s", nl);
    appendf(&out, &len, &cap,
            "\t\t\t<tabpane id=\"tbp_owl\" y=\"100\" class=\"noclip\" default-focus=\"lst_owl\" no_cursor_support=\"true\">%s"
            "\t\t\t\t<list id=\"lst_owl\" class=\"transparent\" width=\"1100\" height=\"800\" y=\"10\" no_cursor_support=\"true\" labelaccept=\"@key{menu_legend_select}\">%s",
            nl, nl);
    for (int i = 0; i <= OWL_PAGES; ++i) {
        char id[32], action[64];
        if (i < OWL_PAGES) {
            snprintf(id, sizeof(id), "lsi_owl_p%d", i);
            snprintf(action, sizeof(action), "script(owlmenuscript,OpenOwlP%d)", i);
        } else {
            snprintf(id, sizeof(id), "lsi_owl_setup");
            snprintf(action, sizeof(action), "script(owlmenuscript,OpenOwlSetup)");
        }
        owl_item(&out, &len, &cap, id, action, items[i].label, items[i].desc, nl);
    }
    appendf(&out, &len, &cap, "\t\t\t\t</list>%s\t\t\t</tabpane>%s", nl, nl);
    const char *end = strstr(box, gum_end);
    if (!end) { free(out); *problem = "</gum> before </tabbox>"; return NULL; }
    append(&out, &len, &cap, box_line, (size_t)(end - box_line));
    /* Each page gets a new name: the game may keep a page it loaded once, and OWL only learns of
     * a page by its file being read. The count lives in the menu's script variables (kept across
     * pages, gMenu:SetScriptVariable as the game's own scripts use it), a local count otherwise. */
    appendf(&out, &len, &cap,
            "\t<script id=\"owlmenuscript\">%s<![CDATA[%s"
            "\t\tlocal owlLocalCount = 0%s"
            "\t\tfunction OwlNextName(inKind)%s"
            "\t\t\towlLocalCount = owlLocalCount + 1%s"
            "\t\t\tlocal n = owlLocalCount%s"
            "\t\t\tlocal ok, v = pcall(function() return gMenu:GetScriptVariable(\"owl_page_count\") end)%s"
            "\t\t\tif ok and v ~= nil and tonumber(v) ~= nil then n = tonumber(v) + 1 end%s"
            "\t\t\tpcall(function() gMenu:SetScriptVariable(\"owl_page_count\", tostring(n)) end)%s"
            "\t\t\tpcall(function() gMenu:PlaySound(\"mnu_sel_gen\", true) end)%s"
            "\t\t\treturn \"file:///owl/\"..inKind..\"_\"..n..\".gum\"%s"
            "\t\tend%s",
            nl, nl, nl, nl, nl, nl, nl, nl, nl, nl, nl, nl);
    for (int i = 0; i <= OWL_PAGES; ++i) {
        char kind[16];
        if (i < OWL_PAGES) snprintf(kind, sizeof(kind), "p%d", i);
        else snprintf(kind, sizeof(kind), "setup");
        appendf(&out, &len, &cap,
                "\t\tfunction OpenOwl%s%s(inEvent)%s"
                "\t\t\tgMenu:DoAction(\"open(\"..OwlNextName(\"%s\")..\")\")%s"
                "\t\tend%s",
                i < OWL_PAGES ? "P" : "Setup", i < OWL_PAGES ? kind + 1 : "", nl, kind, nl, nl);
    }
    appendf(&out, &len, &cap, "]]>%s\t</script>%s", nl, nl);
    appends(&out, &len, &cap, end);
    return out;
}

/* The native page under view/owl/: the game's blurred background and its Back legend; the
 * overlay draws the OWL page over it. */
const char *owl_menu_page(void) {
    return "<gum default-focus=\"pnl_owl\" effect=\"MenuBlurEffect\">\r\n"
           "\t<texture class=\"background\"/>\r\n"
           "\t<!-- OWL (PC port): the OWL page is drawn over this one by the port -->\r\n"
           "\t<panel id=\"pnl_owl\" class=\"projected3d\" x=\"0\" y=\"0\" width=\"1920\" height=\"1080\"\r\n"
           "\t\toncancel=\"back()\" labelcancel=\"@key{menu_legend_back}\">\r\n"
           "\t</panel>\r\n"
           "</gum>\r\n";
}

/* ---- The file layer side ---- */

typedef struct { const char *suffix; int done; int ok; char host[1024]; } OwlPatched;
static OwlPatched owl_files[] = {
    {"interface/menu/view/campaign/options.gum", 0, 0, ""},
    {"interface/menu/view/settings/mainsettings.gum", 0, 0, ""},
};
static pthread_mutex_t owl_lock = PTHREAD_MUTEX_INITIALIZER;
static char owl_page_host[1024];
static int owl_page_ready;

static int owl_enabled(void) {
    static int enabled = -1;
    if (enabled < 0) {
        enabled = gow3gpu_owl_menu_enabled() ? 1 : 0;
        printf("OWL menu: %s (owl_menu in settings.ini / GOW3_OWL_MENU)\n",
               enabled ? "on: OWL tab in the game's Options" : "off");
        fflush(stdout);
    }
    return enabled;
}

static int gum_trace(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("GOW3_GUM_TRACE"); v = e && e[0] == '1'; }
    return v;
}

/* The guest path from "interface/menu/view/" on, lower case, or NULL. */
static const char *view_path(const char *guest, char *lower, size_t size) {
    size_t n = strlen(guest);
    if (n >= size) return NULL;
    for (size_t i = 0; i <= n; ++i) lower[i] = (char)(guest[i] == '\\' ? '/' : tolower((unsigned char)guest[i]));
    return strstr(lower, "interface/menu/view/");
}

static void make_dirs(const char *path) {
    char buffer[1024];
    snprintf(buffer, sizeof(buffer), "%s", path);
    for (char *p = buffer + 1; *p; ++p) {
        if (*p != '/' && *p != '\\') continue;
        const char c = *p;
        *p = 0;
#ifdef _WIN32
        _mkdir(buffer);
#else
        mkdir(buffer, 0755);
#endif
        *p = c;
    }
}

static void owl_dir(char *out, size_t size) {
    const char *data = getenv("GOW3_DATA_DIR");
    if (data && *data) snprintf(out, size, "%s/out/owl-ui", data);
    else snprintf(out, size, "%s/owl-ui", runtime_file_user_dir());
}

static int write_file(const char *path, const char *text) {
    make_dirs(path);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    const size_t n = strlen(text);
    const int ok = fwrite(text, 1, n, f) == n;
    return fclose(f) == 0 && ok ? 0 : -1;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > 4 * 1024 * 1024) { fclose(f); return NULL; }
    char *text = malloc((size_t)n + 1);
    if (text && fread(text, 1, (size_t)n, f) != (size_t)n) { free(text); text = NULL; }
    fclose(f);
    if (text) text[n] = 0;
    return text;
}

int runtime_owl_menu_redirect(const char *guest, char *host, size_t size) {
    char lower[1024];
    const char *view = view_path(guest, lower, sizeof(lower));
    if (!view) return 0;
    if (!owl_enabled()) return 0;
    if (!strncmp(view, "interface/menu/view/owl/", 24)) {
        pthread_mutex_lock(&owl_lock);
        if (!owl_page_ready) {
            char dir[900];
            owl_dir(dir, sizeof(dir));
            snprintf(owl_page_host, sizeof(owl_page_host), "%s/view/owl/page.gum", dir);
            owl_page_ready = write_file(owl_page_host, owl_menu_page()) == 0 ? 1 : -1;
            if (owl_page_ready < 0) printf("OWL menu: cannot write %s\n", owl_page_host);
        }
        const int ready = owl_page_ready > 0;
        pthread_mutex_unlock(&owl_lock);
        if (!ready || strlen(owl_page_host) >= size) return 0;
        snprintf(host, size, "%s", owl_page_host);
        return 1;
    }
    for (size_t i = 0; i < sizeof(owl_files) / sizeof(*owl_files); ++i) {
        OwlPatched *f = &owl_files[i];
        if (strcmp(view, f->suffix)) continue;
        /* The game also looks the name up where there is no such file (its patch folder first):
         * leave those lookups alone, and patch from the first copy that exists. */
        struct stat st;
        if (stat(host, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
        pthread_mutex_lock(&owl_lock);
        char *original = f->done ? NULL : read_file(host);
        if (!f->done && original) {
            f->done = 1;
            const char *problem = "cannot read the game's file";
            char *patched = owl_menu_patch(original, &problem);
            if (patched) {
                char dir[900];
                owl_dir(dir, sizeof(dir));
                snprintf(f->host, sizeof(f->host), "%s/%s", dir, f->suffix + strlen("interface/menu/"));
                if (write_file(f->host, patched) == 0) {
                    f->ok = 1;
                    printf("OWL menu: %s served with the OWL tab (%zu -> %zu bytes, %s)\n", f->suffix,
                           strlen(original), strlen(patched), f->host);
                } else {
                    printf("OWL menu: cannot write %s: stock %s kept\n", f->host, f->suffix);
                }
            } else {
                printf("OWL menu: %s left as the game has it (%s)\n", f->suffix, problem);
            }
            fflush(stdout);
            free(patched);
            free(original);
        }
        const int ok = f->ok && strlen(f->host) < size;
        if (ok) snprintf(host, size, "%s", f->host);
        pthread_mutex_unlock(&owl_lock);
        return ok;
    }
    return 0;
}

void runtime_owl_menu_opened(const char *guest) {
    char lower[1024];
    const char *view = view_path(guest, lower, sizeof(lower));
    if (!view) return;
    const int owl = !strncmp(view, "interface/menu/view/owl/", 24);
    if (gum_trace() || (owl_enabled() && owl)) {
        printf("OWL menu: game opened %s\n", view + strlen("interface/menu/view/"));
        fflush(stdout);
    }
    if (!owl || !owl_enabled()) return;
    /* setup_<n>.gum: Check my setup (100); p<k>_<n>.gum: settings page k; settings_<n>.gum (the
     * first prototype's name): page 0. */
    const char *name = view + 24;
    int page = 0;
    if (!strncmp(name, "setup", 5)) page = 100;
    else if (name[0] == 'p' && name[1] >= '0' && name[1] <= '9') page = atoi(name + 1);
    if (page != 100 && (page < 0 || page >= OWL_PAGES)) page = 0;
    gow3gpu_owl_page_open(page);
}
