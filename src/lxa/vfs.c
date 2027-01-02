#ifndef _GNU_SOURCE
#define _GNU_SOURCE         /* nftw() */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h>
#include <pwd.h>
#include <fcntl.h>
#include <ftw.h>
#include <sys/file.h>
#include <time.h>
#include "vfs.h"
#include "lxa_cli.h"
#include "lxa_hostpath.h"
#include "lxa_override.h"
#include "util.h"

typedef struct drive_map_s drive_map_t;
struct drive_map_s {
    drive_map_t *next;
    char *amiga_name;
    char *linux_path;
};

static drive_map_t *g_drive_maps = NULL;

/*
 * Volume names (Phase 238).  AmigaOS names every object by the volume it
 * lives on: the Workbench 3.1 boot partition is "System", RAM: is the volume
 * "Ram Disk".  lxa's drives and the SYS: assign are device names; this table
 * gives them their volume name, which NameFromLock()/Examine() report and
 * which works as a path prefix ("Ram Disk:T").
 */
#define MAX_VOLNAMES 16
static struct { char device[32]; char volume[32]; } g_volnames[MAX_VOLNAMES];
static int g_nvolnames = -1;   /* -1: defaults not installed yet */

static void volnames_init(void)
{
    if (g_nvolnames >= 0)
        return;
    g_nvolnames = 0;
    vfs_set_volume_name("SYS", "System");
    vfs_set_volume_name("RAM", "Ram Disk");
}

bool vfs_set_volume_name(const char *device, const char *volume)
{
    int i;

    volnames_init();
    for (i = 0; i < g_nvolnames; i++) {
        if (!strcasecmp(g_volnames[i].device, device)) {
            if (!volume || !*volume) {
                g_volnames[i] = g_volnames[--g_nvolnames];
                return true;
            }
            snprintf(g_volnames[i].volume, sizeof(g_volnames[i].volume), "%s", volume);
            return true;
        }
    }
    if (!volume || !*volume)
        return true;
    if (g_nvolnames >= MAX_VOLNAMES)
        return false;
    snprintf(g_volnames[g_nvolnames].device, sizeof(g_volnames[0].device), "%s", device);
    snprintf(g_volnames[g_nvolnames].volume, sizeof(g_volnames[0].volume), "%s", volume);
    g_nvolnames++;
    return true;
}

/* the volume name of a drive / of SYS: (the device name if it has none) */
const char *vfs_volume_of(const char *device)
{
    int i;

    volnames_init();
    for (i = 0; i < g_nvolnames; i++)
        if (!strcasecmp(g_volnames[i].device, device))
            return g_volnames[i].volume;
    return device;
}

/* the device behind a volume name, or NULL */
const char *vfs_device_of_volume(const char *volume)
{
    int i;

    volnames_init();
    for (i = 0; i < g_nvolnames; i++)
        if (!strcasecmp(g_volnames[i].volume, volume))
            return g_volnames[i].device;
    return NULL;
}

static char g_lxa_home[PATH_MAX] = "";
static char g_progdir[PATH_MAX] = "";  /* directory of the program lxa was started with */

/*
 * Phase 7: Assignment System
 *
 * Assigns are stored separately from drives. An assign can have multiple
 * paths (for multi-assigns created with AssignAdd). We store them in a
 * linked list of assign entries, each containing a linked list of paths.
 */

typedef struct assign_path_s assign_path_t;
struct assign_path_s {
    assign_path_t *next;
    char *linux_path;
    bool of_program;         /* its own drawer, vfs_assign_prepend_path() */
};

typedef struct assign_entry_s assign_entry_t;
struct assign_entry_s {
    assign_entry_t *next;
    char *name;              /* Assign name (without colon) */
    assign_type_t type;      /* Type of assign */
    assign_path_t *paths;    /* List of paths (first is primary) */
    char *text;              /* the Amiga name of a late or path assign, or NULL */
};

static assign_entry_t *g_assigns = NULL;

/* Forward declaration for find_assign (used by vfs_resolve_path) */
static assign_entry_t *find_assign(const char *name);

/* Get the user's home directory */
static const char *get_user_home(void)
{
    const char *home = getenv("HOME");
    if (!home) {
        struct passwd *pw = getpwuid(getuid());
        if (pw) home = pw->pw_dir;
    }
    return home;
}

bool vfs_expand_home(const char *path, char *expanded, size_t size)
{
    const char *home = path[0] == '~' ? get_user_home() : NULL;
    int written = snprintf(expanded, size, "%s%s", home ? home : "", home ? path + 1 : path);

    return written >= 0 && (size_t)written < size;
}

static bool normalize_host_path(const char *input_path, char *normalized_path, size_t normalized_size)
{
    char expanded_path[PATH_MAX];
    const char *path_to_use = input_path;
    char *resolved;

    if (!input_path || !normalized_path || normalized_size == 0) {
        return false;
    }

    if (vfs_expand_home(input_path, expanded_path, sizeof(expanded_path))) {
        path_to_use = expanded_path;
    }

    resolved = realpath(path_to_use, NULL);
    if (resolved) {
        strncpy(normalized_path, resolved, normalized_size - 1);
        normalized_path[normalized_size - 1] = '\0';
        free(resolved);
        return true;
    }

    strncpy(normalized_path, path_to_use, normalized_size - 1);
    normalized_path[normalized_size - 1] = '\0';
    return true;
}

/* Static buffer for data directory path */
static char g_data_dir[PATH_MAX] = "";

static void std_root_remove(void);

void vfs_reset(void)
{
    drive_map_t *drive = g_drive_maps;
    assign_entry_t *assign = g_assigns;

    std_root_remove();
    while (drive)
    {
        drive_map_t *next = drive->next;

        free(drive->amiga_name);
        free(drive->linux_path);
        free(drive);
        drive = next;
    }
    g_drive_maps = NULL;
    g_nvolnames = -1;       /* the next session names its volumes itself */

    while (assign)
    {
        assign_entry_t *next_assign = assign->next;
        assign_path_t *path = assign->paths;

        while (path)
        {
            assign_path_t *next_path = path->next;

            free(path->linux_path);
            free(path);
            path = next_path;
        }

        free(assign->text);
        free(assign->name);
        free(assign);
        assign = next_assign;
    }
    g_assigns = NULL;

    g_lxa_home[0] = '\0';
    g_progdir[0] = '\0';
    g_data_dir[0] = '\0';
    g_nvolnames = -1;
}

/* The places where lxa's own files may be, the first one first: where the user says, beside
 * the program, and only then where another lxa may be installed.  false: there is no n-th. */
static bool get_place(int n, char *dir)
{
    static const char *const beside[] = {
        "../share/lxa",         /* <prefix>/bin/lxa */
        "../../target/sys",     /* <build directory>/host/bin/lxa */
    };
    const char *named = getenv("LXA_DATA_DIR");
    const char *fixed = getenv("LXA_TEST_PLACES");      /* tests/cli/test_install.py */
    char path[PATH_MAX], *slash;

    dir[0] = '\0';
    if (n == 0) {
        if (named)
            snprintf(dir, PATH_MAX, "%s", named);
        return true;
    }
    if (n <= 2) {
        /* (the program itself, whatever link it was started through) */
        if (lxa_exe_path(path, sizeof(path)) > 0 && (slash = strrchr(path, '/')) != NULL) {
            int len = snprintf(slash + 1, sizeof(path) - (size_t)(slash + 1 - path), "%s", beside[n - 1]);
            if ((size_t)len >= sizeof(path) - (size_t)(slash + 1 - path) || !realpath(path, dir))
                dir[0] = '\0';
        }
        return true;
    }
    if (!fixed)
        fixed = "/usr/local/share/lxa:/usr/share/lxa";
    for (n -= 3; n > 0 && fixed; n--) {
        fixed = strchr(fixed, ':');
        if (fixed)
            fixed++;
    }
    if (!fixed)
        return false;
    snprintf(dir, PATH_MAX, "%.*s", (int)strcspn(fixed, ":"), fixed);
    return true;
}

/* Get the installation data directory: the first place that has the files of SYS: */
static const char *get_data_dir(void)
{
    char dir[PATH_MAX], path[PATH_MAX];

    /* Return cached result if already found */
    if (g_data_dir[0]) return g_data_dir;

    for (int n = 0; get_place(n, dir); n++) {
        int len = snprintf(path, sizeof(path), "%s/System", dir);
        if (!dir[0] || (size_t)len >= sizeof(path))
            continue;
        /* what the user names counts unseen */
        if (n == 0 || access(path, F_OK) == 0) {
            strcpy(g_data_dir, dir);
            return g_data_dir;
        }
    }
    return NULL;
}

static bool has_map(const char *rom)
{
    char map[PATH_MAX];
    struct stat st;
    int len = snprintf(map, sizeof(map), "%s.map", rom);

    return (size_t)len < sizeof(map) && stat(map, &st) == 0 && S_ISREG(st.st_mode);
}

/* A ROM counts only with its map, which lxa reads, too.  no_map: the first one without.
 * For a linked ROM the map is beside the link or beside the file that it leads to; path is
 * the one of the two that has it. */
static bool find_rom_in(const char *dir, const char *name, char *path, char *no_map)
{
    char file[PATH_MAX], real_dir[PATH_MAX], found[PATH_MAX], *base;
    struct stat st;
    int len = snprintf(file, sizeof(file), "%s/%s", dir, name);

    if (!dir[0] || (size_t)len >= sizeof(file) || stat(file, &st) != 0 || !S_ISREG(st.st_mode) || !realpath(file, path))
        return false;
    base = strrchr(file, '/');
    *base++ = '\0';
    if (!realpath(file[0] ? file : "/", real_dir))
        return false;
    len = snprintf(found, sizeof(found), "%s/%s", real_dir, base);
    if ((size_t)len >= sizeof(found))
        return false;
    if (has_map(found)) {
        strcpy(path, found);
        return true;
    }
    if (has_map(path))
        return true;
    if (!no_map[0])
        strcpy(no_map, found);
    return false;
}

bool vfs_find_rom(char *path, char *no_map)
{
    const char *prefix = getenv("LXA_PREFIX"), *home = get_user_home(), *data_dir;
    char dir[PATH_MAX];
    int n;

    no_map[0] = '\0';
    /* what the user names, and the ROM that was built with the program */
    for (n = 0; n <= 2; n++) {
        get_place(n, dir);
        if (find_rom_in(dir, "lxa.rom", path, no_map) ||
            find_rom_in(dir, "../rom/lxa.rom", path, no_map))       /* (in the build directory) */
            return true;
    }
    /* of other installations the one that SYS: comes from: they are made for each other */
    data_dir = get_data_dir();
    if (data_dir && find_rom_in(data_dir, "lxa.rom", path, no_map))
        return true;
    for (; get_place(n, dir); n++)
        if (find_rom_in(dir, "lxa.rom", path, no_map))
            return true;
    return (prefix && find_rom_in(prefix, "lxa.rom", path, no_map)) ||
           (home && find_rom_in(home, ".lxa/lxa.rom", path, no_map));
}

