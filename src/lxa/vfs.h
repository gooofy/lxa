#ifndef HAVE_VFS_H
#define HAVE_VFS_H

#include <stddef.h>
#include <stdbool.h>

void vfs_init(void);
void vfs_reset(void);
bool vfs_add_drive(const char *amiga_name, const char *linux_path);
bool vfs_remove_drive(const char *amiga_name);
int vfs_drive_list(const char **names, int max_count);
const char *vfs_get_drive_path(const char *amiga_name);
/* False: there is no such path (errno ENOENT or ENOTDIR).  No path leads out
 * of the drive it names, or of the volume an assign's directory is in. */
bool vfs_resolve_path(const char *amiga_path, char *linux_path, size_t maxlen);
bool vfs_is_drive_root(const char *linux_path);
bool vfs_is_volume_root(const char *linux_path);
bool vfs_volume_root_name(const char *linux_path, char *name, size_t maxlen);
bool vfs_path_to_amiga(const char *linux_path, char *amiga_path, size_t maxlen);
/* the parent of an object, false for the root of its volume */
bool vfs_parent(const char *linux_path, char *parent, size_t maxlen);
/* the host path of the object called name in a host directory, and the
 * Amiga name of a host directory entry ("." and ".." differ) */
bool vfs_host_child(const char *dir, const char *name, char *path, size_t maxlen);
const char *vfs_amiga_component(const char *host_name);

/* Volume names of drives and of SYS: (defaults: SYS -> "System", RAM ->
 * "Ram Disk", as on Workbench 3.1); NULL/"" removes one. */
bool vfs_set_volume_name(const char *device, const char *volume);
const char *vfs_volume_of(const char *device);
const char *vfs_device_of_volume(const char *volume);   /* NULL: not a volume name */

/*
 * Phase 3: Automatic Environment Setup
 * 
 * Check if ~/.lxa exists and create it with the default structure if not;
 * bring its system files up to date.  Many lxa may do this at once.
 * False (and a message) when there is no home and none can be made.
 * 
 * Structure created:
 *   ~/.lxa/
 *     config.ini         - Default configuration file
 *     System/            - Main system drive (SYS:)
 *       S/               - Startup scripts
 *         Startup-Sequence
 *       C/               - Commands
 *       Libs/            - Libraries
 *       Devs/            - Devices
 *       T/               - Temporary files
 */
bool vfs_setup_environment(void);

/* Get the lxa home directory path (~/.lxa) */
const char *vfs_get_home_dir(void);

/* Check if a SYS: drive is already configured */
bool vfs_has_sys_drive(void);

/* Set up automatic HOME: and CWD: drives */
void vfs_setup_dynamic_drives(void);

/* Set up default assigns (C:, S:, LIBS:, etc.) pointing to SYS: subdirectories */
void vfs_setup_default_assigns(void);

/*
 * Phase 7: Assignment System
 *
 * Assigns are logical name mappings that can point to:
 * - A single directory (AssignLock)
 * - A late-binding path resolved at access time (AssignLate)
 * - Multiple directories searched in order (AssignAdd for multi-assigns)
 *
 * Assigns are stored separately from drives and take precedence during
 * path resolution. An assign name does NOT include the trailing colon.
 */

/* Assign types */
typedef enum {
    ASSIGN_LOCK,    /* Points to a specific lock/directory */
    ASSIGN_LATE,    /* Late-binding: path resolved when accessed */
    ASSIGN_PATH     /* Non-binding path (like AssignPath) */
} assign_type_t;

/* Create an assign pointing to a Linux path (like AssignLock with resolved path) */
bool vfs_assign_add(const char *name, const char *linux_path, assign_type_t type);

/* Remove an assign */
bool vfs_assign_remove(const char *name);

/* Add a path to a multi-assign (creates if doesn't exist) */
bool vfs_assign_add_path(const char *name, const char *linux_path);

/* Prepend a path to a multi-assign (so it's searched first) */
bool vfs_assign_prepend_path(const char *name, const char *linux_path);

/* Remove a specific path from a multi-assign */
bool vfs_assign_remove_path(const char *name, const char *linux_path);

/* List all assigns (returns count, fills names array up to max_count) */
int vfs_assign_list(const char **names, const char **paths, int max_count);

/* Check if an assign exists */
bool vfs_assign_exists(const char *name);

/* Get the path(s) for an assign (returns first path, or NULL if not found) */
const char *vfs_assign_get_path(const char *name);

/* Get the assign type or ASSIGN_LOCK if not found */
assign_type_t vfs_assign_get_type(const char *name);

/* Copy assign paths into caller buffers; returns number of paths copied */
int vfs_assign_get_paths(const char *name, const char **paths, int max_count);

/* Set the program directory for PROGDIR: resolution */
void vfs_set_progdir(const char *path);

/* Get the current program directory (for PROGDIR:) */
const char *vfs_get_progdir(void);

#endif
