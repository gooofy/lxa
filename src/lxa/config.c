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
static bool g_rootless_mode = true;  /* Phase 15: Rootless windowing mode */
static int  g_rootless_cli = -1;     /* --screen: 0, --rootless: 1, -1: not given */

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
            } else if (strcmp(section, "display") == 0) {
                if (strcmp(key, "rootless_mode") == 0) {
                    g_rootless_mode = (strcmp(val, "true") == 0 || strcmp(val, "1") == 0);
                }
            }
        }
    }

    fclose(f);
    return true;
}

void config_reset(void) {
    if (g_rom_path) {
        free(g_rom_path);
        g_rom_path = NULL;
    }

    g_ram_size = 10 * 1024 * 1024;
    g_rootless_mode = true;
    g_rootless_cli = -1;
    g_audio_cli = -1;
    g_audio_ini = -1;
    g_audio_default = true;
    g_audio_file = NULL;
    g_audio_separation = 100;
    g_clipboard_cli = -1;
    g_clipboard_ini = -1;
}

const char *config_get_rom_path(void) {
    return g_rom_path;
}

int config_get_ram_size(void) {
    return g_ram_size;
}

bool config_get_rootless_mode(void) {
    return g_rootless_cli >= 0 ? g_rootless_cli : g_rootless_mode;
}

void config_set_rootless_option(bool enable) {
    g_rootless_cli = enable ? 1 : 0;
}

void config_set_rootless_mode(bool enable) {
    g_rootless_mode = enable;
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