void vfs_init(void) {
    /* Check for LXA_PREFIX environment variable first */
    const char *prefix = getenv("LXA_PREFIX");
    if (prefix) {
        strncpy(g_lxa_home, prefix, PATH_MAX - 1);
        g_lxa_home[PATH_MAX - 1] = '\0';
        DPRINTF(LOG_INFO, "vfs: Using LXA_PREFIX=%s\n", g_lxa_home);
    } else {
        /* Fall back to ~/.lxa */
        const char *home = get_user_home();
        if (home) {
            snprintf(g_lxa_home, sizeof(g_lxa_home), "%s/.lxa", home);
        }
    }
}

/* the drive names, oldest first (Phase 237c: dos DosList) */
int vfs_drive_list(const char **names, int max_count)
{
    int n = 0, i;
    for (drive_map_t *m = g_drive_maps; m; m = m->next)
        n++;
    if (n > max_count)
        n = max_count;
    i = n;
    for (drive_map_t *m = g_drive_maps; m && i > 0; m = m->next)
        names[--i] = m->amiga_name;
    return n;
}

bool vfs_add_drive(const char *amiga_name, const char *linux_path) {
    drive_map_t *map;
    char normalized_path[PATH_MAX];

    /* Device names are unique: re-adding a drive replaces its mapping
     * (e.g. a test pointing HOME: at a private directory). */
    for (map = g_drive_maps; map; map = map->next) {
        if (strcasecmp(map->amiga_name, amiga_name) == 0) {
            if (!normalize_host_path(linux_path, normalized_path, sizeof(normalized_path)))
                return false;
            free(map->linux_path);
            map->linux_path = strdup(normalized_path);
            DPRINTF(LOG_DEBUG, "vfs: remapped %s: to %s\n", amiga_name, map->linux_path);
            return true;
        }
    }

    map = malloc(sizeof(drive_map_t));
    if (!map) return false;

    map->amiga_name = strdup(amiga_name);

    if (!normalize_host_path(linux_path, normalized_path, sizeof(normalized_path))) {
        free(map->amiga_name);
        free(map);
        return false;
    }

    map->linux_path = strdup(normalized_path);
    
    map->next = g_drive_maps;
    g_drive_maps = map;

    DPRINTF(LOG_DEBUG, "vfs: mapped %s: to %s\n", amiga_name, map->linux_path);
    return true;
}

bool vfs_remove_drive(const char *amiga_name)
{
    for (drive_map_t **link = &g_drive_maps; *link; link = &(*link)->next) {
        drive_map_t *map = *link;

        if (strcasecmp(map->amiga_name, amiga_name) == 0) {
            *link = map->next;
            free(map->amiga_name);
            free(map->linux_path);
            free(map);
            return true;
        }
    }
    return false;
}

const char *vfs_get_drive_path(const char *amiga_name)
{
    drive_map_t *map = g_drive_maps;

    while (map)
    {
        if (strcasecmp(map->amiga_name, amiga_name) == 0)
            return map->linux_path;

        map = map->next;
    }

    return NULL;
}

/* On AmigaOS "." and ".." are names like any other (probe dos/dotnames); on
 * the host they are not, so there such an object has another one. */
static const char *host_component(const char *name)
{
    return !strcmp(name, ".") ? "%2E" : !strcmp(name, "..") ? "%2E%2E" : name;
}

const char *vfs_amiga_component(const char *host_name)
{
    return !strcmp(host_name, "%2E") ? "." : !strcmp(host_name, "%2E%2E") ? ".." : host_name;
}

/* dir/name, also in the root directory of the host */
static bool join(const char *dir, const char *name, char *path, size_t maxlen)
{
    int n = snprintf(path, maxlen, "%s/%s", strcmp(dir, "/") ? dir : "", name);

    return n > 0 && (size_t)n < maxlen;
}

/* path becomes its parent directory */
static bool go_up(char *path)
{
    char *slash = strrchr(path, '/');

    if (!slash || !slash[1])
        return false;
    slash[slash == path] = '\0';
    return true;
}

bool vfs_host_child(const char *dir, const char *name, char *path, size_t maxlen)
{
    return !strchr(name, '/') && join(dir, host_component(name), path, maxlen);
}

static bool resolve_case(const char *base, const char *component, char *resolved, size_t maxlen) {
    struct stat st;
    DIR *dir = opendir(base);
    /* a directory that may be searched but not listed: the exact name only */
    if (!dir)
        return errno == EACCES && vfs_host_child(base, component, resolved, maxlen) && lstat(resolved, &st) == 0;

    struct dirent *de;
    bool found = false;
    component = host_component(component);
    while ((de = readdir(dir)) != NULL) {
        if (strcasecmp(de->d_name, component) == 0) {
            found = join(base, de->d_name, resolved, maxlen);
            break;
        }
    }
    closedir(dir);
    return found;
}

/* length of root if path is it or lies below it, otherwise 0 */
static size_t root_match(const char *path, const char *root)
{
    size_t len = strlen(root);

    if (strncmp(path, root, len) != 0)
        return 0;
    return path[len] == '\0' || path[len] == '/' || !strcmp(root, "/") ? len : 0;
}

/* The root of the volume in which an assign's directory lies: its parent
 * directories up to there can be reached through it (probe dos/dotnames).
 * One outside every volume is a volume of its own. */
static const char *root_of_volume(const char *dir)
{
    const char *best = dir;
    size_t best_len = 0, len;
    assign_entry_t *sys = find_assign("SYS");

    for (drive_map_t *d = g_drive_maps; d; d = d->next)
        if (d->linux_path && (len = root_match(dir, d->linux_path)) > best_len) {
            best = d->linux_path;
            best_len = len;
        }
    for (assign_path_t *p = sys ? sys->paths : NULL; p; p = p->next)
        if (p->linux_path && (len = root_match(dir, p->linux_path)) > best_len) {
            best = p->linux_path;
            best_len = len;
        }
    return best;
}

/* The root of the volume an object is in, or the directory of the outermost
 * assign; NULL outside of both. */
static const char *limit_of(const char *path)
{
    const char *volume = root_of_volume(path);
    size_t best = 0, len;

    if (volume != path)
        return volume;
    for (assign_entry_t *a = g_assigns; a; a = a->next)
        for (assign_path_t *p = a->paths; p; p = p->next)
            if (p->linux_path && (len = root_match(path, p->linux_path)) > 0 && (!best || len < best)) {
                best = len;
                volume = p->linux_path;
            }
    return best ? volume : NULL;
}

bool vfs_same_volume(const char *path_a, const char *path_b)
{
    const char *a = limit_of(path_a), *b = limit_of(path_b);
    assign_entry_t *sys = find_assign("SYS");
    int in_sys = 0;

    if (!a || !b)
        return false;
    /* SYS: may be made of several directories */
    for (assign_path_t *p = sys ? sys->paths : NULL; p; p = p->next)
        in_sys |= (strcmp(p->linux_path, a) ? 0 : 1) | (strcmp(p->linux_path, b) ? 0 : 2);
    return !strcmp(a, b) || in_sys == 3;
}

/* Where an absolute host path leads: every link is followed, what does not
 * exist counts by its name (a program may create it).  *climbed: it leads out
 * of the volumes, and a ".." that stands after a name in a link took part in
 * that.  Such a link cannot be trusted: a program may have made what has that
 * name, "b/../../f" leads elsewhere once b is another drawer or a link.  The
 * ".." at the start of a link depend on nothing but the place of the link. */
static bool leads_to(const char *path, char *out, int *links, bool *climbed)
{
    char rest[2 * PATH_MAX], next[2 * PATH_MAX], text[PATH_MAX];
    char *p = rest;
    bool up = false;

    if (snprintf(rest, sizeof(rest), "%s", path) >= (int)sizeof(rest))
        return false;
    strcpy(out, "/");
    while (*(p += strspn(p, "/"))) {
        size_t len = strcspn(p, "/"), at = strlen(out);
        char *comp = p, *t;
        ssize_t n;

        p += len;
        if (len == 1 && comp[0] == '.')
            continue;
        if (len == 2 && comp[0] == '.' && comp[1] == '.') {
            go_up(out);
            up = up || !limit_of(out);
            continue;
        }
        if (at + len + 2 > PATH_MAX)
            return false;
        sprintf(out + at, "%s%.*s", at > 1 ? "/" : "", (int)len, comp);
        n = readlink(out, text, sizeof(text) - 1);
        if (n <= 0)
            continue;
        text[n] = '\0';
        if (++*links > 40)
            return false;
        go_up(out);
        if (text[0] == '/')
            strcpy(out, "/");
        for (t = text + strspn(text, "/"); *t == '.'; t += strspn(t, "/")) {
            size_t dots = strcspn(t, "/");

            if (dots > 2 || t[dots - 1] != '.')
                break;
            if (dots == 2)
                go_up(out);
            t += dots;
        }
        if (snprintf(next, sizeof(next), "%s/%s", t, p) >= (int)sizeof(next))
            return false;
        strcpy(rest, next);
        p = rest;
    }
    if (climbed)
        *climbed = up && !limit_of(out);
    return true;
}

/* a host path without links except for its last component */
static bool real_name(const char *path, char *out)
{
    char dir[PATH_MAX], real[PATH_MAX];
    const char *name = strrchr(path, '/');
    int links = 0;

    if (!name || !name[1] || strlen(path) >= sizeof(dir))
        return false;
    strcpy(dir, path);
    return go_up(dir) && leads_to(dir, real, &links, NULL) && join(real, name + 1, out, PATH_MAX);
}

bool vfs_link_misled(const char *path)
{
    char out[PATH_MAX];
    int links = 0;
    bool climbed = false;
    struct stat st;

    if (stat(path, &st) != 0 && errno == ELOOP)
        return false;       /* it leads nowhere, and has its own error */
    return !leads_to(path, out, &links, &climbed) || climbed;
}

bool vfs_holds_root(const char *path)
{
    char real[PATH_MAX];

    if (!strcmp(path, "/"))
        return true;
    if (!real_name(path, real))
        return false;
    for (drive_map_t *d = g_drive_maps; d; d = d->next)
        if (d->linux_path && root_match(d->linux_path, real))
            return true;
    for (assign_entry_t *a = g_assigns; a; a = a->next)
        for (assign_path_t *p = a->paths; p; p = p->next)
            if (p->linux_path && root_match(p->linux_path, real) &&
                (!strcasecmp(a->name, "SYS") || root_of_volume(p->linux_path) == p->linux_path))
                return true;
    return g_progdir[0] && root_match(g_progdir, real) && root_of_volume(g_progdir) == g_progdir;
}

