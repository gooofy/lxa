#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include "config.h"
#include "vfs.h"
#include "util.h"

static char *g_rom_path = NULL;
static int g_ram_size = 10 * 1024 * 1024;
static int  g_rootless_cli = -1;     /* --screen: 0, --rootless: 1, -1: not given */
static int  g_rootless_ini = -1;
static char *g_workbench = NULL;     /* the Workbench's screen mode */
static const char *g_workbench_cli = NULL;
static char *g_look = NULL;          /* config.ini [display] look */
static const char *g_look_cli = NULL;
static char *g_pointer = NULL;       /* config.ini [display] pointer */
static const char *g_pointer_cli = NULL;

/*
 * Host sound output.  The emulated audio hardware always runs; this only
 * decides whether its samples reach the host's speakers.  Precedence:
 * command line (--audio/--no-audio) > config.ini [audio] enabled >
 * LXA_AUDIO environment variable > built-in default (on for the interactive
 * lxa, off for liblxa, i.e. the test drivers and the twin runner).
 */
static int  g_audio_cli = -1;      /* -1: not given */
static int  g_audio_ini = -1;
static bool g_audio_default = true;
static const char *g_audio_file = NULL;     /* --audio-file */
static int  g_audio_separation = 100;

/* The host's clipboard, with the same precedence */
static int  g_clipboard_cli = -1;
static int  g_clipboard_ini = -1;

/*
 * The host keys that can be Amiga keys.  hid: USB HID usage of the keyboard
 * page, which is SDL's scancode; amiga: the Amiga key it is by default.
 */
enum { AMIGA_LEFT, AMIGA_RIGHT, AMIGA_NONE };
static const struct { const char *name; int hid; int amiga; } g_host_keys[] = {
    {"ralt", 0xE6, AMIGA_NONE},        {"lalt", 0xE2, AMIGA_NONE},     {"rctrl", 0xE4, AMIGA_RIGHT},
    {"lctrl", 0xE0, AMIGA_NONE},       {"lsuper", 0xE3, AMIGA_LEFT},   {"rsuper", 0xE7, AMIGA_RIGHT},
    {"menu", 0x65, AMIGA_RIGHT},       {"capslock", 0x39, AMIGA_NONE}, {"scrolllock", 0x47, AMIGA_NONE},
    {"pause", 0x48, AMIGA_NONE},       {"printscreen", 0x46, AMIGA_NONE},
    {"f11", 0x44, AMIGA_NONE},         {"f12", 0x45, AMIGA_NONE},      {"home", 0x4A, AMIGA_NONE},
    {"end", 0x4D, AMIGA_NONE},         {"pageup", 0x4B, AMIGA_NONE},   {"pagedown", 0x4E, AMIGA_NONE},
    {"numlock", 0x53, AMIGA_NONE},
};
#define NUM_HOST_KEYS ((int)(sizeof(g_host_keys) / sizeof(g_host_keys[0])))
static const char *const g_amiga_names[] = {"left_amiga", "right_amiga"};
static unsigned g_amiga_keys[2];    /* config.ini [keyboard]: a bit per host key; 0: the default */

static int parse_bool(const char *val)
{
    if (!strcasecmp(val, "1") || !strcasecmp(val, "true") || !strcasecmp(val, "on") || !strcasecmp(val, "yes"))
        return 1;
    if (!strcasecmp(val, "0") || !strcasecmp(val, "false") || !strcasecmp(val, "off") || !strcasecmp(val, "no"))
        return 0;
    return -1;
}

static char *trim(char *str) {
    char *end;
    while (isspace((unsigned char)*str)) str++;
    if (*str == 0) return str;
    end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) end--;
    end[1] = '\0';
    return str;
}

static void keyboard_error(const char *what, const char *name) {
    char names[256] = "";

    for (int i = 0; i < NUM_HOST_KEYS; i++) {
        strcat(names, i ? ", " : "");
        strcat(names, g_host_keys[i].name);
    }
    lxa_error("config.ini [keyboard] %s '%s', the default stays; the keys are %s", what, name, names);
}

