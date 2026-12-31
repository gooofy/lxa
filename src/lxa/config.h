#ifndef HAVE_CONFIG_H
#define HAVE_CONFIG_H

#include <stdbool.h>

bool config_load(const char *path);
void config_reset(void);
const char *config_get_rom_path(void);
int config_get_ram_size(void);

/*
 * Rootless mode: each window on the Workbench gets a host window of its own.
 * Off by default: one host window shows the whole Amiga screen.
 * Command line > config.ini [display] rootless_mode > default.
 */
bool config_get_rootless_mode(void);
void config_set_rootless_mode(bool enable);
/* the command line (--rootless, --screen): goes before config.ini */
void config_set_rootless_option(bool enable);

/*
 * The screen mode of the Workbench as text (workbench_mode.h), NULL if not
 * given: config.ini [display] workbench, and the option --workbench.
 */
void config_set_workbench(const char *text);
const char *config_get_workbench(void);
void config_set_workbench_option(const char *text);
const char *config_get_workbench_option(void);

/*
 * The look file (look.h) or "own", as it is written; NULL if not given:
 * command line > LXA_LOOK env > config.ini [display] look.  An empty text
 * counts as not given.
 */
void config_set_look(const char *text);
void config_set_look_option(const char *text);
const char *config_get_look(void);

/*
 * The mouse pointer in the window with the whole screen, "amiga" or "host", as it is
 * written; NULL if not given: command line > LXA_POINTER env > config.ini [display]
 * pointer, as for the look.
 */
void config_set_pointer(const char *text);
void config_set_pointer_option(const char *text);
const char *config_get_pointer(void);

/*
 * Host sound output (the emulated audio hardware runs either way).
 * Command line > config.ini [audio] enabled > LXA_AUDIO env (0/1, on/off) >
 * default (on for interactive lxa; liblxa sets it off: tests run silently).
 */
void config_set_audio(bool enable);
void config_set_audio_default(bool enable);
bool config_get_audio_enabled(void);

/*
 * The host's clipboard for Amiga programs: command line > config.ini
 * [clipboard] enabled > LXA_CLIPBOARD env > on.  Never in liblxa and on the
 * virtual clock (lxa_clip.c).
 */
void config_set_clipboard(bool enable);
bool config_get_clipboard_enabled(void);

/*
 * The file (WAV) the sound is written to instead of being played, or NULL:
 * command line > LXA_AUDIO_FILE env.  Written also when the sound is off.
 */
void config_set_audio_file(const char *path);
const char *config_get_audio_file(void);

/* config.ini [audio] separation: how far the stereo sides are apart, in
 * percent (default 100: as on an Amiga, a channel is heard on one side only) */
int config_get_audio_separation(void);

/*
 * The Amiga key (raw key 0x66 left, 0x67 right) that a host key is, or -1:
 * config.ini [keyboard] left_amiga and right_amiga, else the defaults.  hid is
 * the key's USB HID usage, that is its SDL_Scancode.
 */
int config_get_amiga_key(int hid);

#endif