bool vfs_assign_holds(const char *path)
{
    char real[PATH_MAX];

    if (!real_name(path, real))
        return false;
    for (assign_entry_t *a = g_assigns; a; a = a->next)
        for (assign_path_t *p = a->type == ASSIGN_LOCK ? a->paths : NULL; p; p = p->next)
            if (p->linux_path && !strcmp(p->linux_path, real))
                return true;
    return false;
}

/* what vfs_may_move() asks of every link in the directory that moves */
static struct {
    char from[PATH_MAX], to[PATH_MAX];
    size_t skip;        /* length of the path nftw() was given */
} g_move;

static int link_may_move(const char *path, const struct stat *st, int type, struct FTW *ftw)
{
    char text[PATH_MAX], dir[PATH_MAX], a[2 * PATH_MAX], b[2 * PATH_MAX], before[PATH_MAX], after[PATH_MAX];
    ssize_t n;
    size_t len;
    int links = 0;
    bool known;

    (void)st; (void)ftw;
    if (type == FTW_DNR || type == FTW_NS)      /* it may hold anything */
        return 1;
    if (type != FTW_SL || (n = readlink(path, text, sizeof(text) - 1)) <= 0 || text[0] == '/')
        return 0;
    text[n] = '\0';
    if (snprintf(a, sizeof(a), "%s%s", g_move.from, path + g_move.skip) >= PATH_MAX ||
        snprintf(b, sizeof(b), "%s%s", g_move.to, path + g_move.skip) >= PATH_MAX)
        return 1;
    go_up(a);
    go_up(b);
    snprintf(a + strlen(a), sizeof(a) - strlen(a), "/%s", text);
    snprintf(b + strlen(b), sizeof(b) - strlen(b), "/%s", text);
    known = leads_to(a, before, &links, NULL);
    links = 0;
    if (!leads_to(b, after, &links, NULL) || limit_of(after))
        return 0;
    if (known && (len = root_match(before, g_move.from))) {     /* inside of what moves */
        if (snprintf(dir, sizeof(dir), "%s%s", g_move.to, before + len) >= (int)sizeof(dir))
            return 1;
        strcpy(before, dir);
    }
    return !known || strcmp(before, after) != 0;
}

bool vfs_may_move(const char *from, const char *to)
{
    char a[PATH_MAX], b[PATH_MAX];

    if (!real_name(from, g_move.from) || !real_name(to, g_move.to))
        return false;
    strcpy(a, g_move.from);
    strcpy(b, g_move.to);
    go_up(a);
    go_up(b);
    g_move.skip = strlen(g_move.from);
    return !strcmp(a, b) || nftw(g_move.from, link_may_move, 16, FTW_PHYS) == 0;
}

bool vfs_renamed_path(const char *path, const char *from, const char *to, char *out, size_t maxlen)
{
    size_t len = root_match(path, from);
    int n = len ? snprintf(out, maxlen, "%s%s", to, path + len) : -1;

    return n > 0 && (size_t)n < maxlen;
}

bool vfs_real_name(const char *path, char *real, size_t maxlen)
{
    char out[PATH_MAX];

    return real_name(path, out) && snprintf(real, maxlen, "%s", out) < (int)maxlen;
}

void vfs_renamed(const char *from, const char *to)
{
    char path[PATH_MAX];

    for (assign_entry_t *a = g_assigns; a; a = a->next)
        for (assign_path_t *p = a->type == ASSIGN_LOCK ? a->paths : NULL; p; p = p->next)
            if (p->linux_path && vfs_renamed_path(p->linux_path, from, to, path, sizeof(path))) {
                free(p->linux_path);
                p->linux_path = strdup(path);
            }
    if (vfs_renamed_path(g_progdir, from, to, path, sizeof(path)))
        strcpy(g_progdir, path);
}

/* The Amiga name of a soft link stands in a file beside it.  That is a file
 * the program could replace by a link, so no link is followed here. */
static int open_link_name(const char *link, int flags)
{
    char file[PATH_MAX];

    if (snprintf(file, sizeof(file), "%s" LINK_NAME_SUFFIX, link) >= (int)sizeof(file))
        return -1;
    if (flags & O_CREAT)
        unlink(file);
    return open(file, flags | O_NOFOLLOW | O_CLOEXEC, 0644);
}

bool vfs_read_link_name(const char *link, char *name, size_t maxlen)
{
    int fd = open_link_name(link, O_RDONLY);
    ssize_t n = fd < 0 ? -1 : read(fd, name, maxlen - 1);

    if (fd >= 0)
        close(fd);
    while (n > 0 && (name[n - 1] == '\n' || name[n - 1] == '\r'))
        n--;
    if (n > 0)
        name[n] = '\0';
    return n > 0;
}

void vfs_write_link_name(const char *link, const char *name)
{
    int fd = open_link_name(link, O_WRONLY | O_CREAT | O_EXCL);

    if (fd < 0)
        return;
    if (write(fd, name, strlen(name)) < 0)
        DPRINTF(LOG_DEBUG, "vfs: no name for the link %s\n", link);
    close(fd);
}

/* The object a link leads to, for a link that is dead for the host.  A soft
 * link a program made is a name, looked up when it is used: what it means may
 * have been created since, with other upper and lower case.  False: nothing. */
static bool resolve(const char *amiga_path, char *linux_path, size_t maxlen, bool follow, int depth);

static bool revive_link(const char *link, char *linux_path, size_t maxlen, int depth)
{
    char name[PATH_MAX];
    struct stat st;

    return depth < 15 && vfs_read_link_name(link, name, sizeof(name)) && strchr(name, ':') && resolve(name, linux_path, maxlen, true, depth + 1) && stat(linux_path, &st) == 0;
}

/* The host path of a path relative to the directory root.  An empty
 * component ("/", "a//b") is the parent directory; volume (root or a
 * directory above it) is never left.  True also when only the last component
 * does not exist: the caller may create it.  False: no such path; errno is
 * ENOENT, or ENOTDIR if a file is used as a directory.
 */
static bool resolve_path_from_root(const char *root, const char *volume, const char *relative_path,
                                   char *linux_path, size_t maxlen, bool follow, int depth)
{
    char work_path[PATH_MAX], next_step[PATH_MAX], comp[PATH_MAX];
    const char *p = relative_path;

    errno = ENOENT;
    if (strlen(root) >= sizeof(work_path))
        return false;
    strcpy(work_path, root);

    while (*p) {
        size_t len = strcspn(p, "/");

        if (len >= sizeof(comp))
            return false;
        memcpy(comp, p, len);
        comp[len] = '\0';
        p += len;
        if (*p)
            p++;

        if (!len) {
            struct stat st;

            if (strlen(work_path) <= strlen(volume))
                return false;
            if (stat(work_path, &st) != 0) {
                errno = ENOENT;
                return false;
            }
            go_up(work_path);
        } else if (resolve_case(work_path, comp, next_step, sizeof(next_step))) {
            struct stat st;

            strcpy(work_path, next_step);
            if ((*p || follow) && lstat(work_path, &st) == 0 && S_ISLNK(st.st_mode)) {
                if (stat(work_path, &st) != 0 && revive_link(work_path, next_step, sizeof(next_step), depth)) {
                    strcpy(work_path, next_step);
                    volume = root_of_volume(work_path);
                } else if (vfs_link_misled(work_path)) {
                    errno = ENOENT;
                    return false;
                }
            }
        } else {
            struct stat st;
            bool file = stat(work_path, &st) == 0 && !S_ISDIR(st.st_mode);

            errno = file ? ENOTDIR : ENOENT;
            if (*p || !vfs_host_child(work_path, comp, next_step, sizeof(next_step)))
                return false;
            strcpy(work_path, next_step);
        }
    }

    errno = ENOENT;
    if (strlen(work_path) >= maxlen)
        return false;
    strcpy(linux_path, work_path);
    return true;
}

static bool resolve_path_with_duplicate_root_component(const char *root,
                                                       const char *relative_path,
                                                       char *linux_path,
                                                       size_t maxlen, bool follow, int depth)
{
    const char *root_leaf;
    size_t root_leaf_len;

    if (!root || !relative_path || root[0] != '/') {
        return false;
    }

    root_leaf = strrchr(root, '/');
    if (!root_leaf || root_leaf[1] == '\0') {
        return false;
    }

    root_leaf++;
    root_leaf_len = strlen(root_leaf);

    if (strncasecmp(relative_path, root_leaf, root_leaf_len) != 0) {
        return false;
    }

    if (relative_path[root_leaf_len] != '\0' && relative_path[root_leaf_len] != '/') {
        return false;
    }

    if (relative_path[root_leaf_len] == '\0') {
        strncpy(linux_path, root, maxlen);
        linux_path[maxlen - 1] = '\0';
        return true;
    }

    return resolve_path_from_root(root, root, relative_path + root_leaf_len + 1, linux_path, maxlen, follow, depth);
}

/* SYS: is a volume, whatever it is made of */
static const char *volume_of_assign(const assign_entry_t *assign, const char *dir)
{
    return strcasecmp(assign->name, "SYS") ? root_of_volume(dir) : dir;
}

/* every source of lxa's libraries and devices has it */
bool vfs_is_lxas(const void *code, size_t size)
{
    static const char line[] = "by G. Bartsch. Licensed under the MIT License";

    return memmem(code, size, line, sizeof(line) - 1) != NULL;
}

/* Do the drawers of LIBS: behind the program's have a library of lxa's own of
 * this name?  Then a program that brings another one gets lxa's: 3.1 knows no
 * drawers of programs, and many disks could be booted and have 1.3's. */
static bool is_own_library(const assign_path_t *behind, const char *name)
{
    char path[PATH_MAX];
    struct stat st;
    char *code;
    FILE *f;
    bool own = false;

    while (behind && (behind->of_program || !resolve_path_from_root(behind->linux_path, behind->linux_path, name, path,
                                                                    sizeof(path), true, 0) ||
                      stat(path, &st) != 0))
        behind = behind->next;
    if (!behind || !S_ISREG(st.st_mode) || !(f = fopen(path, "rb")))
        return false;
    if ((code = malloc(st.st_size + 1)))
        own = vfs_is_lxas(code, fread(code, 1, st.st_size, f));
    free(code);
    fclose(f);
    return own;
}