/* a list of host keys, separated by commas; 0 if one is unknown */
static unsigned parse_keys(const char *setting, char *val) {
    unsigned keys = 0;
    char *name;

    while ((name = strsep(&val, ","))) {
        int i = 0;

        name = trim(name);
        while (i < NUM_HOST_KEYS && strcasecmp(name, g_host_keys[i].name))
            i++;
        if (i == NUM_HOST_KEYS) {
            char what[64];

            snprintf(what, sizeof(what), "%s: unknown key", setting);
            keyboard_error(what, name);
            return 0;
        }
        keys |= 1u << i;
    }
    return keys;
}

bool config_load(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return false;

    char line[1024];
    char section[64] = "";

    while (fgets(line, sizeof(line), f)) {
        char *l = trim(line);
        if (l[0] == '#' || l[0] == ';' || l[0] == '\0') continue;

        if (l[0] == '[' && l[strlen(l)-1] == ']') {
            strncpy(section, l + 1, sizeof(section) - 1);
            section[strlen(section)-1] = '\0';
            continue;
        }

        char *eq = strchr(l, '=');
        if (eq) {
            *eq = '\0';
            char *key = trim(l);
            char *val = trim(eq + 1);

            if (strcmp(section, "system") == 0) {
                if (strcmp(key, "rom_path") == 0) {
                    if (g_rom_path) free(g_rom_path);
                    g_rom_path = strdup(val);
                } else if (strcmp(key, "ram_size") == 0) {
                    g_ram_size = atoi(val);
                }
            } else if (strcmp(section, "drives") == 0 || strcmp(section, "floppies") == 0) {
                vfs_add_drive(key, val);
            } else if (strcmp(section, "assigns") == 0) {
                /* Phase 18: Support [assigns] section for library/device paths */
                vfs_assign_add(key, val, ASSIGN_LOCK);
            } else if (strcmp(section, "audio") == 0) {
                if (strcmp(key, "enabled") == 0) {
                    g_audio_ini = parse_bool(val);
                } else if (strcmp(key, "separation") == 0) {
                    int n = atoi(val);
                    g_audio_separation = n < 0 ? 0 : n > 100 ? 100 : n;
                }
            } else if (strcmp(section, "clipboard") == 0) {
                if (strcmp(key, "enabled") == 0) {
                    g_clipboard_ini = parse_bool(val);
                }
            } else if (strcmp(section, "keyboard") == 0) {
                for (int side = 0; side < 2; side++)
                    if (strcmp(key, g_amiga_names[side]) == 0)
                        g_amiga_keys[side] = parse_keys(key, val);
            } else if (strcmp(section, "display") == 0) {
                if (strcmp(key, "rootless_mode") == 0) {
                    g_rootless_ini = (strcmp(val, "true") == 0 || strcmp(val, "1") == 0);
                } else if (strcmp(key, "workbench") == 0) {
                    config_set_workbench(val);
                } else if (strcmp(key, "look") == 0) {
                    config_set_look(val);
                } else if (strcmp(key, "pointer") == 0) {
                    config_set_pointer(val);
                }
            }
        }
    }

    fclose(f);

    for (int i = 0; i < NUM_HOST_KEYS; i++)
        if (g_amiga_keys[AMIGA_LEFT] & g_amiga_keys[AMIGA_RIGHT] & 1u << i) {
            keyboard_error("left_amiga and right_amiga: both have the key", g_host_keys[i].name);
            g_amiga_keys[AMIGA_LEFT] = g_amiga_keys[AMIGA_RIGHT] = 0;
        }
    return true;
}

void config_reset(void) {
    if (g_rom_path) {
        free(g_rom_path);
        g_rom_path = NULL;
    }

    g_ram_size = 10 * 1024 * 1024;
    g_rootless_cli = -1;
    g_rootless_ini = -1;
    config_set_workbench(NULL);
    g_workbench_cli = NULL;
    config_set_look(NULL);
    g_look_cli = NULL;
    config_set_pointer(NULL);
    g_pointer_cli = NULL;
    g_audio_cli = -1;
    g_audio_ini = -1;
    g_audio_default = true;
    g_audio_file = NULL;
    g_audio_separation = 100;
    g_clipboard_cli = -1;
    g_clipboard_ini = -1;
    g_amiga_keys[AMIGA_LEFT] = g_amiga_keys[AMIGA_RIGHT] = 0;
}