static bool resolve(const char *amiga_path, char *linux_path, size_t maxlen, bool follow, int depth)
{
    /* Phase 235: LXA_OVERRIDE - LIBS:<name>.library from the user's WB 3.1 */
    if (!strncasecmp(amiga_path, "LIBS:", 5) && lxa_override_lookup(amiga_path + 5, linux_path, maxlen))
        return true;

    if (!strncasecmp(amiga_path, "NIL:", 4)) {
        strncpy(linux_path, "/dev/null", maxlen);
        return true;
    }

    const char *p = amiga_path;
    const char *colon = strchr(amiga_path, ':');
    const char *root = NULL, *volume = NULL;
    assign_entry_t *assign = NULL;

    errno = ENOENT;
    if (colon) {
        size_t name_len = colon - amiga_path;
        char drive_name[name_len + 32];
        strncpy(drive_name, amiga_path, name_len);
        drive_name[name_len] = '\0';

        /* a volume name ("Ram Disk:", "System:") stands for its device,
         * unless an assign of that name exists */
        if (!find_assign(drive_name)) {
            const char *dev = vfs_device_of_volume(drive_name);
            if (dev)
                snprintf(drive_name, sizeof(drive_name), "%s", dev);
        }

        /* Phase 7: Check assigns first (they take precedence over drives) */
        assign = find_assign(drive_name);
        if (assign && assign->paths) {
            /*
             * Multi-assign support: Try each path in the assign until we find
             * a file that exists. This is important for programs that expect
             * their local directories to be added to standard assigns.
             */
            p = colon + 1;
            
            /* For multi-assigns, try each path */
            for (assign_path_t *ap = assign->paths; ap; ap = ap->next) {
                char candidate[PATH_MAX];
                if (resolve_path_from_root(ap->linux_path, volume_of_assign(assign, ap->linux_path), p,
                                           candidate, sizeof(candidate), follow, depth)) {
                    struct stat st;
                    if (stat(candidate, &st) == 0) {
                        if (ap->of_program && S_ISREG(st.st_mode) && !strcasecmp(drive_name, "LIBS") &&
                            is_own_library(ap->next, p))
                            continue;
                        /* File exists in this assign path */
                        strncpy(linux_path, candidate, maxlen);
                        linux_path[maxlen - 1] = '\0';
                        DPRINTF(LOG_DEBUG, "vfs: resolved multi-assign %s:%s -> %s\n", 
                                drive_name, p, linux_path);
                        return true;
                    }
                }
            }
            
            /* If file not found in any path, use the first path (for file creation) */
            root = assign->paths->linux_path;
            volume = volume_of_assign(assign, root);
            DPRINTF(LOG_DEBUG, "vfs: resolved assign %s: -> %s (default)\n", drive_name, root);
        }

        /* Then check drives */
        if (!root) {
            drive_map_t *map = g_drive_maps;
            while (map) {
                if (strcasecmp(map->amiga_name, drive_name) == 0) {
                    root = map->linux_path;
                    break;
                }
                map = map->next;
            }
        }
        if (!root) {
            // Drive not found in VFS mappings - this is not an error
            // Just return false so the caller can use fallback logic
            return false;
        }
        p = colon + 1;
    } else {
        // No colon means it's a relative path or a plain path
        // For backward compatibility, if no drives are configured,
        // return false to use fallback logic
        if (!g_drive_maps) {
            return false;
        }
        
        // Try to find SYS: drive
        drive_map_t *map = g_drive_maps;
        while (map) {
            if (strcasecmp(map->amiga_name, "SYS") == 0) {
                root = map->linux_path;
                break;
            }
            map = map->next;
        }
        if (!root) return false;
    }

    if (resolve_path_from_root(root, volume ? volume : root, p, linux_path, maxlen, follow, depth)) {
        return true;
    }

    int why = errno;
    if (resolve_path_with_duplicate_root_component(root, p, linux_path, maxlen, follow, depth))
        return true;
    errno = why;
    return false;
}

bool vfs_resolve_path(const char *amiga_path, char *linux_path, size_t maxlen)
{
    return resolve(amiga_path, linux_path, maxlen, true, 0);
}

bool vfs_resolve_name(const char *amiga_path, char *linux_path, size_t maxlen)
{
    return resolve(amiga_path, linux_path, maxlen, false, 0);
}

/* The parent of an object in a volume (or an assign's directory outside
 * every volume); false for its root. */
bool vfs_parent(const char *linux_path, char *parent, size_t maxlen)
{
    const char *limit = limit_of(linux_path);

    if (!limit || strlen(linux_path) <= strlen(limit) || strlen(linux_path) >= maxlen)
        return false;
    strcpy(parent, linux_path);
    return go_up(parent);
}

const char *vfs_get_home_dir(void)
{
    return g_lxa_home[0] ? g_lxa_home : NULL;
}

/* a drive's directory on the host, whether it exists or not */
static const char *drive_dir(const char *name)
{
    for (drive_map_t *map = g_drive_maps; map; map = map->next)
        if (strcasecmp(map->amiga_name, name) == 0)
            return map->linux_path;
    return NULL;
}

static bool has_drive(const char *name)
{
    return drive_dir(name) != NULL;
}

static bool is_directory(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

bool vfs_has_sys_drive(void)
{
    return has_drive("SYS");
}

/* what went wrong first while files were being set up (an errno value) */
static int g_setup_error;

static bool setup_failed(const char *what, const char *path)
{
    if (!g_setup_error)
        g_setup_error = errno ? errno : EIO;
    DPRINTF(LOG_ERROR, "vfs: %s %s: %s\n", what, path, strerror(errno));
    return false;
}

/* Create a directory if it doesn't exist */
static bool ensure_dir(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0) {
        if (S_ISDIR(st.st_mode))
            return true;
        errno = ENOTDIR;
        return setup_failed("no directory:", path);
    }
    if (mkdir(path, 0755) == 0 || errno == EEXIST) {
        DPRINTF(LOG_INFO, "vfs: created directory %s\n", path);
        return true;
    }
    return setup_failed("failed to create directory", path);
}

/* Write a text file if it doesn't exist */
static bool write_file_if_missing(const char *path, const char *content)
{
    struct stat st;
    if (stat(path, &st) == 0) {
        /* File already exists */
        return true;
    }
    
    FILE *f = fopen(path, "w");
    if (!f)
        return setup_failed("failed to create", path);
    
    bool ok = fputs(content, f) >= 0;
    if (fclose(f) != 0 || !ok)
        return setup_failed("failed to write", path);
    DPRINTF(LOG_INFO, "vfs: created %s\n", path);
    return true;
}

/* AmigaDOS finds a file whatever the case of its name */
static bool has_name(const char *dir_path, const char *name)
{
    DIR *dir = opendir(dir_path);
    struct dirent *entry = NULL;

    if (!dir)
        return false;
    while ((entry = readdir(dir)) != NULL && strcasecmp(entry->d_name, name) != 0)
        ;
    closedir(dir);
    return entry != NULL;
}

/* The fraction of a second in the time stamp of the system files lxa has
 * installed: a file with another one was changed, or put there, by the user
 * (or by an lxa before Phase 276). */
#define INSTALLED_NSEC 276276276

static bool copy_file(const char *src_path, const char *dst_path)
{
    char buf[8192];
    size_t n;
    bool ok = true;
    FILE *src = fopen(src_path, "rb");
    if (!src) {
        DPRINTF(LOG_DEBUG, "vfs: source file not found: %s\n", src_path);
        return false;
    }
    
    FILE *dst = fopen(dst_path, "wb");
    if (!dst) {
        setup_failed("failed to create", dst_path);
        fclose(src);
        return false;
    }
    
    while (ok && (n = fread(buf, 1, sizeof(buf), src)) > 0)
        ok = fwrite(buf, 1, n, dst) == n;
    ok = !ferror(src) && ok;
    fclose(src);
    if (fclose(dst) != 0 || !ok) {
        setup_failed("failed to write", dst_path);
        unlink(dst_path);
        return false;
    }
    return true;
}

static bool same_content(const char *path_a, const char *path_b)
{
    char a[4096], b[4096];
    size_t n = 0;
    FILE *fa = fopen(path_a, "rb"), *fb = fopen(path_b, "rb");
    bool same = fa && fb;

    while (same && (n = fread(a, 1, sizeof(a), fa)) > 0)
        same = fread(b, 1, n, fb) == n && memcmp(a, b, n) == 0;
    same = same && fgetc(fb) == EOF && !ferror(fa) && !ferror(fb);
    if (fa)
        fclose(fa);
    if (fb)
        fclose(fb);
    return same;
}

static int  g_kept;                 /* files of the user's that were replaced */
static char g_kept_first[PATH_MAX];

/* Before `path` (below the lxa home) is replaced by src_path: what the user
 * may have changed goes to the drawer `replaced`, under the name `kept` (empty:
 * there was no need).  False when that is not possible; then it stays where it
 * is. */
static bool keep_user_file(const char *src_path, const char *path, char kept[PATH_MAX])
{
    struct stat st;
    size_t home_len = strlen(g_lxa_home);
    int n;

    kept[0] = 0;
    if (lstat(path, &st) != 0 || !S_ISREG(st.st_mode) ||
#ifdef __APPLE__
        st.st_mtimespec.tv_nsec == INSTALLED_NSEC ||
#else
        st.st_mtim.tv_nsec == INSTALLED_NSEC ||
#endif
        same_content(src_path, path))
        return true;

    n = snprintf(kept, PATH_MAX, "%s/replaced%s", g_lxa_home, path + home_len);
    if (n < 0 || (size_t)n >= PATH_MAX - 12)
        return false;
    for (char *p = kept + home_len + 1; (p = strchr(p, '/')); p++) {
        *p = 0;
        bool ok = ensure_dir(kept);
        *p = '/';
        if (!ok)
            return false;
    }
    for (int i = 1; link(path, kept) != 0; i++) {
        if (errno != EEXIST) {          /* a file system without links */
            if (access(kept, F_OK) != 0 && copy_file(path, kept))
                break;
            return setup_failed("failed to keep", path);
        }
        snprintf(kept + n, PATH_MAX - (size_t)n, ".%d", i);
    }
    return true;
}

/* `kept` is all there is of a file now, or there was no need for it */
static void count_kept(const char *kept)
{
    if (*kept && g_kept++ == 0)
        snprintf(g_kept_first, sizeof(g_kept_first), "%s", kept);
}

/* Install a system file.  It is there completely or not at all: another lxa
 * may be loading the old one, or the disk is full. */
static bool install_file(const char *src_path, const char *dst_path)
{
    char tmp_path[PATH_MAX], kept[PATH_MAX];
    const char *slash = strrchr(dst_path, '/');
    int n = snprintf(tmp_path, sizeof(tmp_path), "%.*s/.%s.%d", (int)(slash - dst_path), dst_path, slash + 1,
                     (int)getpid());

    if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
        errno = ENAMETOOLONG;
        return setup_failed("failed to create", dst_path);
    }
    if (!copy_file(src_path, tmp_path))
        return false;

    struct timespec now[2];
    clock_gettime(CLOCK_REALTIME, &now[0]);
    now[0].tv_nsec = INSTALLED_NSEC;
    now[1] = now[0];
    /* executable, if it is a command; some file systems cannot do either */
    if (chmod(tmp_path, 0755) != 0 || utimensat(AT_FDCWD, tmp_path, now, 0) != 0)
        DPRINTF(LOG_DEBUG, "vfs: no mode or time for %s: %s\n", dst_path, strerror(errno));
    if (!keep_user_file(src_path, dst_path, kept)) {
        unlink(tmp_path);
        return false;
    }
    if (rename(tmp_path, dst_path) != 0) {
        setup_failed("failed to install", dst_path);
        unlink(tmp_path);
        if (*kept)
            unlink(kept);
        return false;
    }
    count_kept(kept);
    DPRINTF(LOG_INFO, "vfs: installed %s\n", dst_path);
    return true;
}

/* Check if source file is different from destination (needs update) */
static bool needs_update(const char *src_path, const char *dst_path)
{
    struct stat src_st, dst_st;
    
    if (stat(src_path, &src_st) != 0) {
        return false; /* Source doesn't exist */
    }
    
    if (stat(dst_path, &dst_st) != 0) {
        return true; /* Destination doesn't exist */
    }
    
    /* Update if size differs or source is newer */
    if (src_st.st_size != dst_st.st_size) {
        return true;
    }
    
    if (src_st.st_mtime > dst_st.st_mtime) {
        return true;
    }
    
    return false;
}

/* Copy system template files from installation directory */
static bool copy_system_template(const char *data_dir, const char *system_dir)
{
    (void)system_dir; /* unused parameter */
    
    if (!data_dir) return false;
    
    char src_path[PATH_MAX];
    char dst_path[PATH_MAX];
    int n;
    
    /* NOTE: We don't copy config.ini from the template because we need
     * to generate our own with SYS drive properly configured to point
     * to ~/.lxa/System. The template config.ini has SYS commented out. */
    
    /* Copy system files from template System directory */
    n = snprintf(src_path, sizeof(src_path), "%s/System", data_dir);
    if (n < 0 || (size_t)n >= sizeof(src_path)) return false;
    
    /* Try to copy C/ commands */
    DIR *dir = opendir(src_path);
    if (!dir) {
        DPRINTF(LOG_DEBUG, "vfs: system template not found at %s\n", src_path);
        return false;
    }
    
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        
        /* Copy subdirectories (C, S, Libs, Devs, T) */
        n = snprintf(src_path, sizeof(src_path), "%s/System/%s", data_dir, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(src_path)) continue;
        n = snprintf(dst_path, sizeof(dst_path), "%s/System/%s", g_lxa_home, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(dst_path)) continue;
        
        struct stat st;
        if (stat(src_path, &st) == 0 && S_ISDIR(st.st_mode)) {
            /* Create destination directory */
            ensure_dir(dst_path);
            
            /* Copy files in this directory */
            DIR *subdir = opendir(src_path);
            if (subdir) {
                struct dirent *subentry;
                while ((subentry = readdir(subdir)) != NULL) {
                    if (subentry->d_name[0] == '.') continue;
                    
                    char src_file[PATH_MAX];
                    char dst_file[PATH_MAX];
                    n = snprintf(src_file, sizeof(src_file), "%s/%s", src_path, subentry->d_name);
                    if (n < 0 || (size_t)n >= sizeof(src_file)) continue;
                    n = snprintf(dst_file, sizeof(dst_file), "%s/%s", dst_path, subentry->d_name);
                    if (n < 0 || (size_t)n >= sizeof(dst_file)) continue;
                    
                    struct stat fst;
                    if (stat(src_file, &fst) == 0 && S_ISREG(fst.st_mode)) {
                        install_file(src_file, dst_file);
                    }
                }
                closedir(subdir);
            }
        }
    }
    
    closedir(dir);
    return true;
}

/* Helper to safely create paths under g_lxa_home */
static bool make_path(char *buf, size_t buflen, const char *subpath)
{
    size_t home_len = strlen(g_lxa_home);
    size_t sub_len = strlen(subpath);
    
    if (home_len + sub_len + 1 >= buflen) {
        DPRINTF(LOG_ERROR, "vfs: path too long: %s%s\n", g_lxa_home, subpath);
        return false;
    }
    
    memcpy(buf, g_lxa_home, home_len);
    memcpy(buf + home_len, subpath, sub_len + 1);
    return true;
}

void vfs_setup_dynamic_drives(void)
{
    /* Set up HOME: drive pointing to user's home directory */
    const char *home = get_user_home();
    if (home) {
        vfs_add_drive("HOME", home);
        DPRINTF(LOG_INFO, "vfs: HOME: -> %s\n", home);
    }

    /* Set up CWD: drive pointing to current working directory */
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) != NULL) {
        vfs_add_drive("CWD", cwd);
        DPRINTF(LOG_INFO, "vfs: CWD: -> %s\n", cwd);
    }
}

/*
 * A standard assign whose drawer the system directory lacks still exists
 * on AmigaOS (FONTS:, ENV:, ...): it points to an empty drawer of this
 * run (Phase 237e: since Lock() of a missing volume brings up the "Please
 * insert volume" requester, a missing FONTS: stopped Typeface's Preview).
 */
static char g_std_root[PATH_MAX];

/* Is something mounted there?  A bind mount from the same file system has the
 * same device number: only the kernel knows it (5.8 and later). */
static bool is_mount(int parent, const char *name)
{
#ifdef STATX_ATTR_MOUNT_ROOT
    struct statx sx;

    return statx(parent, name, AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT, 0, &sx) == 0 &&
           (sx.stx_attributes & STATX_ATTR_MOUNT_ROOT);
#else
    (void)parent;
    (void)name;
    return false;
#endif
}

/* Removes a directory with all that is in it.  Links are removed, never
 * followed; what is mounted there stays. */
static void remove_tree(int parent, const char *name, dev_t dev)
{
    struct stat st;
    int fd;
    DIR *d;
    struct dirent *e;

    if (fstatat(parent, name, &st, AT_SYMLINK_NOFOLLOW) != 0 || st.st_dev != dev || is_mount(parent, name))
        return;
    if (!S_ISDIR(st.st_mode)) {
        unlinkat(parent, name, 0);
        return;
    }
    if ((st.st_mode & S_IRWXU) != S_IRWXU)      /* C:Protect */
        fchmodat(parent, name, 0700, 0);
    fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    d = fd >= 0 ? fdopendir(fd) : NULL;
    if (d) {
        while ((e = readdir(d)) != NULL)
            if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0)
                remove_tree(fd, e->d_name, dev);
        closedir(d);
    }
    else if (fd >= 0)
        close(fd);
    unlinkat(parent, name, AT_REMOVEDIR);
}

/* RAM: and T: are empty after switching off.  Of the other drawers only empty
 * ones go: a font or a setting that a program saved there stays. */
static void std_root_remove(void)
{
    int fd;
    struct stat st;

    if (!g_std_root[0])
        return;
    fd = open(g_std_root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd >= 0) {
        DIR *d = opendir(g_std_root);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) != NULL)
                if (e->d_name[0] != '.')
                    unlinkat(fd, e->d_name, AT_REMOVEDIR);
            closedir(d);
        }
        if (fstat(fd, &st) == 0) {
            remove_tree(fd, "RAM", st.st_dev);
            remove_tree(fd, "T", st.st_dev);
        }
        close(fd);
    }
    rmdir(g_std_root);
    g_std_root[0] = 0;
}

static bool std_empty_dir(const char *subdir, char *out, size_t outlen)
{
    static bool registered;

    if (!g_std_root[0]) {
        const char *tmp = getenv("TMPDIR");
        snprintf(g_std_root, sizeof(g_std_root), "%s/lxa-sys-XXXXXX", tmp && *tmp ? tmp : "/tmp");
        if (!mkdtemp(g_std_root)) {
            g_std_root[0] = 0;
            return false;
        }
        if (!registered)
            atexit(std_root_remove);
        registered = true;
    }
    int n = snprintf(out, outlen, "%s/%s", g_std_root, subdir);
    if (n < 0 || (size_t)n >= outlen)
        return false;
    for (char *c = out + strlen(g_std_root) + 1; *c; c++)
        if (*c == '/')
            *c = '-';
    return mkdir(out, 0755) == 0 || errno == EEXIST;
}

/* RAM: exists on every Amiga; unless the configuration names a directory for
 * it, it is one of this run's empty drawers. */
void vfs_setup_ram_drive(void)
{
    char dir[PATH_MAX];

    if (!has_drive("RAM") && std_empty_dir("RAM", dir, sizeof(dir)))
        vfs_add_drive("RAM", dir);
}

void vfs_setup_default_assigns(void)
{
    /*
     * Set up standard AmigaOS assigns pointing to SYS: subdirectories.
     * These are the minimal set of assigns expected by the system.
     *
     * Note: We first resolve the SYS: path, then create assigns pointing
     * to the Linux paths. This avoids needing special handling for
     * "assign to assign" in the VFS layer.
     */
    
    char sys_path[PATH_MAX];
    char subdir_path[PATH_MAX];
    
    /* Get the resolved SYS: path */
    if (!vfs_resolve_path("SYS:", sys_path, sizeof(sys_path))) {
        DPRINTF(LOG_WARNING, "vfs: Cannot resolve SYS: for default assigns\n");
        return;
    }
    
    /* Standard AmigaOS assigns */
    struct {
        const char *name;
        const char *subdir;
    } default_assigns[] = {
        {"C",    "C"},       /* Commands */
        {"S",    "S"},       /* Startup scripts */
        {"REXX", "S"},       /* ARexx programs (Workbench 3.1: Assign REXX: S:) */
        {"L",    "L"},       /* Loaders */
        {"LIBS", "Libs"},    /* Libraries */
        {"DEVS", "Devs"},    /* Devices */
        {"T",    "T"},       /* Temporary files */
        {"ENV",  "Prefs/Env-Archive"},  /* Environment variables */
        {"ENVARC", "Prefs/Env-Archive"}, /* Environment archive */
        {"FONTS", "Fonts"},  /* Fonts */
        {"LOCALE", "Locale"}, /* Catalogs, phrase books */
        {"HELP", "Locale/Help"},
        {"KEYMAPS", "Devs/Keymaps"},
        {"PRINTERS", "Devs/Printers"},
        {NULL, NULL}
    };
    
    for (int i = 0; default_assigns[i].name != NULL; i++) {
        /* The user's own assign or drive of that name comes first (an assign
         * would hide the drive).  A drive without its directory does not: no
         * program could work without T: or LIBS:. */
        const char *drive = drive_dir(default_assigns[i].name);
        if (vfs_assign_exists(default_assigns[i].name) || (drive && is_directory(drive))) {
            DPRINTF(LOG_DEBUG, "vfs: %s: already there, skipping\n", default_assigns[i].name);
            continue;
        }
        if (drive)
            lxa_error("%s: is lxa's own, the drive's directory is not there: %s", default_assigns[i].name, drive);
        
        /* Build path to subdirectory */
        int n = snprintf(subdir_path, sizeof(subdir_path), "%s/%s", sys_path, default_assigns[i].subdir);
        if (n < 0 || (size_t)n >= sizeof(subdir_path)) {
            continue;
        }
        
        /* Check if the directory exists (don't create assigns to non-existent dirs) */
        if (!is_directory(subdir_path)) {
            DPRINTF(LOG_DEBUG, "vfs: %s: subdirectory %s doesn't exist, an empty drawer instead\n",
                    default_assigns[i].name, subdir_path);
            if (!std_empty_dir(default_assigns[i].subdir, subdir_path, sizeof(subdir_path)))
                continue;
        }
        
        /* Create the assign */
        if (vfs_assign_add(default_assigns[i].name, subdir_path, ASSIGN_LOCK)) {
            DPRINTF(LOG_INFO, "vfs: %s: -> %s\n", default_assigns[i].name, subdir_path);
        }
    }
}