const char *config_get_rom_path(void) {
    return g_rom_path;
}

int config_get_ram_size(void) {
    return g_ram_size;
}

bool config_get_rootless_mode(void) {
    if (g_rootless_cli >= 0)
        return g_rootless_cli;
    return g_rootless_ini >= 0 ? g_rootless_ini : false;    /* the default: the whole Amiga screen */
}

void config_set_rootless_option(bool enable) {
    g_rootless_cli = enable ? 1 : 0;
}

void config_set_rootless_mode(bool enable) {
    g_rootless_ini = enable ? 1 : 0;
}

void config_set_workbench(const char *text) {
    free(g_workbench);
    g_workbench = text ? strdup(text) : NULL;
}

const char *config_get_workbench(void) {
    return g_workbench;
}

void config_set_workbench_option(const char *text) {
    g_workbench_cli = text;
}

const char *config_get_workbench_option(void) {
    return g_workbench_cli;
}

void config_set_look(const char *text) {
    free(g_look);
    g_look = text ? strdup(text) : NULL;
}

void config_set_look_option(const char *text) {
    g_look_cli = text;
}

/* an empty text counts as not given */
static const char *first_given(const char *cli, const char *env, const char *ini) {
    const char *const given[] = {cli, env, ini};

    for (int i = 0; i < 3; i++)
        if (given[i] && *given[i])
            return given[i];
    return NULL;
}

const char *config_get_look(void) {
    return first_given(g_look_cli, getenv("LXA_LOOK"), g_look);
}

void config_set_pointer(const char *text) {
    free(g_pointer);
    g_pointer = text ? strdup(text) : NULL;
}

void config_set_pointer_option(const char *text) {
    g_pointer_cli = text;
}

const char *config_get_pointer(void) {
    return first_given(g_pointer_cli, getenv("LXA_POINTER"), g_pointer);
}

void config_set_audio(bool enable) {
    g_audio_cli = enable ? 1 : 0;
}

void config_set_audio_default(bool enable) {
    g_audio_default = enable;
}

static bool switch_state(int cli, int ini, const char *env_name, bool standard) {
    const char *env;

    if (cli >= 0)
        return cli;
    if (ini >= 0)
        return ini;
    env = getenv(env_name);
    if (env && parse_bool(env) >= 0)
        return parse_bool(env);
    return standard;
}

bool config_get_audio_enabled(void) {
    return switch_state(g_audio_cli, g_audio_ini, "LXA_AUDIO", g_audio_default);
}

void config_set_clipboard(bool enable) {
    g_clipboard_cli = enable ? 1 : 0;
}

bool config_get_clipboard_enabled(void) {
    return switch_state(g_clipboard_cli, g_clipboard_ini, "LXA_CLIPBOARD", true);
}

void config_set_audio_file(const char *path) {
    g_audio_file = path;
}

const char *config_get_audio_file(void) {
    const char *env = getenv("LXA_AUDIO_FILE");

    return g_audio_file ? g_audio_file : env && *env ? env : NULL;
}

int config_get_audio_separation(void) {
    return g_audio_separation;
}

int config_get_amiga_key(int hid) {
    static const int rawkey[] = {0x66, 0x67};
    int i = 0, side;

    while (i < NUM_HOST_KEYS && g_host_keys[i].hid != hid)
        i++;
    if (i == NUM_HOST_KEYS)
        return -1;
    for (side = 0; side < 2; side++)
        if (g_amiga_keys[side] & 1u << i)
            return rawkey[side];
    side = g_host_keys[i].amiga;
    return side != AMIGA_NONE && !g_amiga_keys[side] ? rawkey[side] : -1;
}