/* Update files in a directory from source to destination.  The scripts in S:
 * are the user's to change: one that is there stays. */
static int update_directory_files(const char *src_dir, const char *dst_dir)
{
    int updated_count = 0;
    const char *drawer = strrchr(dst_dir, '/');
    bool scripts = drawer && strcmp(drawer, "/S") == 0;
    
    DIR *dir = opendir(src_dir);
    if (!dir) return 0;
    
    /* Ensure destination directory exists */
    ensure_dir(dst_dir);
    
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.' || (scripts && has_name(dst_dir, entry->d_name))) continue;
        
        char src_file[PATH_MAX];
        char dst_file[PATH_MAX];
        int n;
        
        n = snprintf(src_file, sizeof(src_file), "%s/%s", src_dir, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(src_file)) continue;
        n = snprintf(dst_file, sizeof(dst_file), "%s/%s", dst_dir, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(dst_file)) continue;
        
        struct stat st;
        if (stat(src_file, &st) == 0 && S_ISREG(st.st_mode)) {
            if (needs_update(src_file, dst_file)) {
                if (!install_file(src_file, dst_file))
                    continue;
                updated_count++;
            }
            /* a file renamed only in case (C:list -> C:List) replaces the
             * old copy: lxa resolves names case-insensitively.  (Where the
             * host does as well, they are the same file.) */
            DIR *ddir = opendir(dst_dir);
            if (ddir) {
                struct dirent *de;
                while ((de = readdir(ddir)) != NULL) {
                    if (strcasecmp(de->d_name, entry->d_name) == 0 &&
                        strcmp(de->d_name, entry->d_name) != 0) {
                        char old_file[PATH_MAX], kept[PATH_MAX];
                        struct stat new_st, old_st;
                        n = snprintf(old_file, sizeof(old_file), "%s/%s", dst_dir, de->d_name);
                        if (n > 0 && (size_t)n < sizeof(old_file) &&
                            stat(dst_file, &new_st) == 0 && lstat(old_file, &old_st) == 0 &&
                            new_st.st_ino != old_st.st_ino && keep_user_file(src_file, old_file, kept)) {
                            if (unlink(old_file) == 0)
                                count_kept(kept);
                            else if (*kept)
                                unlink(kept);
                        }
                    }
                }
                closedir(ddir);
            }
        } else if (stat(src_file, &st) == 0 && S_ISDIR(st.st_mode) && strstr(src_dir, "/Libs")) {
            /* LIBS: subdirectories such as Libs/gadgets (the gadget classes) */
            updated_count += update_directory_files(src_file, dst_file);
        }
    }
    closedir(dir);

    return updated_count;
}

/* "serial.device": it belongs in DEVS:, not in LIBS: */
bool vfs_is_device_name(const char *name)
{
    size_t len = strlen(name);

    return len > 7 && !strcmp(name + len - 7, ".device");
}

bool vfs_own_library(const char *name, char *drawer, size_t maxlen)
{
    /* the installed and the build structure, as in update_system_binaries() */
    static const char *const drawers[2][2] = {{"System/Libs", "Libs"}, {"System/Devs", "Devs"}};
    const char *const *own = drawers[vfs_is_device_name(name)];
    const char *data_dir = get_data_dir();
    char path[PATH_MAX];

    for (int i = 0; data_dir && !strpbrk(name, ":/") && i < 2; i++) {
        int n = snprintf(drawer, maxlen, "%s/%s", data_dir, own[i]);
        if (n < 0 || (size_t)n >= maxlen)
            continue;
        n = snprintf(path, sizeof(path), "%s/%s", drawer, name);
        if (n > 0 && (size_t)n < sizeof(path) && access(path, R_OK) == 0)
            return true;
    }
    return false;
}

/* Update system binaries from installation directory if newer versions exist */
static void update_system_binaries(void)
{
    const char *data_dir = get_data_dir();
    if (!data_dir) return;
    
    char src_path[PATH_MAX];
    char dst_path[PATH_MAX];
    int n;
    int updated_count = 0;
    
    /*
     * Handle two possible directory structures:
     * 1. data_dir/System/{C,System,...}  (installed package structure)
     * 2. data_dir/{C,System,...}         (build output structure)
     * 
     * User's structure is always: ~/.lxa/System/{C,System,...}
     */
    
    /* First try: data_dir/System/... -> ~/.lxa/System/... */
    n = snprintf(src_path, sizeof(src_path), "%s/System", data_dir);
    if (n >= 0 && (size_t)n < sizeof(src_path)) {
        struct stat st;
        if (stat(src_path, &st) == 0 && S_ISDIR(st.st_mode)) {
            DIR *dir = opendir(src_path);
            if (dir) {
                struct dirent *entry;
                while ((entry = readdir(dir)) != NULL) {
                    if (entry->d_name[0] == '.') continue;
                    
                    char sub_src[PATH_MAX];
                    char sub_dst[PATH_MAX];
                    n = snprintf(sub_src, sizeof(sub_src), "%s/System/%s", data_dir, entry->d_name);
                    if (n < 0 || (size_t)n >= sizeof(sub_src)) continue;
                    n = snprintf(sub_dst, sizeof(sub_dst), "%s/System/%s", g_lxa_home, entry->d_name);
                    if (n < 0 || (size_t)n >= sizeof(sub_dst)) continue;
                    
                    struct stat subst;
                    if (stat(sub_src, &subst) == 0 && S_ISDIR(subst.st_mode)) {
                        updated_count += update_directory_files(sub_src, sub_dst);
                    }
                }
                closedir(dir);
            }
        }
    }
    
    /* Second try: data_dir/C -> ~/.lxa/System/C, data_dir/System -> ~/.lxa/System/System */
    /* This handles the build output structure */
    const char *subdirs[] = {"C", "System", "Libs", "Devs", "L", "Rexxc", "Tools", NULL};
    for (int i = 0; subdirs[i]; i++) {
        n = snprintf(src_path, sizeof(src_path), "%s/%s", data_dir, subdirs[i]);
        if (n < 0 || (size_t)n >= sizeof(src_path)) continue;
        n = snprintf(dst_path, sizeof(dst_path), "%s/System/%s", g_lxa_home, subdirs[i]);
        if (n < 0 || (size_t)n >= sizeof(dst_path)) continue;
        
        struct stat st;
        if (stat(src_path, &st) == 0 && S_ISDIR(st.st_mode)) {
            updated_count += update_directory_files(src_path, dst_path);
        }
    }
    
    if (updated_count > 0) {
        LPRINTF(LOG_INFO, "lxa: updated %d system file(s) from %s\n", updated_count, data_dir);
    }
}

/* S:Shell-Startup, the same as share/lxa/System/S has: the build directory has
 * no S, and homes that an older lxa made lack the file. */
static bool ensure_shell_startup(void)
{
    char path[PATH_MAX];

    if (!make_path(path, sizeof(path), "/System/S"))
        return false;
    if (has_name(path, "Shell-Startup"))
        return true;
    ensure_dir(path);
    return make_path(path, sizeof(path), "/System/S/Shell-Startup") &&
           write_file_if_missing(path, "; Commands that every new shell window runs (NewShell, NewCLI)\n"
                                       "\n"
                                       "Prompt \"%N.%S> \"\n");
}

/* The end of a new config.ini.  Up to 0.15 it was ROOTLESS_WAS, which looks
 * like the user's choice and is none; update_config() needs the same length. */
#define ROOTLESS_WAS "# Track each Intuition window as a separate host window by default\n" \
                     "rootless_mode = true\n"
#define ROOTLESS_IS  "# For a host window of its own for each window on the Workbench:\n" \
                     "# rootless_mode = true\n"
_Static_assert(sizeof(ROOTLESS_WAS) == sizeof(ROOTLESS_IS), "written over the old text");

#ifndef LXA_LIBRARY_BUILD
/* Take the old default out of a config.ini that lxa made: exactly these two
 * lines, one after the other.  Everything else in the file is the user's.  When
 * it cannot be written the setting stays and counts. */
static void update_config(void)
{
    char path[PATH_MAX], line[1024];
    size_t first = strchr(ROOTLESS_WAS, '\n') + 1 - ROOTLESS_WAS;
    bool whole = true, comment = false;     /* the line begins here; the one before was the comment */
    bool changed = false;
    long start = 0, at = 0;
    FILE *f;

    if (!make_path(path, sizeof(path), "/config.ini") || !(f = fopen(path, "r+")))
        return;
    while (fgets(line, sizeof(line), f)) {
        if (comment && strcmp(line, ROOTLESS_WAS + first) == 0) {
            changed = fseek(f, at, SEEK_SET) == 0 && fputs(ROOTLESS_IS, f) >= 0;
            break;
        }
        comment = whole && strlen(line) == first && memcmp(line, ROOTLESS_WAS, first) == 0;
        at = start;
        start = ftell(f);
        whole = strchr(line, '\n') != NULL;
    }
    /* only then the message: without a stderr the file may be descriptor 2 */
    if (fclose(f) == 0 && changed)
        lxa_error("%s: lxa's old default rootless_mode = true is switched off, the whole Amiga screen "
                  "is shown now (for the old way: --rootless, or switch it on again)", path);
}
#endif

/* Bring the system files of an existing home up to date, one lxa at a time
 * (make -j starts many). */
static void update_home(void)
{
    char path[PATH_MAX];
    int fd = open(g_lxa_home, O_RDONLY | O_DIRECTORY | O_CLOEXEC);

    /* without a lock (some network file systems) every file is still replaced
     * as a whole */
    while (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0 && (errno == EWOULDBLOCK || errno == EINTR)) {
        if (lxa_cli_must_end()) {       /* it does, before it runs anything */
            close(fd);
            return;
        }
        usleep(5000);
    }

    /* Ensure new directories exist for existing installations */
    if (make_path(path, sizeof(path), "/System/Fonts")) ensure_dir(path);
    if (make_path(path, sizeof(path), "/System/Prefs")) ensure_dir(path);
    if (make_path(path, sizeof(path), "/System/Prefs/Env-Archive")) ensure_dir(path);

    /* Check for and apply any updates to system binaries */
    update_system_binaries();
    ensure_shell_startup();
#ifndef LXA_LIBRARY_BUILD
    update_config();
#endif
    if (fd >= 0)
        close(fd);
    if (g_kept == 1)
        lxa_error("updated a system file that you may have changed; the old one is kept as %s", g_kept_first);
    else if (g_kept)
        lxa_error("updated %d system files that you may have changed; the old ones are kept, the first as %s",
                  g_kept, g_kept_first);
}

/* Fill g_lxa_home, which is to get the name `home` */
static bool create_home(const char *home)
{
    /* Create the directory structure */
    if (!ensure_dir(g_lxa_home)) return false;
    
    char path[PATH_MAX];
    
    /* Create System directory (SYS:) */
    if (!make_path(path, sizeof(path), "/System")) return false;
    if (!ensure_dir(path)) return false;
    
    /* Create standard AmigaOS directories */
    if (!make_path(path, sizeof(path), "/System/S")) return false;
    if (!ensure_dir(path)) return false;
    
    if (!make_path(path, sizeof(path), "/System/C")) return false;
    if (!ensure_dir(path)) return false;
    
    if (!make_path(path, sizeof(path), "/System/Libs")) return false;
    if (!ensure_dir(path)) return false;
    
    if (!make_path(path, sizeof(path), "/System/Devs")) return false;
    if (!ensure_dir(path)) return false;

    /* the drawers of a Workbench 3.1 DEVS: - programs lock DEVS:Keymaps */
    static const char *devs_dirs[] = {"DataTypes", "DOSDrivers", "Keymaps", "Monitors", "Printers", NULL};
    for (int i = 0; devs_dirs[i]; i++) {
        char sub[64];
        snprintf(sub, sizeof(sub), "/System/Devs/%s", devs_dirs[i]);
        if (make_path(path, sizeof(path), sub))
            ensure_dir(path);
    }
    
    if (!make_path(path, sizeof(path), "/System/T")) return false;
    if (!ensure_dir(path)) return false;
    
    /* Create L directory for localization */
    if (!make_path(path, sizeof(path), "/System/L")) return false;
    if (!ensure_dir(path)) return false;
    
    /* Create Fonts directory */
    if (!make_path(path, sizeof(path), "/System/Fonts")) return false;
    if (!ensure_dir(path)) return false;

    /* Create Prefs and Env-Archive */
    if (!make_path(path, sizeof(path), "/System/Prefs")) return false;
    if (!ensure_dir(path)) return false;

    if (!make_path(path, sizeof(path), "/System/Prefs/Env-Archive")) return false;
    if (!ensure_dir(path)) return false;
    
    /* Try to copy system files from installation or build directory */
    const char *data_dir = get_data_dir();
    if (data_dir) {
        copy_system_template(data_dir, path);
        /* Also use update_system_binaries to copy any binaries not in the template */
        update_system_binaries();
    } else {
        lxa_error("no system files found, so there is no shell and no command: install lxa or set LXA_DATA_DIR");
    }
    
    /* Create default config.ini (only if not copied from template) */
    if (!make_path(path, sizeof(path), "/config.ini")) return false;

    char config_content[2048];
    size_t config_len = 0;
    config_len += (size_t)snprintf(config_content + config_len, sizeof(config_content) - config_len,
        "# lxa configuration file\n"
        "# Generated automatically on first run\n"
        "\n"
        "[system]\n"
        "# ROM and memory settings\n"
        "# rom_path = /path/to/lxa.rom\n"
        "# ram_size = 10485760\n"
        "\n"
        "[drives]\n"
        "# Map Amiga drives to Linux directories\n"
        "SYS = %s/System\n"
        "\n"
        "[floppies]\n"
        "# Map floppy drives to directories\n"
        "# DF0 = ~/.lxa/floppy0\n"
        "\n"
        "[display]\n"
        ROOTLESS_IS,
        home);
    
    if (!write_file_if_missing(path, config_content)) return false;
    
    /* Create default Startup-Sequence (only if not copied from template) */
    if (!make_path(path, sizeof(path), "/System/S/Startup-Sequence")) return false;
    
    const char *startup_content =
        "; lxa Startup-Sequence\n"
        "; Default startup script for lxa AmigaOS-compatible environment\n"
        ";\n"
        "; This file is executed when the system boots.\n"
        "; Uncomment and modify the commands below as needed.\n"
        "\n"
        "; Display welcome message\n"
        "Echo \"\"\n"
        "Echo \"Welcome to lxa - Linux Amiga Emulation Layer\"\n"
        "Echo \"AmigaOS-compatible environment running on Linux\"\n"
        "Echo \"\"\n"
        "\n"
        "; Set up command search path\n"
        "; Path SYS:C ADD\n"
        "\n"
        "; Display current directory\n"
        "; CD\n";
    
    if (!write_file_if_missing(path, startup_content)) return false;
    if (!ensure_shell_startup()) return false;
    
    return g_setup_error == 0;
}

static int remove_entry(const char *path, const struct stat *st, int type, struct FTW *ftw)
{
    (void)st; (void)type; (void)ftw;
    return remove(path);
}

bool vfs_setup_environment(void)
{
    char home[PATH_MAX];
    struct stat st;
    size_t len;
    int n;

    if (!g_lxa_home[0]) {
        DPRINTF(LOG_ERROR, "vfs: lxa home directory not set\n");
        return false;
    }
    if (stat(g_lxa_home, &st) == 0 && S_ISDIR(st.st_mode)) {
        update_home();
        return true;
    }

    /* The first run.  Others may start at the same moment (make -j): the
     * home is made under another name and is there at once, complete.  Who
     * comes second uses the first one's. */
    snprintf(home, sizeof(home), "%s", g_lxa_home);
    for (len = strlen(home); len > 1 && home[len - 1] == '/'; len--)
        home[len - 1] = 0;
    n = snprintf(g_lxa_home, sizeof(g_lxa_home), "%s.tmp-%d", home, (int)getpid());
    g_setup_error = 0;
    errno = ENAMETOOLONG;
    bool ok = n > 0 && (size_t)n < sizeof(g_lxa_home) && create_home(home);
    int error = g_setup_error ? g_setup_error : errno;
    bool first = ok && rename(g_lxa_home, home) == 0;
    if (ok && !first)
        error = errno;
    if (!first && n > 0 && (size_t)n < sizeof(g_lxa_home))
        nftw(g_lxa_home, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
    snprintf(g_lxa_home, sizeof(g_lxa_home), "%s", home);

    if (first) {
        lxa_error("first run: created %s (settings: config.ini)", g_lxa_home);
        return true;
    }
    if (stat(g_lxa_home, &st) == 0 && S_ISDIR(st.st_mode))
        return true;
    lxa_error("cannot create %s: %s", g_lxa_home, strerror(error));
    return false;
}

/*
 * Phase 7: Assignment System Implementation
 */

/* Find an assign by name (case-insensitive) */
static assign_entry_t *find_assign(const char *name)
{
    for (assign_entry_t *a = g_assigns; a; a = a->next) {
        if (strcasecmp(a->name, name) == 0) {
            return a;
        }
    }
    return NULL;
}

bool vfs_assign_add(const char *name, const char *linux_path, assign_type_t type)
{
    DPRINTF(LOG_DEBUG, "vfs: vfs_assign_add(%s, %s, %d)\n", name, linux_path, type);
    char normalized_path[PATH_MAX];

    if (!normalize_host_path(linux_path, normalized_path, sizeof(normalized_path))) {
        return false;
    }
    
    /* Check if assign already exists */
    assign_entry_t *existing = find_assign(name);
    if (existing) {
        /* Replace the existing assign */
        /* Free old paths */
        assign_path_t *p = existing->paths;
        while (p) {
            assign_path_t *next = p->next;
            free(p->linux_path);
            free(p);
            p = next;
        }
        
        /* Create new path entry */
        assign_path_t *new_path = calloc(1, sizeof(assign_path_t));
        if (!new_path) return false;
        new_path->linux_path = strdup(normalized_path);
        new_path->next = NULL;
        
        existing->paths = new_path;
        existing->type = type;
        free(existing->text);
        existing->text = NULL;
        
        DPRINTF(LOG_DEBUG, "vfs: replaced assign %s: -> %s\n", name, normalized_path);
        return true;
    }
    
    /* Create new assign entry */
    assign_entry_t *entry = malloc(sizeof(assign_entry_t));
    if (!entry) return false;
    
    entry->name = strdup(name);
    entry->type = type;
    entry->text = NULL;
    
    assign_path_t *path_entry = calloc(1, sizeof(assign_path_t));
    if (!path_entry) {
        free(entry->name);
        free(entry);
        return false;
    }
    path_entry->linux_path = strdup(normalized_path);
    path_entry->next = NULL;
    
    entry->paths = path_entry;
    entry->next = g_assigns;
    g_assigns = entry;
    
    DPRINTF(LOG_DEBUG, "vfs: created assign %s: -> %s\n", name, normalized_path);
    return true;
}

void vfs_assign_set_text(const char *name, const char *text)
{
    assign_entry_t *a = find_assign(name);

    if (a) {
        free(a->text);
        a->text = text ? strdup(text) : NULL;
    }
}

const char *vfs_assign_get_text(const char *name)
{
    assign_entry_t *a = find_assign(name);

    return a ? a->text : NULL;
}

bool vfs_assign_remove(const char *name)
{
    DPRINTF(LOG_DEBUG, "vfs: vfs_assign_remove(%s)\n", name);
    
    assign_entry_t *prev = NULL;
    for (assign_entry_t *a = g_assigns; a; prev = a, a = a->next) {
        if (strcasecmp(a->name, name) == 0) {
            /* Remove from list */
            if (prev) {
                prev->next = a->next;
            } else {
                g_assigns = a->next;
            }
            
            /* Free paths */
            assign_path_t *p = a->paths;
            while (p) {
                assign_path_t *next = p->next;
                free(p->linux_path);
                free(p);
                p = next;
            }
            
            free(a->text);
            free(a->name);
            free(a);
            
            DPRINTF(LOG_DEBUG, "vfs: removed assign %s:\n", name);
            return true;
        }
    }
    
    return false; /* Not found */
}

bool vfs_assign_add_path(const char *name, const char *linux_path)
{
    DPRINTF(LOG_DEBUG, "vfs: vfs_assign_add_path(%s, %s)\n", name, linux_path);
    char normalized_path[PATH_MAX];

    if (!normalize_host_path(linux_path, normalized_path, sizeof(normalized_path))) {
        return false;
    }
    
    /* An assign hides the drive or volume of its name: that one's directory
     * stays the first */
    if (!find_assign(name)) {
        const char *device = has_drive(name) ? name : vfs_device_of_volume(name);
        const char *drive = device ? drive_dir(device) : NULL;

        if (!drive || !is_directory(drive))
            return vfs_assign_add(name, normalized_path, ASSIGN_LOCK);
        if (!vfs_assign_add(name, drive, ASSIGN_LOCK))
            return false;
    }
    assign_entry_t *entry = find_assign(name);
    
    /* Add path to existing assign (at the end) */
    assign_path_t *new_path = calloc(1, sizeof(assign_path_t));
    if (!new_path) return false;
    new_path->linux_path = strdup(normalized_path);
    new_path->next = NULL;
    
    /* Find end of path list */
    assign_path_t *last = entry->paths;
    if (!last) {
        entry->paths = new_path;
    } else {
        while (last->next) last = last->next;
        last->next = new_path;
    }
    
    DPRINTF(LOG_DEBUG, "vfs: added path to assign %s: -> %s\n", name, normalized_path);
    return true;
}

/* Prepend a drawer of the program to an existing assign (so it's searched
 * first, but for lxa's own libraries) */
bool vfs_assign_prepend_path(const char *name, const char *linux_path)
{
    DPRINTF(LOG_DEBUG, "vfs: vfs_assign_prepend_path(%s, %s)\n", name, linux_path);
    char normalized_path[PATH_MAX];

    if (!normalize_host_path(linux_path, normalized_path, sizeof(normalized_path))) {
        return false;
    }
    
    assign_entry_t *entry = find_assign(name);
    if (!entry) {
        /* a drive of that name in the configuration would be hidden by the
         * assign: it comes behind the program's drawer */
        const char *device = has_drive(name) ? name : vfs_device_of_volume(name);
        const char *drive = device ? drive_dir(device) : NULL;

        if (!drive || !is_directory(drive))
            return vfs_assign_add(name, normalized_path, ASSIGN_LOCK);
        if (!vfs_assign_add(name, drive, ASSIGN_LOCK))
            return false;
        entry = find_assign(name);
    }
    
    /* Prepend path to existing assign (at the beginning) */
    assign_path_t *new_path = calloc(1, sizeof(assign_path_t));
    if (!new_path) return false;
    new_path->linux_path = strdup(normalized_path);
    new_path->next = entry->paths;  /* Link to existing paths */
    new_path->of_program = true;
    entry->paths = new_path;        /* Make this the first path */
    
    DPRINTF(LOG_DEBUG, "vfs: prepended path to assign %s: -> %s\n", name, normalized_path);
    return true;
}

bool vfs_assign_remove_path(const char *name, const char *linux_path)
{
    assign_entry_t *entry = find_assign(name);
    char normalized[PATH_MAX];
    if (!entry) return false;
    /* assign paths are stored normalized (symlinks resolved) */
    if (!normalize_host_path(linux_path, normalized, sizeof(normalized)))
        return false;

    assign_path_t *prev = NULL;
    for (assign_path_t *p = entry->paths; p; prev = p, p = p->next) {
        if (strcmp(p->linux_path, normalized) == 0) {
            if (prev) {
                prev->next = p->next;
            } else {
                entry->paths = p->next;
            }
            free(p->linux_path);
            free(p);
            
            /* If no paths left, remove the assign entirely */
            if (!entry->paths) {
                vfs_assign_remove(name);
            }
            
            return true;
        }
    }
    
    return false;
}

int vfs_assign_list(const char **names, const char **paths, int max_count)
{
    int count = 0;
    for (assign_entry_t *a = g_assigns; a && count < max_count; a = a->next) {
        if (names) names[count] = a->name;
        if (paths && a->paths) paths[count] = a->paths->linux_path;
        count++;
    }
    return count;
}

bool vfs_is_drive_root(const char *linux_path)
{
    char normalized[PATH_MAX];

    if (!linux_path || !normalize_host_path(linux_path, normalized, sizeof(normalized)))
        return false;

    for (drive_map_t *drive = g_drive_maps; drive; drive = drive->next) {
        if (drive->linux_path && strcmp(drive->linux_path, normalized) == 0)
            return true;
    }
    return false;
}

/* Name of the volume whose root is linux_path (see vfs_is_volume_root()). */
bool vfs_volume_root_name(const char *linux_path, char *name, size_t maxlen)
{
    char normalized[PATH_MAX];
    assign_entry_t *sys;

    if (!linux_path || !name || maxlen == 0 ||
        !normalize_host_path(linux_path, normalized, sizeof(normalized)))
        return false;

    for (drive_map_t *drive = g_drive_maps; drive; drive = drive->next) {
        if (drive->linux_path && drive->amiga_name && strcmp(drive->linux_path, normalized) == 0) {
            snprintf(name, maxlen, "%s", vfs_volume_of(drive->amiga_name));
            return true;
        }
    }
    sys = find_assign("SYS");
    if (sys) {
        for (assign_path_t *p = sys->paths; p; p = p->next) {
            if (p->linux_path && strcmp(p->linux_path, normalized) == 0) {
                snprintf(name, maxlen, "%s", vfs_volume_of(sys->name));
                return true;
            }
        }
    }
    return false;
}

/* Root of a volume: a drive, or the directories the SYS: assign points to
 * (SYS: is the boot volume; lxa may map it as an assign to host dirs). */
bool vfs_is_volume_root(const char *linux_path)
{
    char normalized[PATH_MAX];
    assign_entry_t *sys;

    if (vfs_is_drive_root(linux_path))
        return true;
    if (!linux_path || !normalize_host_path(linux_path, normalized, sizeof(normalized)))
        return false;
    sys = find_assign("SYS");
    if (!sys)
        return false;
    for (assign_path_t *p = sys->paths; p; p = p->next) {
        if (p->linux_path && strcmp(p->linux_path, normalized) == 0)
            return true;
    }
    return false;
}

static bool name_in_volume(const char *path_to_match, char *amiga_path, size_t maxlen)
{
    size_t best_len = 0;
    const char *best_name = NULL;
    const char *best_remainder = NULL;
    int written;

    /*
     * AmigaOS names an object by its volume - NameFromLock() never returns
     * an assign name.  lxa's volumes are the drives and SYS: (the boot
     * volume, possibly an assign to several host directories); other
     * assigns name only paths outside every volume (e.g. C: on a build
     * directory).
     */
    for (int pass = 0; pass < 2 && !best_name; pass++) {
        for (assign_entry_t *a = g_assigns; a; a = a->next) {
            if ((pass == 0) != (strcasecmp(a->name, "SYS") == 0)) {  /* volumes first */
                continue;
            }
            for (assign_path_t *p = a->paths; p; p = p->next) {
                size_t plen;

                if (!p->linux_path) {
                    continue;
                }
                plen = root_match(path_to_match, p->linux_path);
                if (plen > best_len) {
                    best_len = plen;
                    best_name = a->name;
                    best_remainder = path_to_match + plen;
                }
            }
        }
        if (pass != 0) {   /* drives are volumes: pass 0 */
            continue;
        }
        for (drive_map_t *drive = g_drive_maps; drive; drive = drive->next) {
            size_t plen;

            if (!drive->linux_path || !drive->amiga_name) {
                continue;
            }
            plen = root_match(path_to_match, drive->linux_path);
            if (plen > best_len) {
                best_len = plen;
                best_name = drive->amiga_name;
                best_remainder = path_to_match + plen;
            }
        }
    }

    if (!best_name) {
        return false;
    }

    if (best_remainder && best_remainder[0] == '/') {
        best_remainder++;
    }

    if (!best_remainder || best_remainder[0] == '\0') {
        written = snprintf(amiga_path, maxlen, "%s:", vfs_volume_of(best_name));
        return written > 0 && (size_t)written < maxlen;
    }

    written = snprintf(amiga_path, maxlen, "%s:", vfs_volume_of(best_name));
    while (written > 0 && (size_t)written < maxlen) {
        char comp[PATH_MAX];
        size_t len = strcspn(best_remainder, "/");

        if (len >= sizeof(comp))
            return false;
        memcpy(comp, best_remainder, len);
        comp[len] = '\0';
        best_remainder += len;
        written += snprintf(amiga_path + written, maxlen - written, "%s%s", vfs_amiga_component(comp),
                            *best_remainder ? "/" : "");
        if (!*best_remainder)
            return (size_t)written < maxlen;
        best_remainder++;
    }
    return false;
}

/* The name of a host file in a volume; for one reached through a link that
 * leads out of every volume, the name of the link. */
bool vfs_path_to_amiga(const char *linux_path, char *amiga_path, size_t maxlen)
{
    char normalized[PATH_MAX];

    if (!linux_path || !amiga_path || maxlen == 0)
        return false;
    return (normalize_host_path(linux_path, normalized, sizeof(normalized)) &&
            name_in_volume(normalized, amiga_path, maxlen)) ||
           name_in_volume(linux_path, amiga_path, maxlen);
}

bool vfs_assign_exists(const char *name)
{
    return find_assign(name) != NULL;
}

const char *vfs_assign_get_path(const char *name)
{
    assign_entry_t *entry = find_assign(name);
    if (entry && entry->paths) {
        return entry->paths->linux_path;
    }
    return NULL;
}

assign_type_t vfs_assign_get_type(const char *name)
{
    assign_entry_t *entry = find_assign(name);
    if (entry) {
        return entry->type;
    }

    return ASSIGN_LOCK;
}

int vfs_assign_get_paths(const char *name, const char **paths, int max_count)
{
    assign_entry_t *entry = find_assign(name);
    int count = 0;

    if (!entry || max_count <= 0) {
        return 0;
    }

    for (assign_path_t *path = entry->paths; path && count < max_count; path = path->next) {
        if (paths) {
            paths[count] = path->linux_path;
        }
        count++;
    }

    return count;
}

/*
 * Set the directory of the program lxa was started with (see vfs.h).
 */
bool vfs_library_drawer(bool of_program, char *drawer, size_t maxlen)
{
    assign_entry_t *libs = find_assign("LIBS");
    const char *found = NULL;
    int n;

    if (!of_program) {
        for (assign_path_t *ap = libs ? libs->paths : NULL; ap && !found; ap = ap->next)
            if (!ap->of_program)
                found = ap->linux_path;
        if (!found)
            found = drive_dir("LIBS");
        n = found ? snprintf(drawer, maxlen, "%s", found) : -1;
    } else {
        char name[] = "libs";
        DIR *dir = *g_progdir ? opendir(g_progdir) : NULL;
        struct dirent *entry;

        while (dir && (entry = readdir(dir)) != NULL)
            if (strcasecmp(entry->d_name, name) == 0) {     /* "Libs" */
                strcpy(name, entry->d_name);
                break;
            }
        if (dir)
            closedir(dir);
        n = dir ? snprintf(drawer, maxlen, "%s/%s", g_progdir, name) : -1;
    }
    return n >= 0 && (size_t)n < maxlen;
}

void vfs_set_progdir(const char *path)
{
    if (path) {
        strncpy(g_progdir, path, sizeof(g_progdir) - 1);
        g_progdir[sizeof(g_progdir) - 1] = '\0';
        DPRINTF(LOG_DEBUG, "vfs: set PROGDIR: to %s\n", g_progdir);
    } else {
        g_progdir[0] = '\0';
    }
}
