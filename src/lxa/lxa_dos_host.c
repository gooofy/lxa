/*
 * lxa_dos_host.c - Host-side AmigaDOS filesystem bridge.
 *
 * Contains: timer, lock/record-lock management, DOS filesystem
 * operations, trackdisk, console emulation, and notify.
 *
 * Phase 125: extracted from lxa.c.
 */

#include "lxa_internal.h"
#include "lxa_cli.h"
#include <poll.h>
#include "lxa_hostpath.h"
#include "lxa_memory.h"
#include "lxa_vclock.h"

/* Forward declaration (definition near end of file) */
static int _linux_path_to_amiga(const char *linux_path, char *amiga_buf, size_t bufsize);

/* Private static data owned by lxa_dos_host.c */
lock_entry_t        g_locks[MAX_LOCKS];
record_lock_entry_t g_record_locks[MAX_RECORD_LOCKS];
timer_request_t     g_timer_queue[MAX_TIMER_REQUESTS];
notify_entry_t      g_notify_requests[MAX_NOTIFY_REQUESTS];

static uint64_t _timer_get_time_us(void)
{
    /* Phase 201: wall clock in real-time mode, virtual clock otherwise */
    return vclock_now_us();
}

/* The task that the reply to a request signals; 0 when a software interrupt or
 * nothing follows. */
static uint32_t woken_by_reply(uint32_t ioreq)
{
    uint32_t port = m68k_read_memory_32(ioreq + MN_REPLYPORT);

    return port && (m68k_read_memory_8(port + MP_FLAGS) & PF_ACTION) == PA_SIGNAL
         ? m68k_read_memory_32(port + MP_SIGTASK) : 0;
}

/* Add a timer request to the queue.
 * The delay is specified as seconds + microseconds from NOW.
 */
bool _timer_add_request(uint32_t ioreq_ptr, uint32_t delay_secs, uint32_t delay_micros)
{
    /* Compute absolute wake time by adding delay to current host time */
    uint64_t now = _timer_get_time_us();
    uint64_t delay_us = (uint64_t)delay_secs * 1000000ULL + (uint64_t)delay_micros;
    uint64_t wake_time_us = now + delay_us;
    
    DPRINTF(LOG_DEBUG, "lxa: _timer_add_request: ioreq=0x%08x delay=%u.%06u now=%" PRIu64 " wake=%" PRIu64 "\n",
            ioreq_ptr, delay_secs, delay_micros, now, wake_time_us);
    
    for (int i = 0; i < MAX_TIMER_REQUESTS; i++) {
        if (!g_timer_queue[i].in_use) {
            g_timer_queue[i].in_use = true;
            g_timer_queue[i].expired = false;
            g_timer_queue[i].ioreq_ptr = ioreq_ptr;
            g_timer_queue[i].wakes = woken_by_reply(ioreq_ptr);
            g_timer_queue[i].wake_time_us = wake_time_us;
            return true;
        }
    }
    
    DPRINTF(LOG_ERROR, "lxa: _timer_add_request: queue full!\n");
    return false;
}

/* Remove a timer request from the queue */
bool _timer_remove_request(uint32_t ioreq_ptr)
{
    DPRINTF(LOG_DEBUG, "lxa: _timer_remove_request: ioreq=0x%08x\n", ioreq_ptr);
    
    for (int i = 0; i < MAX_TIMER_REQUESTS; i++) {
        if (g_timer_queue[i].in_use && g_timer_queue[i].ioreq_ptr == ioreq_ptr) {
            g_timer_queue[i].in_use = false;
            return true;
        }
    }
    return false;
}

/* Check and mark expired timer requests - exported for lxa_api.c
 * This is called from the main emulation loop.
 * It only marks timers as expired - the actual ReplyMsg() is done from the
 * m68k side via the _timer_VBlankHook() function.
 */
int _timer_check_expired(void)
{
    uint64_t now = _timer_get_time_us();
    int expired_count = 0;
    
    for (int i = 0; i < MAX_TIMER_REQUESTS; i++) {
        if (g_timer_queue[i].in_use && !g_timer_queue[i].expired) {
            uint64_t wake_time = g_timer_queue[i].wake_time_us;
            DPRINTF(LOG_DEBUG, "lxa: _timer_check_expired: [%d] now=%" PRIu64 " wake=%" PRIu64 " diff=%lld\n", 
                    i, now, wake_time, (long long)(wake_time - now));
            
            if (wake_time <= now) {
                DPRINTF(LOG_DEBUG, "lxa: _timer_check_expired: ioreq=0x%08x marking as expired\n", 
                        g_timer_queue[i].ioreq_ptr);
            
                /* Mark as expired - it will be retrieved by EMU_CALL_TIMER_GET_EXPIRED */
                g_timer_queue[i].expired = true;
                expired_count++;
            }
        }
    }
    
    return expired_count;
}

/* Get the next expired timer request.
 * Returns the m68k IORequest pointer and marks the entry as no longer in use.
 * Returns 0 if no expired timers are available.
 */
uint32_t _timer_get_expired(void)
{
    for (int i = 0; i < MAX_TIMER_REQUESTS; i++) {
        if (g_timer_queue[i].in_use && g_timer_queue[i].expired) {
            uint32_t ioreq = g_timer_queue[i].ioreq_ptr;
            
            DPRINTF(LOG_DEBUG, "lxa: _timer_get_expired: returning ioreq=0x%08x\n", ioreq);
            
            /* Mark as no longer in use */
            g_timer_queue[i].in_use = false;
            g_timer_queue[i].expired = false;
            
            return ioreq;
        }
    }
    
    return 0;
}

/* Amiga DOS protection flag bits */
#define FIBF_DELETE     (1<<0)  /* File is deletable */
#define FIBF_EXECUTE    (1<<1)  /* File is executable */
#define FIBF_WRITE      (1<<2)  /* File is writeable */
#define FIBF_READ       (1<<3)  /* File is readable */
#define FIBF_ARCHIVE    (1<<4)  /* File has been archived */
#define FIBF_PURE       (1<<5)  /* Pure (re-entrant) */
#define FIBF_SCRIPT     (1<<6)  /* Script file */

/* Amiga DOS file types */
#define ST_ROOT         1
#define ST_USERDIR      2
#define ST_SOFTLINK     3
#define ST_LINKDIR      4
#define ST_FILE        -3
#define ST_LINKFILE    -4

/* Amiga lock modes */
#define ACCESS_READ    -2  /* SHARED_LOCK */
#define ACCESS_WRITE   -1  /* EXCLUSIVE_LOCK */

/* Amiga error codes */
#define ERROR_NO_FREE_STORE      103
#define ERROR_BAD_NUMBER         115
#define ERROR_REQUIRED_ARG_MISSING 116
#define ERROR_OBJECT_IN_USE      202
#define ERROR_OBJECT_EXISTS      203
#define ERROR_OBJECT_NOT_FOUND   205
#define ERROR_BAD_STREAM_NAME    206
#define ERROR_OBJECT_TOO_LARGE   207
#define ERROR_ACTION_NOT_KNOWN   209
#define ERROR_INVALID_LOCK       211
#define ERROR_INVALID_COMPONENT_NAME 210
#define ERROR_OBJECT_WRONG_TYPE  212
#define ERROR_DISK_NOT_VALIDATED 213
#define ERROR_DISK_WRITE_PROTECTED 214
#define ERROR_RENAME_ACROSS_DEVICES 215
#define ERROR_DIRECTORY_NOT_EMPTY 216
#define ERROR_TOO_MANY_LEVELS    217
#define ERROR_DEVICE_NOT_MOUNTED 218
#define ERROR_SEEK_ERROR         219
#define ERROR_DISK_FULL          221
#define ERROR_DELETE_PROTECTED   222
#define ERROR_LINE_TOO_LONG      120
#define ERROR_WRITE_PROTECTED    223
#define ERROR_READ_PROTECTED     224
#define ERROR_NOT_A_DOS_DISK     225
#define ERROR_NO_MORE_ENTRIES    232
#define ERROR_RECORD_NOT_LOCKED  240
#define ERROR_LOCK_COLLISION     241
#define ERROR_LOCK_TIMEOUT       242
#define ERROR_BUFFER_OVERFLOW    303




#define NRF_SEND_MESSAGE 1
#define NRF_SEND_SIGNAL  2
#define NRF_NOTIFY_INITIAL 16

#define AMIGA_EPOCH_OFFSET 252460800

/*
 * Locks are BPTRs to struct FileLock (Phase 237c, probe dos/lockfields).
 * The ROM hands the host a table of MAX_LOCKS FileLocks in emulated memory
 * (EMU_CALL_DOS_LOCK_TABLES); the lock a program sees is the BPTR of the
 * entry of its slot, whose fl_Key (the object), fl_Access, fl_Task (the
 * port of the volume's handler) and fl_Volume (a DLT_VOLUME node in the volume table,
 * named like the volume NameFromLock() reports) are filled in.  Programs
 * read them directly: Modula-2 programs take the volume name from
 * fl_Volume (Fish calendarfactory, AmigaPunt, Pennywise).  Locks made
 * before the tables exist keep their slot number as their value.
 */
#define LXA_FILELOCK_SIZE 20
#define LXA_MAX_VOLNODES  16
#define LXA_VOLNODE_SIZE  80        /* struct DosList (44) + BSTR name (36) */
static uint32_t g_lock_table68k, g_vol_table68k, g_fs_port68k;
static char g_volnode_names[LXA_MAX_VOLNODES][32];

static int _lock_index(uint32_t id)
{
    if (id < MAX_LOCKS)
        return (int)id;
    if (g_lock_table68k) {
        uint32_t a = id << 2;
        if (a >= g_lock_table68k && a < g_lock_table68k + MAX_LOCKS * LXA_FILELOCK_SIZE &&
            (a - g_lock_table68k) % LXA_FILELOCK_SIZE == 0)
            return (int)((a - g_lock_table68k) / LXA_FILELOCK_SIZE);
    }
    return -1;
}

/* the DLT_VOLUME node of a volume name (created on first use) */
uint32_t _dos_volume_node(const char *name)
{
    int i;
    if (!g_vol_table68k || !name || !*name)
        return 0;
    for (i = 0; i < LXA_MAX_VOLNODES; i++)
        if (g_volnode_names[i][0] && !strcasecmp(g_volnode_names[i], name))
            return g_vol_table68k + i * LXA_VOLNODE_SIZE;
    for (i = 0; i < LXA_MAX_VOLNODES; i++)
        if (!g_volnode_names[i][0]) {
            uint32_t n = g_vol_table68k + i * LXA_VOLNODE_SIZE, b = n + 44;
            size_t l = strlen(name);
            if (l > 30)
                l = 30;
            snprintf(g_volnode_names[i], sizeof(g_volnode_names[i]), "%.*s", (int)l, name);
            for (uint32_t k = 0; k < LXA_VOLNODE_SIZE; k += 4)
                if (k != 8)     /* dol_Task: the ROM's, the handler of this node */
                    m68k_write_memory_32(n + k, 0);
            m68k_write_memory_32(n + 4, 2);                 /* dol_Type = DLT_VOLUME */
            m68k_write_memory_32(n + 32, 0x444F5300);       /* dol_DiskType 'DOS\0' */
            m68k_write_memory_32(n + 40, b >> 2);           /* dol_Name */
            m68k_write_memory_8(b, (uint8_t)l);
            for (size_t k = 0; k < l; k++)
                m68k_write_memory_8(b + 1 + k, (uint8_t)name[k]);
            return n;
        }
    return 0;
}

/* the DLT_VOLUME node of the volume a host file is on, 0 if on none */
static uint32_t _volume_node_of_path(const char *linux_path)
{
    char amiga[PATH_MAX], *c;

    if (!vfs_path_to_amiga(linux_path, amiga, sizeof(amiga)) || !(c = strchr(amiga, ':')))
        return 0;
    *c = 0;
    return _dos_volume_node(amiga);
}

/* the port of the handler of a volume node */
static uint32_t _volume_port(uint32_t node)
{
    uint32_t port = node ? m68k_read_memory_32(node + 8) : 0;       /* dol_Task */

    return port ? port : g_fs_port68k;
}

/* the lock value of slot idx, its FileLock filled in */
static uint32_t _lock_export(int idx)
{
    uint32_t fl;
    struct stat st;
    uint32_t vol;

    if (idx <= 0 || !g_lock_table68k)
        return (uint32_t)idx;
    fl = g_lock_table68k + (uint32_t)idx * LXA_FILELOCK_SIZE;
    vol = _volume_node_of_path(g_locks[idx].linux_path);
    m68k_write_memory_32(fl + 0, 0);                                    /* fl_Link */
    m68k_write_memory_32(fl + 4, stat(g_locks[idx].linux_path, &st) == 0
                                 ? (uint32_t)(st.st_ino ? st.st_ino : 1) : (uint32_t)idx);   /* fl_Key */
    m68k_write_memory_32(fl + 8, (uint32_t)(g_locks[idx].access_mode == EXCLUSIVE_LOCK ? -1 : -2));
    m68k_write_memory_32(fl + 12, _volume_port(vol));                   /* fl_Task */
    m68k_write_memory_32(fl + 16, vol >> 2);                            /* fl_Volume */
    return fl >> 2;
}

void _dos_set_lock_tables(uint32_t locks68k, uint32_t vols68k, uint32_t port68k)
{
    g_lock_table68k = locks68k;
    g_vol_table68k = vols68k;
    g_fs_port68k = port68k;
    memset(g_volnode_names, 0, sizeof(g_volnode_names));
}

/* Allocate a new lock entry */
static int _lock_alloc(void)
{
    for (int i = 1; i < MAX_LOCKS; i++) {
        if (!g_locks[i].in_use) {
            memset(&g_locks[i], 0, sizeof(lock_entry_t));
            g_locks[i].in_use = true;
            g_locks[i].refcount = 1;
            return i;
        }
    }
    return 0; /* No free slot */
}

/* Free a lock entry */
/*
 * Directory scans (Examine/ExNext): one per lock and FileInfoBlock, as the
 * scan position lives in the FIB on AmigaOS.  A finished scan stays
 * finished until the next Examine() (AmigaOS 3.1, probe dos/exnextend:
 * Fred Fish DTree calls ExNext() once more after the end).
 */
#define MAX_EXSCANS 64
typedef struct {
    bool in_use;
    bool fresh;         /* Examine()d, no ExNext() yet */
    bool done;
    int lock;
    uint32_t fib;
    DIR *dir;
    uint32_t age;
} exscan_t;
static exscan_t g_exscans[MAX_EXSCANS];
static uint32_t g_exscan_age;

static void exscan_close(exscan_t *x)
{
    if (x->dir)
        closedir(x->dir);
    memset(x, 0, sizeof(*x));
}

void lxa_exscan_reset(void)
{
    for (int i = 0; i < MAX_EXSCANS; i++)
        if (g_exscans[i].in_use)
            exscan_close(&g_exscans[i]);
    g_exscan_age = 0;
}

static void exscan_drop_lock(int lock)
{
    for (int i = 0; i < MAX_EXSCANS; i++)
        if (g_exscans[i].in_use && g_exscans[i].lock == lock)
            exscan_close(&g_exscans[i]);
}

static exscan_t *exscan_find(int lock, uint32_t fib)
{
    exscan_t *fresh = NULL;
    for (int i = 0; i < MAX_EXSCANS; i++) {
        exscan_t *x = &g_exscans[i];
        if (!x->in_use || x->lock != lock)
            continue;
        if (x->fib == fib)
            return x;
        if (x->fresh && !fresh)
            fresh = x;
    }
    if (fresh)              /* Examine() with one FIB, ExNext() with another */
        fresh->fib = fib;
    return fresh;
}

static exscan_t *exscan_new(int lock, uint32_t fib, const char *path)
{
    exscan_t *x = NULL;
    for (int i = 0; i < MAX_EXSCANS && !x; i++)
        if (!g_exscans[i].in_use)
            x = &g_exscans[i];
    if (!x) {               /* all taken: the oldest goes */
        x = &g_exscans[0];
        for (int i = 1; i < MAX_EXSCANS; i++)
            if (g_exscans[i].age < x->age)
                x = &g_exscans[i];
        exscan_close(x);
    }
    x->in_use = true;
    x->fresh = true;
    x->lock = lock;
    x->fib = fib;
    x->dir = opendir(path);
    x->age = ++g_exscan_age;
    return x;
}

static void _lock_free(int lock_id)
{
    lock_id = _lock_index((uint32_t)lock_id);
    if (lock_id <= 0 || lock_id >= MAX_LOCKS) return;
    if (!g_locks[lock_id].in_use) return;
    
    if (g_locks[lock_id].dir) {
        closedir(g_locks[lock_id].dir);
        g_locks[lock_id].dir = NULL;
    }
    exscan_drop_lock(lock_id);
    g_locks[lock_id].in_use = false;
}

/* Get lock entry */
static lock_entry_t *_lock_get(int lock_id)
{
    lock_id = _lock_index((uint32_t)lock_id);
    if (lock_id <= 0 || lock_id >= MAX_LOCKS) return NULL;
    if (!g_locks[lock_id].in_use) return NULL;
    return &g_locks[lock_id];
}

const char *_dos_lock_path(uint32_t lock_id)
{
    lock_entry_t *lock = _lock_get(lock_id);

    return lock ? lock->linux_path : NULL;
}

static uint64_t _record_lock_end(uint64_t offset, uint64_t length)
{
    if (length > UINT64_MAX - offset)
    {
        return UINT64_MAX;
    }

    return offset + length;
}

static bool _record_locks_overlap(uint64_t offset_a, uint64_t length_a,
                                  uint64_t offset_b, uint64_t length_b)
{
    uint64_t end_a;
    uint64_t end_b;

    if (length_a == 0 || length_b == 0)
    {
        return false;
    }

    end_a = _record_lock_end(offset_a, length_a);
    end_b = _record_lock_end(offset_b, length_b);

    return offset_a < end_b && offset_b < end_a;
}

static int _record_lock_alloc(void)
{
    for (int i = 0; i < MAX_RECORD_LOCKS; i++)
    {
        if (!g_record_locks[i].in_use)
        {
            memset(&g_record_locks[i], 0, sizeof(g_record_locks[i]));
            g_record_locks[i].in_use = true;
            return i;
        }
    }

    return -1;
}

static int _record_lock_find_conflict(dev_t dev, ino_t ino, uint32_t owner_fh68k,
                                      uint64_t offset, uint64_t length, bool exclusive)
{
    for (int i = 0; i < MAX_RECORD_LOCKS; i++)
    {
        record_lock_entry_t *entry = &g_record_locks[i];

        if (!entry->in_use)
        {
            continue;
        }

        if (entry->dev != dev || entry->ino != ino)
        {
            continue;
        }

        if (entry->owner_fh68k == owner_fh68k)
        {
            continue;
        }

        if (!_record_locks_overlap(entry->offset, entry->length, offset, length))
        {
            continue;
        }

        if (entry->exclusive || exclusive)
        {
            return i;
        }
    }

    return -1;
}

static bool _record_lock_add(dev_t dev, ino_t ino, uint32_t owner_fh68k,
                             uint64_t offset, uint64_t length, bool exclusive)
{
    int slot = _record_lock_alloc();

    if (slot < 0)
    {
        return false;
    }

    g_record_locks[slot].dev = dev;
    g_record_locks[slot].ino = ino;
    g_record_locks[slot].owner_fh68k = owner_fh68k;
    g_record_locks[slot].offset = offset;
    g_record_locks[slot].length = length;
    g_record_locks[slot].exclusive = exclusive;

    return true;
}

static bool _record_lock_remove(dev_t dev, ino_t ino, uint32_t owner_fh68k,
                                 uint64_t offset, uint64_t length)
{
    for (int i = 0; i < MAX_RECORD_LOCKS; i++)
    {
        record_lock_entry_t *entry = &g_record_locks[i];

        if (!entry->in_use)
        {
            continue;
        }

        if (entry->dev != dev || entry->ino != ino)
        {
            continue;
        }

        if (entry->owner_fh68k != owner_fh68k)
        {
            continue;
        }

        if (entry->offset != offset || entry->length != length)
        {
            continue;
        }

        entry->in_use = false;
        return true;
    }

    return false;
}

/*
 * AmigaDOS lock semantics: an exclusive (ACCESS_WRITE) lock conflicts with
 * every other lock on the same object, shared locks coexist.  Returns true
 * when a new lock of 'mode' on (dev, ino) would collide (ERROR_OBJECT_IN_USE).
 */
/*
 * Open regular files take part in the same scheme (verified on AmigaOS 3.1):
 * MODE_NEWFILE holds an exclusive lock, MODE_OLDFILE/MODE_READWRITE and
 * OpenFromLock() of a shared lock hold a shared one.
 */
#define MAX_OPEN_FILES 256

typedef struct
{
    bool     in_use;
    uint32_t fh68k;
    int      fd;
    dev_t    dev;
    ino_t    ino;
    bool     exclusive;
    char    *path;      /* host path it was opened with */
} open_file_entry_t;

static open_file_entry_t g_open_files[MAX_OPEN_FILES];

static void _open_file_register(uint32_t fh68k, int fd, bool exclusive, const char *path)
{
    struct stat st;

    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
        return;

    for (int i = 0; i < MAX_OPEN_FILES; i++)
    {
        if (!g_open_files[i].in_use)
        {
            g_open_files[i].in_use = true;
            g_open_files[i].fh68k = fh68k;
            g_open_files[i].fd = fd;
            g_open_files[i].dev = st.st_dev;
            g_open_files[i].ino = st.st_ino;
            g_open_files[i].exclusive = exclusive;
            g_open_files[i].path = strdup(path);
            return;
        }
    }
}

static open_file_entry_t *_open_file_find(uint32_t fh68k)
{
    for (int i = 0; i < MAX_OPEN_FILES; i++)
    {
        if (g_open_files[i].in_use && g_open_files[i].fh68k == fh68k)
            return &g_open_files[i];
    }
    return NULL;
}

/* Returns the handle the file was opened with: ACTION_END names only the
 * host file (Phase 279). */
static uint32_t _open_file_unregister(uint32_t fh68k, int fd)
{
    for (int i = 0; i < MAX_OPEN_FILES; i++)
    {
        if (g_open_files[i].in_use && g_open_files[i].fd == fd)
        {
            g_open_files[i].in_use = false;
            free(g_open_files[i].path);
            g_open_files[i].path = NULL;
            return g_open_files[i].fh68k;
        }
    }
    return fh68k;
}

/* true when an access of the given kind to (dev, ino) collides with an
 * existing lock or open file; skip_lock / skip_fh exclude the object
 * whose own mode is being changed */
static int _lock_index(uint32_t id);
static bool _object_in_use(dev_t dev, ino_t ino, bool exclusive, uint32_t skip_lock, uint32_t skip_fh)
{
    for (int i = 1; i < MAX_LOCKS; i++)
    {
        lock_entry_t *entry = &g_locks[i];
        struct stat st;

        if (!entry->in_use || (skip_lock && i == _lock_index(skip_lock)))
            continue;
        if (!exclusive && entry->access_mode != EXCLUSIVE_LOCK)
            continue;
        if (stat(entry->linux_path, &st) != 0)
            continue;
        if (st.st_dev == dev && st.st_ino == ino)
            return true;
    }

    for (int i = 0; i < MAX_OPEN_FILES; i++)
    {
        open_file_entry_t *entry = &g_open_files[i];

        if (!entry->in_use || entry->fh68k == skip_fh)
            continue;
        if (!exclusive && !entry->exclusive)
            continue;
        if (entry->dev == dev && entry->ino == ino)
            return true;
    }

    return false;
}

static bool _lock_collides(dev_t dev, ino_t ino, int32_t mode)
{
    return _object_in_use(dev, ino, mode == EXCLUSIVE_LOCK, 0, 0);
}

static bool _dos_lock_info_from_fh(uint32_t fh68k, dev_t *dev_out, ino_t *ino_out)
{
    int fd;
    int kind;
    struct stat st;

    if (fh68k == 0 || !dev_out || !ino_out)
    {
        return false;
    }

    kind = m68k_read_memory_32(fh68k + 32);
    fd = m68k_read_memory_32(fh68k + 36);

    if (kind != FILE_KIND_REGULAR)
    {
        return false;
    }

    if (fstat(fd, &st) != 0)
    {
        return false;
    }

    *dev_out = st.st_dev;
    *ino_out = st.st_ino;
    return true;
}

bool _dos_change_mode(uint32_t type, uint32_t object, int32_t new_mode, uint32_t err68k)
{
    dev_t dev;
    ino_t ino;
    lock_entry_t *lock;
    uint32_t fh68k;
    uint32_t lock_id;
    uint32_t err = 0;

    DPRINTF(LOG_DEBUG,
            "lxa: _dos_change_mode(): type=%u object=0x%08x new_mode=%d err=0x%08x\n",
            type, object, new_mode, err68k);

    if (type != CHANGE_LOCK && type != CHANGE_FH)
    {
        err = ERROR_BAD_NUMBER;
        goto fail;
    }

    if (new_mode != SHARED_LOCK && new_mode != EXCLUSIVE_LOCK)
    {
        err = ERROR_BAD_NUMBER;
        goto fail;
    }

    if (type == CHANGE_FH)
    {
        fh68k = object << 2;
        if (!_dos_lock_info_from_fh(fh68k, &dev, &ino))
        {
            err = ERROR_OBJECT_WRONG_TYPE;
            goto fail;
        }
    }
    else
    {
        lock_id = object;
        lock = _lock_get(lock_id);
        if (!lock)
        {
            err = ERROR_INVALID_LOCK;
            goto fail;
        }

        {
            struct stat st;
            if (stat(lock->linux_path, &st) != 0)
            {
                err = errno2Amiga();
                goto fail;
            }
            dev = st.st_dev;
            ino = st.st_ino;
        }
    }

    if (new_mode == EXCLUSIVE_LOCK &&
        _object_in_use(dev, ino, true,
                       type == CHANGE_LOCK ? object : 0,
                       type == CHANGE_FH ? fh68k : 0))
    {
        err = ERROR_OBJECT_IN_USE;
        goto fail;
    }

    if (type == CHANGE_FH)
    {
        open_file_entry_t *entry = _open_file_find(fh68k);

        if (entry)
            entry->exclusive = (new_mode == EXCLUSIVE_LOCK);
        DPRINTF(LOG_DEBUG, "lxa: _dos_change_mode(): fh change accepted\n");
    }
    else
    {
        lock = _lock_get(object);
        if (!lock)
        {
            err = ERROR_INVALID_LOCK;
            goto fail;
        }

        lock->access_mode = new_mode;
        if (_lock_index(object) > 0 && object >= MAX_LOCKS)
            m68k_write_memory_32((object << 2) + 8, (uint32_t)(new_mode == EXCLUSIVE_LOCK ? -1 : -2));
        DPRINTF(LOG_DEBUG, "lxa: _dos_change_mode(): lock %u access now %d\n", object, new_mode);
    }

    if (err68k)
    {
        m68k_write_memory_32(err68k, 0);
    }

    return true;

fail:
    if (err68k)
    {
        m68k_write_memory_32(err68k, err);
    }

    DPRINTF(LOG_DEBUG, "lxa: _dos_change_mode(): fail err=%u\n", err);
    return false;
}

static void _record_lock_release_all(uint32_t owner_fh68k)
{
    for (int i = 0; i < MAX_RECORD_LOCKS; i++)
    {
        if (g_record_locks[i].in_use && g_record_locks[i].owner_fh68k == owner_fh68k)
        {
            g_record_locks[i].in_use = false;
        }
    }
}

/*
 * Check if a List is empty by examining its lh_Head pointer.
 * An empty List has lh_Head pointing to &lh_Tail (list_addr + 4).
 * A non-empty List has lh_Head pointing to the first Node, whose
 * ln_Succ is not NULL.
 */
bool is_list_empty(uint32_t list_addr)
{
    uint32_t lh_Head = m68k_read_memory_32(list_addr);      // lh_Head at offset 0
    uint32_t lh_Tail_addr = list_addr + 4;                  // &lh_Tail is at offset 4
    return lh_Head == lh_Tail_addr;
}

/*
 * Check if there are other tasks running besides the current one.
 * Returns true if there are tasks in TaskReady or TaskWait.
 */
/* Tasks held by exec's default trap handler (Software Failure) are dead:
 * they never run again and must not keep the emulation alive. */
#define MAX_HELD_TASKS 32
static uint32_t g_held_tasks[MAX_HELD_TASKS];
static int g_num_held_tasks;

void lxa_note_held_task(uint32_t task)
{
    if (task && g_num_held_tasks < MAX_HELD_TASKS)
        g_held_tasks[g_num_held_tasks++] = task;
}

void lxa_reset_held_tasks(void)
{
    g_num_held_tasks = 0;
}

bool lxa_is_held_task(uint32_t task)
{
    for (int i = 0; i < g_num_held_tasks; i++)
        if (g_held_tasks[i] == task)
            return true;
    return false;
}

/* true if the list holds a task that is not held; only processes count, or all */
static bool list_has_live_task(uint32_t list, bool processes)
{
    int guard = 0;
    for (uint32_t n = m68k_read_memory_32(list); n && m68k_read_memory_32(n) && guard < 1024;
         n = m68k_read_memory_32(n), guard++)
        if (!lxa_is_held_task(n) && (!processes || m68k_read_memory_8(n + 8) == 13))   /* ln_Type, NT_PROCESS */
            return true;
    return false;
}

bool other_tasks_running(void)
{
    uint32_t sysbase = m68k_read_memory_32(4);  // SysBase at address 4
    
    bool ready_empty = !list_has_live_task(sysbase + EXECBASE_TASKREADY, false);
    bool wait_empty = !list_has_live_task(sysbase + EXECBASE_TASKWAIT, false);
    
    DPRINTF(LOG_DEBUG, "*** other_tasks_running: sysbase=0x%08x, TaskReady empty=%d, TaskWait empty=%d\n",
            sysbase, ready_empty, wait_empty);
    
    if (!ready_empty)
        return true;
    if (!wait_empty)
        return true;
    
    return false;
}

bool lxa_is_live_task(uint32_t task)
{
    uint32_t sysbase = m68k_read_memory_32(4);
    static const int lists[] = {EXECBASE_TASKREADY, EXECBASE_TASKWAIT};

    if (lxa_is_held_task(task))
        return false;
    if (m68k_read_memory_32(sysbase + EXECBASE_THISTASK) == task)
        return true;
    for (int i = 0; i < 2; i++)
    {
        int guard = 0;
        for (uint32_t n = m68k_read_memory_32(sysbase + lists[i]); n && m68k_read_memory_32(n) && guard < 1024;
             n = m68k_read_memory_32(n), guard++)
            if (n == task)
                return true;
    }
    return false;
}

bool other_processes_running(void)
{
    uint32_t sysbase = m68k_read_memory_32(4);

    return list_has_live_task(sysbase + EXECBASE_TASKREADY, true) ||
           list_has_live_task(sysbase + EXECBASE_TASKWAIT, true);
}


char *_mgetstr (uint32_t address)
{
    uint8_t *p = lxa_ram_ptr(address, 1);

    if (p)
        return (char *) p;
    if ((address >= ROM_START) && (address <= ROM_END))
        return (char *) &g_rom[address - ROM_START];
    return NULL;
}

/* set by _dos_path2linux() when the path names a device/assign the VFS
 * does not know: the host operation then fails and errno2Amiga() reports
 * ERROR_DEVICE_NOT_MOUNTED, as AmigaOS does */
static bool g_path_unknown_device = false;

/* Is what stands before the ':' a drive, a volume or an assign? */
static bool _path_has_known_device (const char *amiga_path)
{
    const char *colon = strchr (amiga_path, ':');
    char dev[64];

    if (!colon || colon == amiga_path)
        return true;
    snprintf (dev, sizeof(dev), "%.*s", (int)(colon - amiga_path), amiga_path);
    return vfs_assign_exists (dev) || vfs_device_of_volume (dev) || vfs_get_drive_path (dev);
}

/* The host path of an Amiga path, for a host operation.  A path that does
 * not exist becomes a host path with which every operation fails the same
 * way (ENOENT or ENOTDIR): never one made from the Amiga path, which could
 * lie anywhere on the host. */
static bool _dos_host_path (const char *amiga_path, char *linux_path, int buf_len, bool follow)
{
    g_path_unknown_device = false;

    if (follow ? vfs_resolve_path (amiga_path, linux_path, buf_len) : vfs_resolve_name (amiga_path, linux_path, buf_len))
    {
        DPRINTF (LOG_DEBUG, "lxa: _dos_path2linux: %s -> %s\n", amiga_path, linux_path);
        return true;
    }
    snprintf (linux_path, buf_len, "%s", errno == ENOTDIR ? "/dev/null/" : "");
    g_path_unknown_device = !_path_has_known_device (amiga_path);
    DPRINTF (LOG_DEBUG, "lxa: _dos_path2linux: no path %s\n", amiga_path);
    return false;
}

static bool _dos_path2linux (const char *amiga_path, char *linux_path, int buf_len)
{
    return _dos_host_path (amiga_path, linux_path, buf_len, true);
}

/* ... for an operation on a link itself, not on what it leads to */
static bool _dos_name2linux (const char *amiga_path, char *linux_path, int buf_len)
{
    return _dos_host_path (amiga_path, linux_path, buf_len, false);
}

/* "x/": the name without that slash.  Not "x//", "/" and "x:/", which are the
 * drawer above. */
static bool _cut_slash (const char *amiga_path, char *name)
{
    size_t len = strlen (amiga_path);

    snprintf (name, PATH_MAX, "%s", amiga_path);
    if (len < 2 || len >= PATH_MAX || amiga_path[len - 1] != '/' ||
        amiga_path[len - 2] == '/' || amiga_path[len - 2] == ':')
        return false;
    name[len - 1] = 0;
    return true;
}

/* a soft link that a program made to something that does not exist */
static bool _is_dead_link (const char *linux_path)
{
    char text[sizeof(DEAD_LINK) + 1];
    ssize_t n = readlink (linux_path, text, sizeof(text));

    return n == sizeof(DEAD_LINK) - 1 && !memcmp (text, DEAD_LINK, n);
}

/* AmigaDOS error code of the last failed name-based host operation
 * (Lock, CreateDir, DeleteFile, Rename, ParentDir), read back by the ROM via
 * EMU_CALL_DOS_LASTERROR so IoErr() reports what the handler would. */
static uint32_t g_dos_last_error;

uint32_t _dos_last_error(void)
{
    return g_dos_last_error;
}

int errno2Amiga (void)
{
    if (g_path_unknown_device)
    {
        g_path_unknown_device = false;
        if (errno == ENOENT)
            return ERROR_DEVICE_NOT_MOUNTED;
    }

    switch (errno)
    {
        case 0:         return 0;
        case ENOENT:    return ERROR_OBJECT_NOT_FOUND;
        case ENOTDIR:   return ERROR_OBJECT_WRONG_TYPE; /* a file as a drawer (probe dos/slashnames) */
        case EEXIST:    return ERROR_OBJECT_EXISTS;
        case EACCES:    return ERROR_READ_PROTECTED;
        case EPERM:     return ERROR_READ_PROTECTED;
        case ENOMEM:    return ERROR_NO_FREE_STORE;
        case ENOSPC:    return ERROR_DISK_FULL;
        case EISDIR:    return ERROR_OBJECT_WRONG_TYPE;
        case ENOTEMPTY: return ERROR_DIRECTORY_NOT_EMPTY;
        case EXDEV:     return ERROR_RENAME_ACROSS_DEVICES;
        case ENAMETOOLONG: return ERROR_BAD_STREAM_NAME;
        case EFBIG:     return ERROR_OBJECT_TOO_LARGE;
        case EROFS:     return ERROR_DISK_WRITE_PROTECTED;
        case EMFILE:    /* fall through */
        case ENFILE:    return ERROR_NO_FREE_STORE;
        case EBUSY:     return ERROR_OBJECT_IN_USE;
        case ESPIPE:    return ERROR_SEEK_ERROR;
        case ELOOP:     return ERROR_TOO_MANY_LEVELS;
        default:
            DPRINTF (LOG_WARNING, "lxa: errno2Amiga: unmapped errno %d (%s)\n",
                     errno, strerror(errno));
            return ERROR_ACTION_NOT_KNOWN;
    }
}

void _dos_stdinout_fh (uint32_t fh68k, int is_input)
{
    DPRINTF (LOG_DEBUG, "lxa: _dos_stdinout_fh(): fh68k=0x%08x, is_input=%d\n", fh68k, is_input);
    m68k_write_memory_32 (fh68k+32, FILE_KIND_CONSOLE); // fh_Func3
    m68k_write_memory_32 (fh68k+36, is_input ? STDIN_FILENO : STDOUT_FILENO);     // fh_Args
}

static uint32_t _amiga_protection_path(const char *linux_path, mode_t mode);

/*
 * PRT: (Phase 237, probe dos/prt): AmigaOS 3.1 opens the printer handler
 * in every mode, the handle is interactive, and Lock("PRT:") fails with
 * ERROR_ACTION_NOT_KNOWN.  lxa has no printer: the data is discarded.
 * PAR: and SER: are the same (probe dos/parser); there 3.1 would wait in
 * Write() until somebody switches a printer on, and in Read() for data.  dos
 * reports the discarding as LXA_UNIMPLEMENTED (_dos_Open()).
 */
static bool _is_printer_path(const char *amiga_path)
{
    return !strncasecmp(amiga_path, "PRT:", 4) || !strncasecmp(amiga_path, "PAR:", 4) ||
           !strncasecmp(amiga_path, "SER:", 4);
}

#define MAX_DEVICE_FDS 1024
static uint8_t g_fd_interactive[MAX_DEVICE_FDS];

/*
 * The host file descriptor of an emulated file lives in fh_Args, where
 * programs and lxa's own ROM code see it (and leave it in registers).  So
 * that a run does not depend on what else the host process has open (a
 * GTest driver runs one emulator after another), files get descriptors
 * from LXA_FD_BASE up, and a new run closes those of the run before
 * (Phase 237e: SIGMAth2 behaved differently after another test).
 */
#define LXA_FD_BASE 600
#define LXA_FD_SPAN 400

static int lxa_fd_virtualize(int fd)
{
    int n;
    if (fd < 0 || fd >= LXA_FD_BASE)
        return fd;
    n = fcntl(fd, F_DUPFD_CLOEXEC, LXA_FD_BASE);
    if (n < 0)
        return fd;
    close(fd);
    return n;
}

void lxa_fd_reset(void)
{
    for (int fd = LXA_FD_BASE; fd < LXA_FD_BASE + LXA_FD_SPAN; fd++)
        if (fcntl(fd, F_GETFD) >= 0)
            close(fd);
    memset(g_fd_interactive, 0, sizeof(g_fd_interactive));
    /* the previous run's open files (exclusive opens, keyed by handle
     * addresses that the next run uses again) */
    for (int i = 0; i < MAX_OPEN_FILES; i++)
        free(g_open_files[i].path);
    memset(g_open_files, 0, sizeof(g_open_files));
}

bool _dos_fd_interactive(int fd)
{
    return fd >= 0 && fd < MAX_DEVICE_FDS && g_fd_interactive[fd];
}

/* ends with "//": the drawer itself, for the ROM's names of what is to be made */
static bool _no_name (const char *amiga_path)
{
    size_t len = strlen (amiga_path);

    return len > 1 && amiga_path[len - 1] == '/' && amiga_path[len - 2] == '/';
}

/* 3.1's two handlers differ in the errors for some names, and in what "x/" is to
 * them (probe dos/slashnames) */
static bool _is_on_ram_disk(const char *linux_path)
{
    uint32_t vol = _volume_node_of_path(linux_path);

    return vol && vol == _dos_volume_node(vfs_volume_of("RAM"));
}

int _dos_open (uint32_t path68k, uint32_t accessMode, uint32_t fh68k)
{
    char *amiga_path = _mgetstr(path68k);
    char lxpath[PATH_MAX];

    DPRINTF (LOG_DEBUG, "lxa: _dos_open(): amiga_path=%s\n", amiga_path);
    LPRINTF (LOG_INFO, "lxa: _dos_open(): amiga_path=%s\n", amiga_path);

    if (!strncasecmp (amiga_path, "CONSOLE:", 8) || (amiga_path[0]=='*'))
    {
        _dos_stdinout_fh (fh68k, 0);
        /* the console is not what stdout was redirected to: as on a 3.1
         * shell, what is written to "*" does not end up in the file */
        if (!g_library_mode)
            m68k_write_memory_32 (fh68k+36, STDERR_FILENO);     // fh_Args
    }
    else if (!strncasecmp (amiga_path, "CON:", 4) || !strncasecmp (amiga_path, "RAW:", 4))
    {
        /* CON:/RAW: window - mark as console, m68k side will handle the rest */
        /* We set FILE_KIND_CON to indicate this needs special handling */
        m68k_write_memory_32 (fh68k+32, FILE_KIND_CON);     // fh_Func3 = FILE_KIND_CON
        m68k_write_memory_32 (fh68k+36, 0);                 // fh_Args = 0 (will be set later)
        /* (RAW: is recognised by the m68k side; fh_Buf belongs to dos
         * buffering and must stay 0 here - a byte written into it made
         * every RAW: Open() corrupt memory) */
        DPRINTF (LOG_DEBUG, "lxa: _dos_open(): CON:/RAW: window, path=%s\n", amiga_path);
    }
    else if (_is_printer_path (amiga_path))
    {
        int fd = lxa_fd_virtualize(open ("/dev/null", O_RDWR));
        if (fd < 0)
        {
            m68k_write_memory_32 (fh68k+40, ERROR_NO_FREE_STORE);
            return ERROR_NO_FREE_STORE;
        }
        if (fd < MAX_DEVICE_FDS)
            g_fd_interactive[fd] = 1;
        m68k_write_memory_32 (fh68k+36, fd);                // fh_Args
        m68k_write_memory_32 (fh68k+32, FILE_KIND_DISCARD); // fh_Func3: dos reports it
        return 0;
    }
    else
    {
        // FIXME: amiga paths are case insensitive!
        _dos_path2linux (amiga_path, lxpath, PATH_MAX);
        DPRINTF (LOG_DEBUG, "lxa: _dos_open(): lxpath=%s\n", lxpath);

        /* "file/" is the file, if there is one (probes dos/slashfile, dos/slashnames) */
        char name[PATH_MAX];
        bool slash = _cut_slash (amiga_path, name);

        if (slash)
        {
            struct stat st;
            int amiga_err = 0;

            _dos_path2linux (name, lxpath, PATH_MAX);
            if (stat (lxpath, &st) != 0)
                amiga_err = errno2Amiga ();
            else if (S_ISREG (st.st_mode) && accessMode == MODE_NEWFILE && _is_on_ram_disk (lxpath))
                amiga_err = ERROR_INVALID_COMPONENT_NAME;
            if (amiga_err)
            {
                m68k_write_memory_32 (fh68k+40, amiga_err);  // fh_Arg2
                return amiga_err;
            }
        }

        if (_is_dead_link (lxpath))
        {
            /* 3.1 on a disk: the name is taken, and there is nothing */
            int amiga_err = accessMode == MODE_OLDFILE ? ERROR_OBJECT_NOT_FOUND : ERROR_OBJECT_EXISTS;

            m68k_write_memory_32 (fh68k+40, amiga_err);  // fh_Arg2
            return amiga_err;
        }

        int flags = 0;
        mode_t mode = 0644;

        switch (accessMode)
        {
            case MODE_NEWFILE:
                flags = O_CREAT | O_TRUNC | O_RDWR;
                break;
            case MODE_OLDFILE:
                /* MODE_OLDFILE opens an existing file for reading AND
                 * writing (RKRM; verified on AmigaOS 3.1).  Fall back to
                 * read-only when the host denies write access. */
                flags = O_RDWR;
                break;
            case MODE_READWRITE:
                flags = O_CREAT | O_RDWR;
                break;
            default:
                assert(FALSE);
        }

        {
            struct stat st;

            if (stat (lxpath, &st) == 0 && S_ISDIR (st.st_mode))
            {
                /* a directory cannot be opened as a file (AmigaOS 3.1) */
                int amiga_err = accessMode != MODE_NEWFILE || !_is_on_ram_disk (lxpath) ? ERROR_OBJECT_WRONG_TYPE :
                                slash || _no_name (amiga_path) ? ERROR_INVALID_COMPONENT_NAME :
                                ERROR_OBJECT_EXISTS;

                m68k_write_memory_32 (fh68k+40, amiga_err);  // fh_Arg2
                return amiga_err;
            }

            if (stat (lxpath, &st) == 0 && S_ISREG (st.st_mode) &&
                _object_in_use (st.st_dev, st.st_ino, accessMode == MODE_NEWFILE, 0, 0))
            {
                m68k_write_memory_32 (fh68k+40, ERROR_OBJECT_IN_USE);  // fh_Arg2
                return ERROR_OBJECT_IN_USE;
            }

            /* MODE_NEWFILE replaces the file: refused when it is protected
             * from deletion (AmigaOS 3.1, Tests/Probes/dos/locks) */
            if (accessMode == MODE_NEWFILE && stat (lxpath, &st) == 0 && S_ISREG (st.st_mode) &&
                (_amiga_protection_path (lxpath, st.st_mode) & FIBF_DELETE))
            {
                m68k_write_memory_32 (fh68k+40, ERROR_DELETE_PROTECTED);  // fh_Arg2
                return ERROR_DELETE_PROTECTED;
            }
        }

        int fd = open (lxpath, flags, mode);
        if (fd < 0 && accessMode == MODE_OLDFILE &&
            (errno == EACCES || errno == EROFS || errno == ETXTBSY || errno == EISDIR || errno == EPERM))
            fd = open (lxpath, O_RDONLY, mode);
        int err = errno;

        LPRINTF (LOG_DEBUG, "lxa: _dos_open(): open() result: fd=%d, err=%d\n", fd, err);

        if (fd >= 0)
        {
            fd = lxa_fd_virtualize(fd);
            m68k_write_memory_32 (fh68k+36, fd);                // fh_Args
            m68k_write_memory_32 (fh68k+32, FILE_KIND_REGULAR); // fh_Func3
            if (strncasecmp (amiga_path, "NIL:", 4))            // it has no handler
                m68k_write_memory_32 (fh68k+8, _volume_port (_volume_node_of_path (lxpath)));    // fh_Type
            _open_file_register (fh68k, fd, accessMode == MODE_NEWFILE, lxpath);
            return 0;  // Success
        }
        else
        {
            int amiga_err = errno2Amiga();
            m68k_write_memory_32 (fh68k+40, amiga_err);  // fh_Arg2 = error code
            return amiga_err;
        }
    }

    return 0;
}

bool g_console_stdin_detached = false;

/* Number of bytes of [addr, addr+len) that lie in emulated RAM (or ROM when
 * only reading): Read()/Write() buffers come from the emulated program and
 * must never make the host access memory outside g_ram/g_rom. */
static uint32_t _dos_buffer_span(uint32_t addr, uint32_t len, bool for_write_into)
{
    uint32_t avail = lxa_ram_avail(addr);

    if (avail)
        return len < avail ? len : avail;
    if (!for_write_into && addr >= ROM_START && addr <= ROM_END)
        return len < (uint32_t)(ROM_END - addr + 1) ? len : (uint32_t)(ROM_END - addr + 1);
    return 0;
}

int _dos_read (uint32_t fh68k, uint32_t buf68k, uint32_t len68k)
{
    DPRINTF (LOG_DEBUG, "lxa: _dos_read(): fh=0x%08x, buf68k=0x%08x, len68k=%d\n", fh68k, buf68k, len68k);

    int fd = m68k_read_memory_32 (fh68k+36);
    int kind = m68k_read_memory_32 (fh68k+32);
    DPRINTF (LOG_DEBUG, "                  -> fd = %d\n", fd);

    if ((int32_t)len68k < 0)
        len68k = 0;
    if (len68k && !(len68k = _dos_buffer_span(buf68k, len68k, true)))
    {
        m68k_write_memory_32 (fh68k + 40, ERROR_BAD_NUMBER);   /* fh_Arg2 */
        return -1;
    }
    void *buf = len68k ? _mgetstr (buf68k) : NULL;
    if (kind == FILE_KIND_CONSOLE && !lxa_host_console_input_empty())
    {
        uint8_t *dst = (uint8_t *)buf;
        uint32_t count = 0;

        while (count < len68k)
        {
            int ch = lxa_host_console_input_pop();

            if (ch < 0)
                break;

            dst[count++] = (uint8_t)ch;

            if (ch == '\r' || ch == '\n')
                break;
        }

        return (int)count;
    }

    /* liblxa (test drivers, pylxa) never reads the host's stdin: console
     * input comes only from the injection queue, and an empty queue reads
     * as end-of-file.  Otherwise a test would block on whatever stdin the
     * harness happened to inherit (a pipe under ctest). */
    if (kind == FILE_KIND_CONSOLE && g_console_stdin_detached)
        return 0;

    if (kind == FILE_KIND_CONSOLE)
        fd = STDIN_FILENO;      /* also of a handle on "*" */

    /* the whole emulation waits for the input: a signal must end it */
    if (!g_library_mode)
    {
        struct pollfd p = { .fd = fd, .events = POLLIN };

        while (fd >= 0 && poll (&p, 1, 200) <= 0)
            if (lxa_cli_must_end())
            {
                vclock_end_timeslice();
                return 0;
            }
    }

    ssize_t l;
    do
        l = read (fd, buf, len68k);
    while (l < 0 && errno == EINTR);

    if (l<0)
        m68k_write_memory_32 (fh68k+40, errno2Amiga()); // fh_Arg2
    DPRINTF(LOG_DEBUG, "lxa: _dos_read(): fd=%d len=%d result=%zd\n", fd, len68k, l);

    return l;
}

int _dos_seek (uint32_t fh68k, int32_t position, int32_t mode)
{
    /* dos.library Seek(): returns the position *before* the seek, or -1
     * with IoErr() ERROR_SEEK_ERROR for an invalid mode or a target outside
     * the file (seeking past the end is an error on AmigaOS, unlike lseek) */
    DPRINTF (LOG_DEBUG, "lxa: _dos_seek(): fh=0x%08x, position=0x%08x, mode=%d\n", fh68k, position, mode);

    int fd = m68k_read_memory_32 (fh68k+36);
    off_t old = lseek (fd, 0, SEEK_CUR);
    off_t base;
    struct stat st;

    if (old < 0)
    {
        m68k_write_memory_32 (fh68k+40, errno2Amiga()); // fh_Arg2
        return -1;
    }

    switch (mode)
    {
        case OFFSET_BEGINNING: base = 0; break;
        case OFFSET_CURRENT  : base = old; break;
        case OFFSET_END      :
            if (fstat (fd, &st) < 0)
            {
                m68k_write_memory_32 (fh68k+40, errno2Amiga());
                return -1;
            }
            base = st.st_size;
            break;
        default:
            m68k_write_memory_32 (fh68k+40, ERROR_SEEK_ERROR);
            return -1;
    }

    off_t target = base + position;
    if (target < 0 || (fstat (fd, &st) == 0 && S_ISREG (st.st_mode) && target > st.st_size))
    {
        m68k_write_memory_32 (fh68k+40, ERROR_SEEK_ERROR);
        return -1;
    }

    if (lseek (fd, target, SEEK_SET) < 0)
    {
        m68k_write_memory_32 (fh68k+40, errno2Amiga());
        return -1;
    }

    return old;
}

int _dos_setfilesize(uint32_t fh68k, int32_t offset, int32_t mode)
{
    int fd = m68k_read_memory_32(fh68k + 36);
    off_t base;
    off_t new_size;

    DPRINTF(LOG_DEBUG, "lxa: _dos_setfilesize(): fh=0x%08x, offset=%d, mode=%d\n",
            fh68k, offset, mode);

    switch (mode)
    {
        case OFFSET_BEGINNING:
            base = 0;
            break;

        case OFFSET_CURRENT:
            base = lseek(fd, 0, SEEK_CUR);
            break;

        case OFFSET_END:
        {
            /* the size, without moving the file position */
            struct stat st;
            base = fstat(fd, &st) == 0 ? st.st_size : -1;
            break;
        }

        default:
            errno = EINVAL;
            m68k_write_memory_32(fh68k + 40, errno2Amiga());
            return -1;
    }

    if (base < 0)
    {
        m68k_write_memory_32(fh68k + 40, errno2Amiga());
        return -1;
    }

    new_size = base + offset;
    if (new_size < 0)
    {
        errno = EINVAL;
        m68k_write_memory_32(fh68k + 40, errno2Amiga());
        return -1;
    }

    if (ftruncate(fd, new_size) != 0)
    {
        m68k_write_memory_32(fh68k + 40, errno2Amiga());
        return -1;
    }

    /* a position behind the new end moves to the end (autodoc) */
    if (lseek(fd, 0, SEEK_CUR) > new_size)
        lseek(fd, new_size, SEEK_SET);

    return (int)new_size;
}

static int trackdisk_errno_to_td_error(void)
{
    switch (errno)
    {
        case 0:
            return 0;
        case ENOENT:
        case ENODEV:
            return TDERR_DISKCHANGED_HOST;
        case EROFS:
        case EACCES:
        case EPERM:
            return TDERR_WRITEPROT_HOST;
        case ENOMEM:
            return TDERR_NOMEM_HOST;
        case EINVAL:
            return TDERR_BADSECPREAMBLE_HOST;
        case EIO:
            return TDERR_NOTSPECIFIED_HOST;
        default:
            return TDERR_NOTSPECIFIED_HOST;
    }
}

static int trackdisk_unit_path(uint32_t unit, char *path, size_t path_size)
{
    char drive_name[8];
    const char *drive_path;
    struct stat st;
    DIR *dir;
    struct dirent *de;

    snprintf(drive_name, sizeof(drive_name), "DF%u", unit);
    drive_path = vfs_get_drive_path(drive_name);
    if (!drive_path)
        return TDERR_DISKCHANGED_HOST;

    if (stat(drive_path, &st) != 0)
        return trackdisk_errno_to_td_error();

    if (S_ISREG(st.st_mode))
    {
        strncpy(path, drive_path, path_size - 1);
        path[path_size - 1] = '\0';
        return 0;
    }

    if (!S_ISDIR(st.st_mode))
        return TDERR_DISKCHANGED_HOST;

    dir = opendir(drive_path);
    if (!dir)
        return trackdisk_errno_to_td_error();

    while ((de = readdir(dir)) != NULL)
    {
        size_t len = strlen(de->d_name);
        if (len >= 4 && strcasecmp(de->d_name + len - 4, ".adf") == 0)
        {
            snprintf(path, path_size, "%s/%s", drive_path, de->d_name);
            closedir(dir);
            return 0;
        }
    }

    closedir(dir);
    return TDERR_DISKCHANGED_HOST;
}

static int trackdisk_check_bounds(off_t file_size, uint32_t offset, uint32_t length)
{
    uint64_t end = (uint64_t)offset + (uint64_t)length;

    if (end > (uint64_t)file_size)
        return TDERR_TOOFEWSECS_HOST;

    return 0;
}

int _trackdisk_read(uint32_t unit, uint32_t data_ptr, uint32_t length, uint32_t offset, uint32_t is_ext)
{
    char path[PATH_MAX];
    int fd;
    struct stat st;
    uint32_t i;
    int error;
    (void)is_ext;

    error = trackdisk_unit_path(unit, path, sizeof(path));
    if (error != 0)
        return error;

    fd = open(path, O_RDONLY);
    if (fd < 0)
        return trackdisk_errno_to_td_error();

    if (fstat(fd, &st) != 0)
    {
        error = trackdisk_errno_to_td_error();
        close(fd);
        return error;
    }

    error = trackdisk_check_bounds(st.st_size, offset, length);
    if (error != 0)
    {
        close(fd);
        return error;
    }

    if (lseek(fd, (off_t)offset, SEEK_SET) < 0)
    {
        error = trackdisk_errno_to_td_error();
        close(fd);
        return error;
    }

    for (i = 0; i < length; i++)
    {
        unsigned char byte;
        ssize_t n = read(fd, &byte, 1);
        if (n != 1)
        {
            close(fd);
            return (n < 0) ? trackdisk_errno_to_td_error() : TDERR_TOOFEWSECS_HOST;
        }
        m68k_write_memory_8(data_ptr + i, byte);
    }

    close(fd);
    return 0;
}

int _trackdisk_write(uint32_t unit, uint32_t data_ptr, uint32_t length, uint32_t offset, uint32_t is_ext)
{
    char path[PATH_MAX];
    int fd;
    struct stat st;
    uint32_t i;
    int error;
    (void)is_ext;

    error = trackdisk_unit_path(unit, path, sizeof(path));
    if (error != 0)
        return error;

    fd = open(path, O_RDWR);
    if (fd < 0)
        return trackdisk_errno_to_td_error();

    if (fstat(fd, &st) != 0)
    {
        error = trackdisk_errno_to_td_error();
        close(fd);
        return error;
    }

    error = trackdisk_check_bounds(st.st_size, offset, length);
    if (error != 0)
    {
        close(fd);
        return error;
    }

    if (lseek(fd, (off_t)offset, SEEK_SET) < 0)
    {
        error = trackdisk_errno_to_td_error();
        close(fd);
        return error;
    }

    for (i = 0; i < length; i++)
    {
        unsigned char byte = (unsigned char)m68k_read_memory_8(data_ptr + i);
        if (write(fd, &byte, 1) != 1)
        {
            error = trackdisk_errno_to_td_error();
            close(fd);
            return error;
        }
    }

    close(fd);
    return 0;
}

int _trackdisk_format(uint32_t unit, uint32_t data_ptr, uint32_t length, uint32_t offset, uint32_t is_ext)
{
    return _trackdisk_write(unit, data_ptr, length, offset, is_ext);
}

int _trackdisk_seek(uint32_t unit, uint32_t offset, uint32_t is_ext)
{
    char path[PATH_MAX];
    int fd;
    struct stat st;
    int error;
    (void)is_ext;

    error = trackdisk_unit_path(unit, path, sizeof(path));
    if (error != 0)
        return error;

    fd = open(path, O_RDONLY);
    if (fd < 0)
        return trackdisk_errno_to_td_error();

    if (fstat(fd, &st) != 0)
    {
        error = trackdisk_errno_to_td_error();
        close(fd);
        return error;
    }

    if ((uint64_t)offset > (uint64_t)st.st_size)
    {
        close(fd);
        return TDERR_SEEKERROR_HOST;
    }

    if (lseek(fd, (off_t)offset, SEEK_SET) < 0)
    {
        error = trackdisk_errno_to_td_error();
        close(fd);
        return error;
    }

    close(fd);
    return 0;
}

/*
 * Phase 16: Console Device Enhancement
 *
 * This implements Amiga console CSI (Control Sequence Introducer) escape sequence
 * translation to ANSI terminal sequences. The Amiga uses 0x9B as CSI, while
 * standard ANSI terminals use ESC[ (0x1B 0x5B).
 *
 * Supported sequences:
 * - Cursor positioning: H (absolute), A/B/C/D (relative), E/F (line start)
 * - Screen/line control: J (erase display), K (erase line), L/M (insert/delete line)
 * - Character control: @ (insert), P (delete)
 * - Scrolling: S (scroll up), T (scroll down)
 * - Text attributes: m (SGR - colors, bold, underline, etc.)
 * - Cursor visibility: p
 * - Window queries: q (reports window size), n (cursor position)
 */


/* Console state for window size queries (used in DPRINTF when debug enabled) */
static int g_console_rows __attribute__((unused)) = 24;
static int g_console_cols __attribute__((unused)) = 80;

/* Parse CSI parameters from buffer, returns number of parameters found */
static int _csi_parse_params(const char *buf, int len, int *params, int max_params)
{
    int num_params = 0;
    int current = 0;
    bool has_digits = false;

    for (int i = 0; i < len && num_params < max_params; i++) {
        char c = buf[i];
        if (c >= '0' && c <= '9') {
            current = current * 10 + (c - '0');
            has_digits = true;
        } else if (c == ';') {
            params[num_params++] = has_digits ? current : 1;
            current = 0;
            has_digits = false;
        } else if (c == ' ' || c == '?' || c == '>') {
            /* Skip intermediate characters */
            continue;
        }
    }
    /* Don't forget the last parameter */
    if (has_digits || num_params > 0) {
        params[num_params++] = has_digits ? current : 1;
    }
    return num_params;
}

/* Check if buffer contains a specific prefix (for sequences like "0 " in "0 p") */
static bool _csi_has_prefix(const char *buf, int len, const char *prefix)
{
    int plen = strlen(prefix);
    if (len < plen)
        return false;
    return strncmp(buf, prefix, plen) == 0;
}

/* Process a complete Amiga CSI sequence and emit ANSI equivalent */
static void _csi_process(const char *buf, int len, char final_byte)
{
    int params[CSI_MAX_PARAMS] = {0};
    int num_params = _csi_parse_params(buf, len, params, CSI_MAX_PARAMS);

    /* Default parameter is 1 for most movement commands */
    int p1 = (num_params >= 1 && params[0] > 0) ? params[0] : 1;
    int p2 = (num_params >= 2 && params[1] > 0) ? params[1] : 1;

    switch (final_byte) {
        /*
         * Cursor Movement
         */
        case 'H':  /* CUP - Cursor Position: CSI row;col H */
        case 'f':  /* HVP - Horizontal/Vertical Position (same as H) */
            if (num_params == 0) {
                /* Home position */
                fputs(CSI "H", stdout);
            } else {
                fprintf(stdout, CSI "%d;%dH", p1, p2);
            }
            break;

        case 'A':  /* CUU - Cursor Up */
            fprintf(stdout, CSI "%dA", p1);
            break;

        case 'B':  /* CUD - Cursor Down */
            fprintf(stdout, CSI "%dB", p1);
            break;

        case 'C':  /* CUF - Cursor Forward (Right) */
            fprintf(stdout, CSI "%dC", p1);
            break;

        case 'D':  /* CUB - Cursor Backward (Left) */
            fprintf(stdout, CSI "%dD", p1);
            break;

        case 'E':  /* CNL - Cursor Next Line */
            fprintf(stdout, CSI "%dE", p1);
            break;

        case 'F':  /* CPL - Cursor Preceding Line */
            fprintf(stdout, CSI "%dF", p1);
            break;

        case 'G':  /* CHA - Cursor Horizontal Absolute (column) */
            fprintf(stdout, CSI "%dG", p1);
            break;

        case 'I':  /* CHT - Cursor Horizontal Tab */
            for (int i = 0; i < p1; i++)
                fputc('\t', stdout);
            break;

        case 'Z':  /* CBT - Cursor Backward Tab */
            /* ANSI supports this directly */
            fprintf(stdout, CSI "%dZ", p1);
            break;

        /*
         * Erase Functions
         */
        case 'J':  /* ED - Erase in Display */
            /* 0 = cursor to end, 1 = start to cursor, 2 = entire display */
            if (num_params == 0 || params[0] == 0) {
                fputs(CSI "J", stdout);  /* Erase to end of display */
            } else {
                fprintf(stdout, CSI "%dJ", params[0]);
            }
            break;

        case 'K':  /* EL - Erase in Line */
            /* 0 = cursor to end, 1 = start to cursor, 2 = entire line */
            if (num_params == 0 || params[0] == 0) {
                fputs(CSI "K", stdout);  /* Erase to end of line */
            } else {
                fprintf(stdout, CSI "%dK", params[0]);
            }
            break;

        /*
         * Insert/Delete
         */
        case 'L':  /* IL - Insert Line(s) */
            fprintf(stdout, CSI "%dL", p1);
            break;

        case 'M':  /* DL - Delete Line(s) */
            fprintf(stdout, CSI "%dM", p1);
            break;

        case '@':  /* ICH - Insert Character(s) */
            fprintf(stdout, CSI "%d@", p1);
            break;

        case 'P':  /* DCH - Delete Character(s) */
            fprintf(stdout, CSI "%dP", p1);
            break;

        /*
         * Scrolling
         */
        case 'S':  /* SU - Scroll Up */
            fprintf(stdout, CSI "%dS", p1);
            break;

        case 'T':  /* SD - Scroll Down */
            fprintf(stdout, CSI "%dT", p1);
            break;

        /*
         * Text Attributes (SGR - Select Graphic Rendition)
         */
        case 'm':
            if (num_params == 0) {
                /* Reset all attributes */
                fputs(CSI "0m", stdout);
            } else {
                /* Build ANSI SGR sequence from Amiga parameters */
                fputs(CSI, stdout);
                for (int i = 0; i < num_params; i++) {
                    int attr = params[i];
                    if (i > 0) fputc(';', stdout);

                    switch (attr) {
                        /* Reset */
                        case 0:  fprintf(stdout, "0"); break;

                        /* Styles */
                        case 1:  fprintf(stdout, "1"); break;   /* Bold */
                        case 2:  fprintf(stdout, "2"); break;   /* Faint/Dim */
                        case 3:  fprintf(stdout, "3"); break;   /* Italic */
                        case 4:  fprintf(stdout, "4"); break;   /* Underline */
                        case 7:  fprintf(stdout, "7"); break;   /* Inverse/Reverse */
                        case 8:  fprintf(stdout, "8"); break;   /* Concealed/Hidden */

                        /* Style off (V36+) */
                        case 22: fprintf(stdout, "22"); break;  /* Normal intensity */
                        case 23: fprintf(stdout, "23"); break;  /* Italic off */
                        case 24: fprintf(stdout, "24"); break;  /* Underline off */
                        case 27: fprintf(stdout, "27"); break;  /* Inverse off */
                        case 28: fprintf(stdout, "28"); break;  /* Concealed off */

                        /* Foreground colors (30-37, 39=default) */
                        case 30: case 31: case 32: case 33:
                        case 34: case 35: case 36: case 37:
                        case 39:
                            fprintf(stdout, "%d", attr);
                            break;

                        /* Background colors (40-47, 49=default) */
                        case 40: case 41: case 42: case 43:
                        case 44: case 45: case 46: case 47:
                        case 49:
                            fprintf(stdout, "%d", attr);
                            break;

                        default:
                            /* Pass through unknown attributes */
                            fprintf(stdout, "%d", attr);
                            break;
                    }
                }
                fputs("m", stdout);
            }
            break;

        /*
         * Cursor Visibility
         */
        case 'p':
            if (_csi_has_prefix(buf, len, "0 ")) {
                /* Cursor invisible */
                fputs(CSI "?25l", stdout);
            } else if (_csi_has_prefix(buf, len, " ") || _csi_has_prefix(buf, len, "1 ")) {
                /* Cursor visible */
                fputs(CSI "?25h", stdout);
            }
            break;

        /*
         * Window Status/Queries
         */
        case 'q':
            if (_csi_has_prefix(buf, len, "0 ")) {
                /* Window Status Request - Amiga expects response:
                 * CSI 1;1;<bottom>;<right> r
                 * We can't inject input, so just log for now */
                DPRINTF(LOG_DEBUG, "lxa: Console window status request (rows=%d, cols=%d)\n",
                        g_console_rows, g_console_cols);
            }
            break;

        case 'n':
            if (num_params >= 1 && params[0] == 6) {
                /* Device Status Report (cursor position query)
                 * Amiga expects response: CSI row;col R
                 * We can't inject input, so just log for now */
                DPRINTF(LOG_DEBUG, "lxa: Console cursor position query\n");
            }
            break;

        /*
         * Tab Control
         */
        case 'W':
            if (_csi_has_prefix(buf, len, "0")) {
                /* Set tab at current position - not directly supported in ANSI */
                DPRINTF(LOG_DEBUG, "lxa: Set tab stop (ignored)\n");
            } else if (_csi_has_prefix(buf, len, "2")) {
                /* Clear tab at current position */
                fputs(CSI "0g", stdout);
            } else if (_csi_has_prefix(buf, len, "5")) {
                /* Clear all tabs */
                fputs(CSI "3g", stdout);
            }
            break;

        /*
         * Mode Control
         */
        case 'h':  /* SM - Set Mode */
            if (_csi_has_prefix(buf, len, "20")) {
                /* Set LF mode (LF acts as CR+LF) - not directly translatable */
                DPRINTF(LOG_DEBUG, "lxa: Set LF mode (ignored)\n");
            } else if (_csi_has_prefix(buf, len, "?7")) {
                /* Enable autowrap */
                fputs(CSI "?7h", stdout);
            }
            break;

        case 'l':  /* RM - Reset Mode */
            if (_csi_has_prefix(buf, len, "20")) {
                /* Reset LF mode */
                DPRINTF(LOG_DEBUG, "lxa: Reset LF mode (ignored)\n");
            } else if (_csi_has_prefix(buf, len, "?7")) {
                /* Disable autowrap */
                fputs(CSI "?7l", stdout);
            }
            break;

        /*
         * Raw Events (Amiga-specific, not translatable)
         */
        case '{':  /* Set Raw Events */
            DPRINTF(LOG_DEBUG, "lxa: Set raw events %d (ignored)\n", p1);
            break;

        case '}':  /* Reset Raw Events */
            DPRINTF(LOG_DEBUG, "lxa: Reset raw events %d (ignored)\n", p1);
            break;

        /*
         * Page/Window Setup (Amiga-specific)
         */
        case 't':  /* Set page length */
            DPRINTF(LOG_DEBUG, "lxa: Set page length %d (ignored)\n", p1);
            break;

        case 'u':  /* Set line length */
            DPRINTF(LOG_DEBUG, "lxa: Set line length %d (ignored)\n", p1);
            break;

        case 'x':  /* Set left offset */
            DPRINTF(LOG_DEBUG, "lxa: Set left offset %d (ignored)\n", p1);
            break;

        case 'y':  /* Set top offset */
            DPRINTF(LOG_DEBUG, "lxa: Set top offset %d (ignored)\n", p1);
            break;

        default:
            DPRINTF(LOG_DEBUG, "lxa: Unhandled CSI sequence: %.*s%c\n", len, buf, final_byte);
            break;
    }
}

/* Process special C0/C1 control characters */
static void _console_control_char(uint8_t c)
{
    switch (c) {
        case 0x07:  /* BEL - Bell */
            fputc('\a', stdout);
            break;
        case 0x08:  /* BS - Backspace */
            fputc('\b', stdout);
            break;
        case 0x09:  /* HT - Horizontal Tab */
            fputc('\t', stdout);
            break;
        case 0x0A:  /* LF - Line Feed */
            fputc('\n', stdout);
            break;
        case 0x0B:  /* VT - Vertical Tab (move up one line on Amiga) */
            fputs(CSI "A", stdout);
            break;
        case 0x0C:  /* FF - Form Feed (clear screen on Amiga) */
            fputs(CSI "2J" CSI "H", stdout);
            break;
        case 0x0D:  /* CR - Carriage Return */
            fputc('\r', stdout);
            break;
        case 0x84:  /* IND - Index (move down one line) */
            fputs(CSI "D", stdout);
            break;
        case 0x85:  /* NEL - Next Line (CR+LF) */
            fputs("\r\n", stdout);
            break;
        case 0x8D:  /* RI - Reverse Index (move up one line) */
            fputs(CSI "M", stdout);
            break;
        default:
            /* Pass through printable characters */
            if (c >= 0x20 && c < 0x7F) {
                fputc(c, stdout);
            } else if (c >= 0xA0) {
                /* High ASCII / Latin-1 */
                fputc(c, stdout);
            }
            break;
    }
}

int _dos_write(uint32_t fh68k, uint32_t buf68k, uint32_t len68k)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_write(): fh68k=0x%08x, buf68k=0x%08x, len68k=%d\n", fh68k, buf68k, len68k);

    int fd   = m68k_read_memory_32(fh68k + 36);
    int kind = m68k_read_memory_32(fh68k + 32);
    DPRINTF(LOG_DEBUG, "                  -> fd=%d, kind=%d\n", fd, kind);

    if ((int32_t)len68k < 0)
        len68k = 0;
    if (len68k && !(len68k = _dos_buffer_span(buf68k, len68k, false)))
    {
        m68k_write_memory_32(fh68k + 40, ERROR_BAD_NUMBER);   /* fh_Arg2 */
        return -1;
    }
    char *buf = len68k ? _mgetstr(buf68k) : (char *)"";
    ssize_t l = 0;

    if (kind == FILE_KIND_CONSOLE && fd == STDIN_FILENO)
        fd = STDOUT_FILENO;     /* Write(Input(), ...) */

    /* a file or a pipe gets the program's bytes as they are; the codes of
     * the Amiga console mean something on a terminal only */
    if (kind == FILE_KIND_CONSOLE && !g_library_mode && !(isatty(fd) && isatty(STDOUT_FILENO)))
    {
        uint32_t done = 0;

        while (done < len68k)
        {
            ssize_t n = write(fd, buf + done, len68k - done);

            if (n < 0 && errno == EINTR && !lxa_cli_must_end())
                continue;
            if (n < 0)
            {
                lxa_cli_write_failed(fd);
                m68k_write_memory_32(fh68k + 40, errno2Amiga()); // fh_Arg2
                return -1;
            }
            done += n;
        }
        return (int)done;
    }

    switch (kind) {
        case FILE_KIND_REGULAR:
        {
            /* a disk that gets full takes a part first; the program is told
             * how much, and why with its next Write() */
            ssize_t n = l = write(fd, buf, len68k);

            while (n > 0 && l < (ssize_t)len68k)
                if ((n = write(fd, buf + l, len68k - l)) > 0)
                    l += n;
            if (n < 0)
                lxa_cli_write_failed(fd);
            if (l < 0)
                m68k_write_memory_32(fh68k + 40, errno2Amiga()); // fh_Arg2

            break;
        }
        case FILE_KIND_CONSOLE:
        {
            static bool     bCSI = FALSE;
            static bool     bESC = FALSE;
            static char     csiBuf[CSI_BUF_LEN];
            static uint16_t csiBufLen = 0;

            l = len68k;

            if (g_console_output_hook && l > 0)
                g_console_output_hook(buf, (int)l);

            for (int i = 0; i < l; i++) {
                uint8_t uc = (uint8_t)buf[i];

                if (!bCSI && !bESC) {
                    if (uc == 0x9B) {
                        /* Amiga CSI (single byte) */
                        bCSI = TRUE;
                        csiBufLen = 0;
                        continue;
                    } else if (uc == 0x1B) {
                        /* ESC - might be start of ESC[ sequence */
                        bESC = TRUE;
                        continue;
                    } else {
                        /* Regular character or control code */
                        _console_control_char(uc);
                    }
                } else if (bESC) {
                    if (uc == '[') {
                        /* ESC[ is equivalent to 0x9B CSI */
                        bESC = FALSE;
                        bCSI = TRUE;
                        csiBufLen = 0;
                    } else if (uc == 'c') {
                        /* ESC c - Reset to Initial State */
                        fputs(CSI "!p" CSI "?3;4l" CSI "4l" CSI "0m", stdout);
                        bESC = FALSE;
                    } else {
                        /* Unknown ESC sequence, output both */
                        fputc(0x1B, stdout);
                        fputc(uc, stdout);
                        bESC = FALSE;
                    }
                } else if (bCSI) {
                    /*
                     * CSI sequence parsing:
                     * 0x30–0x3F (ASCII 0–9:;<=>?)                  parameter bytes
                     * 0x20–0x2F (ASCII space and !"#$%&'()*+,-./)  intermediate bytes
                     * 0x40–0x7E (ASCII @A–Z[\]^_`a–z{|}~)          final byte
                     */
                    if (uc >= 0x40 && uc <= 0x7E) {
                        /* Final byte - process the sequence */
                        csiBuf[csiBufLen] = '\0';
                        _csi_process(csiBuf, csiBufLen, uc);
                        bCSI = FALSE;
                        csiBufLen = 0;
                    } else if (uc >= 0x20 && uc <= 0x3F) {
                        /* Parameter or intermediate byte */
                        if (csiBufLen < CSI_BUF_LEN - 1)
                            csiBuf[csiBufLen++] = uc;
                    } else {
                        /* Invalid byte in CSI sequence - abort */
                        bCSI = FALSE;
                        csiBufLen = 0;
                        _console_control_char(uc);
                    }
                }
            }
            /* Flush stdout after each write to console to ensure output is visible immediately */
            fflush(stdout);
            break;
        }
        default:
            assert(FALSE);
    }

    return l;
}

int _dos_flush (uint32_t fh68k)
{
    DPRINTF (LOG_DEBUG, "lxa: _dos_flush(): fh=0x%08x\n", fh68k);

    int fd   = m68k_read_memory_32 (fh68k+36);
    int kind = m68k_read_memory_32 (fh68k+32);

    if (kind == FILE_KIND_REGULAR)
    {
        if (fsync(fd) == 0)
            return 1;
        else
        {
            m68k_write_memory_32 (fh68k+40, errno2Amiga());
            return 0;
        }
    }
    else if (kind == FILE_KIND_CONSOLE)
    {
        /* For console, just flush stdout */
        fflush(stdout);
        return 1;
    }

    return 0;
}

int _dos_close (uint32_t fh68k)
{
    DPRINTF (LOG_DEBUG, "lxa: _dos_close(): fh=0x%08x\n", fh68k);

    int fd = m68k_read_memory_32 (fh68k+36);

    _record_lock_release_all(_open_file_unregister(fh68k, fd));

    /* console handles ("*", CONSOLE:, Input()/Output()) share the host's
     * stdin/stdout/stderr: closing them must not close the emulator's own */
    if (fd > 2 && m68k_read_memory_32 (fh68k+32) != FILE_KIND_CONSOLE)
    {
        if (fd < MAX_DEVICE_FDS)
            g_fd_interactive[fd] = 0;
        /* Close() has no error on 3.1; some file systems only report here */
        if (close(fd) < 0)
            lxa_cli_write_failed(fd);
    }

    DPRINTF (LOG_DEBUG, "lxa: _dos_close(): fh=0x%08x done\n", fh68k);
    return 1;
}

/*
 * Phase 3: Lock and Examine API host-side implementation
 */

/* Convert Linux stat mode to Amiga protection bits */
static uint32_t _unix_mode_to_amiga(mode_t mode)
{
    uint32_t prot = 0;
    
    /* Note: Amiga protection bits are inverted - bit SET means permission denied */
    /* We set the bit to 1 if permission is NOT granted, 0 if granted */
    
    /* Owner/basic permissions (bits 0-3) */
    if (!(mode & S_IRUSR)) prot |= FIBF_READ;
    if (!(mode & S_IWUSR)) prot |= FIBF_WRITE;
    /* 'e' stays set: host files have no executable bit by default, and
     * AmigaOS files are ----rwed unless protected (FS-UAE does the same) */
    /* Note: delete permission is tied to write permission */
    if (!(mode & S_IWUSR)) prot |= FIBF_DELETE;
    
    /* Group permissions (bits 8-11) */
    if (!(mode & S_IRGRP)) prot |= (1 << 11);  /* FIBB_GRP_READ */
    if (!(mode & S_IWGRP)) prot |= (1 << 10);  /* FIBB_GRP_WRITE */
    if (!(mode & S_IXGRP)) prot |= (1 << 9);   /* FIBB_GRP_EXECUTE */
    if (!(mode & S_IWGRP)) prot |= (1 << 8);   /* FIBB_GRP_DELETE */
    
    /* Other permissions (bits 12-15) */
    if (!(mode & S_IROTH)) prot |= (1 << 15);  /* FIBB_OTR_READ */
    if (!(mode & S_IWOTH)) prot |= (1 << 14);  /* FIBB_OTR_WRITE */
    if (!(mode & S_IXOTH)) prot |= (1 << 13);  /* FIBB_OTR_EXECUTE */
    if (!(mode & S_IWOTH)) prot |= (1 << 12);  /* FIBB_OTR_DELETE */
    
    /* Amiga also has archive and script flags - leave them as 0 (not set) */
    
    return prot;
}

/* The protection bits SetProtection() stored (user.amiga.protection), or
 * the ones derived from the Unix mode.  The xattr keeps h/s/p/a and the
 * exact rwed bits, which Unix permissions cannot represent. */
static uint32_t _amiga_protection_path(const char *linux_path, mode_t mode)
{
    char buf[16];
    ssize_t len;

    if (linux_path) {
        len = getxattr(linux_path, "user.amiga.protection", buf, sizeof(buf) - 1);
        if (len > 0) {
            buf[len] = '\0';
            return (uint32_t)strtoul(buf, NULL, 16);
        }
    }
    /* no (readable) stored value: owner R/W from the mode; like a new
     * file on AmigaOS (protection 0) the rest stays clear - the host x
     * bit and umask say nothing about Amiga E/D or multi-user bits
     * (reference-verified, Tests/Probes/dos/exall, locks) */
    return _unix_mode_to_amiga(mode) & (FIBF_READ | FIBF_WRITE);
}

static uint32_t _amiga_protection_fd(int fd, mode_t mode)
{
    char buf[16];
    ssize_t len = fgetxattr(fd, "user.amiga.protection", buf, sizeof(buf) - 1);

    if (len > 0) {
        buf[len] = '\0';
        return (uint32_t)strtoul(buf, NULL, 16);
    }
    /* no (readable) stored value: owner R/W from the mode; like a new
     * file on AmigaOS (protection 0) the rest stays clear - the host x
     * bit and umask say nothing about Amiga E/D or multi-user bits
     * (reference-verified, Tests/Probes/dos/exall, locks) */
    return _unix_mode_to_amiga(mode) & (FIBF_READ | FIBF_WRITE);
}

/* AmigaOS has local time only, for files as for the clock (EMU_CALL_GETSYSTIME).
 * Deterministic runs do not depend on the host's time zone. */
static time_t _host_to_local(time_t t)
{
    struct tm tm;

    if (vclock_deterministic() || !localtime_r(&t, &tm))
        return t;
    return t + tm.tm_gmtoff;
}

static time_t _local_to_host(time_t t)
{
    struct tm tm;

    if (vclock_deterministic() || !gmtime_r(&t, &tm))
        return t;
    tm.tm_isdst = -1;
    return mktime(&tm);
}

/* Convert Unix time_t to Amiga DateStamp */
static void _unix_timespec_to_datestamp(time_t unix_time, long unix_nsec, uint32_t ds68k)
{
    time_t amiga_time = _host_to_local(unix_time) - AMIGA_EPOCH_OFFSET;
    if (amiga_time < 0) amiga_time = 0;
    
    /* DateStamp format: days, minutes, ticks (50ths of a second) */
    uint32_t days = amiga_time / (24 * 60 * 60);
    uint32_t remaining = amiga_time % (24 * 60 * 60);
    uint32_t minutes = remaining / 60;
    uint32_t ticks = (remaining % 60) * 50 + (uint32_t)(unix_nsec / 20000000L);

    m68k_write_memory_32(ds68k + 0, days);
    m68k_write_memory_32(ds68k + 4, minutes);
    m68k_write_memory_32(ds68k + 8, ticks);
}

static time_t _datestamp68k_to_unix_time(uint32_t ds68k)
{
    uint32_t days = m68k_read_memory_32(ds68k + 0);
    uint32_t minutes = m68k_read_memory_32(ds68k + 4);
    uint32_t ticks = m68k_read_memory_32(ds68k + 8);
    uint64_t amiga_time = (uint64_t)days * 24ULL * 60ULL * 60ULL +
                          (uint64_t)minutes * 60ULL +
                          (uint64_t)ticks / 50ULL;

    return _local_to_host((time_t)(amiga_time + AMIGA_EPOCH_OFFSET));
}

/* Lock a file or directory */
uint32_t _dos_lock(uint32_t name68k, int32_t mode)
{
    char *amiga_path = _mgetstr(name68k);
    char linux_path[PATH_MAX];

    
    DPRINTF(LOG_DEBUG, "lxa: _dos_lock: amiga_path='%s'\n", amiga_path);

    if (_is_printer_path(amiga_path)) {
        g_dos_last_error = ERROR_ACTION_NOT_KNOWN;
        return 0;
    }

    
    /* Resolve the Amiga path to Linux path */
    _dos_path2linux(amiga_path, linux_path, sizeof(linux_path));
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_lock: linux_path='%s'\n", linux_path);
    
    /* Check if the path exists */
    struct stat st;
    if (stat(linux_path, &st) != 0) {
        if (_is_dead_link(linux_path))
            errno = ENOENT;
        DPRINTF(LOG_DEBUG, "lxa: _dos_lock: stat failed: %s\n", strerror(errno));
        DPRINTF(LOG_DEBUG, "lxa: _dos_lock: FAILED '%s' -> '%s'\n", amiga_path, linux_path);
        g_dos_last_error = errno2Amiga();
        return 0;
    }
    DPRINTF(LOG_DEBUG, "lxa: _dos_lock: OK '%s' -> '%s'\n", amiga_path, linux_path);

    if (_lock_collides(st.st_dev, st.st_ino, mode)) {
        g_dos_last_error = ERROR_OBJECT_IN_USE;
        return 0;
    }
    
    /* Allocate a lock entry */
    int lock_id = _lock_alloc();
    if (lock_id == 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_lock: no free lock slots\n");
        return 0;
    }
    
    lock_entry_t *lock = &g_locks[lock_id];
    strncpy(lock->linux_path, linux_path, sizeof(lock->linux_path) - 1);
    strncpy(lock->amiga_path, amiga_path, sizeof(lock->amiga_path) - 1);
    lock->is_dir = S_ISDIR(st.st_mode);
    lock->dir = NULL;
    lock->access_mode = mode;
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_lock: allocated lock_id=%d\n", lock_id);
    
    return _lock_export(lock_id);
}

/* Unlock a file or directory */
void _dos_unlock(uint32_t lock_id)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_unlock(): lock_id=%d\n", lock_id);
    
    lock_entry_t *lock = _lock_get(lock_id);
    if (!lock) return;
    
    lock->refcount--;
    if (lock->refcount <= 0) {
        _lock_free(lock_id);
    }
}

/* Duplicate a lock */
uint32_t _dos_duplock(uint32_t lock_id)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_duplock(): lock_id=%d\n", lock_id);
    
    if (lock_id == 0) return 0;
    
    lock_entry_t *lock = _lock_get(lock_id);
    if (!lock) return 0;

    /* AmigaOS 3.1: DupLock() of an exclusive lock fails (ERROR_OBJECT_IN_USE) */
    if (lock->access_mode == EXCLUSIVE_LOCK) {
        g_dos_last_error = ERROR_OBJECT_IN_USE;
        return 0;
    }
    
    /* Create a new lock with the same path */
    int new_lock_id = _lock_alloc();
    if (new_lock_id == 0) return 0;
    
    lock_entry_t *new_lock = &g_locks[new_lock_id];
    strncpy(new_lock->linux_path, lock->linux_path, sizeof(new_lock->linux_path) - 1);
    strncpy(new_lock->amiga_path, lock->amiga_path, sizeof(new_lock->amiga_path) - 1);
    new_lock->is_dir = lock->is_dir;
    new_lock->dir = NULL;
    new_lock->access_mode = SHARED_LOCK;
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_duplock(): new_lock_id=%d\n", new_lock_id);
    return _lock_export(new_lock_id);
}

uint32_t _dos_lockrecord(uint32_t fh68k, uint32_t offset, uint32_t length,
                                uint32_t mode, uint32_t timeout)
{
    int kind;
    int fd;
    struct stat st;
    bool exclusive;
    bool immediate;
    uint64_t deadline_us = 0;

    DPRINTF(LOG_DEBUG,
            "lxa: _dos_lockrecord(): fh=0x%08x offset=%u length=%u mode=%u timeout=%u\n",
            fh68k, offset, length, mode, timeout);

    if (fh68k == 0)
    {
        return 0;
    }

    kind = m68k_read_memory_32(fh68k + 32);
    fd = m68k_read_memory_32(fh68k + 36);

    if (mode > 3)
    {
        m68k_write_memory_32(fh68k + 40, ERROR_BAD_NUMBER);
        return 0;
    }

    if (kind != FILE_KIND_REGULAR)
    {
        m68k_write_memory_32(fh68k + 40, ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }

    if (fstat(fd, &st) != 0)
    {
        m68k_write_memory_32(fh68k + 40, errno2Amiga());
        return 0;
    }

    exclusive = (mode == 0 || mode == 1);
    immediate = (mode == 1 || mode == 3);

    if (!immediate)
    {
        deadline_us = _timer_get_time_us() + ((uint64_t)timeout * 20000ULL);
    }

    for (;;)
    {
        if (_record_lock_find_conflict(st.st_dev, st.st_ino, fh68k,
                                       offset, length, exclusive) < 0)
        {
            if (!_record_lock_add(st.st_dev, st.st_ino, fh68k,
                                  offset, length, exclusive))
            {
                m68k_write_memory_32(fh68k + 40, ERROR_NO_FREE_STORE);
                return 0;
            }

            m68k_write_memory_32(fh68k + 40, 0);
            return 1;
        }

        if (immediate)
        {
            m68k_write_memory_32(fh68k + 40, ERROR_LOCK_COLLISION);
            return 0;
        }

        if (timeout == 0 || _timer_get_time_us() >= deadline_us)
        {
            m68k_write_memory_32(fh68k + 40, ERROR_LOCK_TIMEOUT);
            return 0;
        }

        /* Phase 201: the conflicting lock can only be released by another
         * host process while we block here, so on the virtual clock the
         * full timeout elapses at once. */
        if (vclock_deterministic())
        {
            vclock_advance_us((uint64_t)timeout * 20000ULL);
            continue;
        }

        usleep(1000);
    }
}

uint32_t _dos_unlockrecord(uint32_t fh68k, uint32_t offset, uint32_t length)
{
    int kind;
    int fd;
    struct stat st;

    DPRINTF(LOG_DEBUG,
            "lxa: _dos_unlockrecord(): fh=0x%08x offset=%u length=%u\n",
            fh68k, offset, length);

    if (fh68k == 0)
    {
        return 0;
    }

    kind = m68k_read_memory_32(fh68k + 32);
    fd = m68k_read_memory_32(fh68k + 36);

    if (kind != FILE_KIND_REGULAR)
    {
        m68k_write_memory_32(fh68k + 40, ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }

    if (fstat(fd, &st) != 0)
    {
        m68k_write_memory_32(fh68k + 40, errno2Amiga());
        return 0;
    }

    if (!_record_lock_remove(st.st_dev, st.st_ino, fh68k, offset, length))
    {
        m68k_write_memory_32(fh68k + 40, ERROR_RECORD_NOT_LOCKED);
        return 0;
    }

    m68k_write_memory_32(fh68k + 40, 0);
    return 1;
}

/* FileInfoBlock offsets (from dos/dos.h) */
#define FIB_fib_DiskKey      0   /* LONG */
#define FIB_fib_DirEntryType 4   /* LONG */
#define FIB_fib_FileName     8   /* char[108] */
#define FIB_fib_Protection   116 /* LONG */
#define FIB_fib_EntryType    120 /* LONG (obsolete) */
#define FIB_fib_Size         124 /* LONG */
#define FIB_fib_NumBlocks    128 /* LONG */
#define FIB_fib_Date         132 /* struct DateStamp (12 bytes) */
#define FIB_fib_Comment      144 /* char[80] */
#define FIB_fib_OwnerUID     224 /* UWORD */
#define FIB_fib_OwnerGID     226 /* UWORD */
#define FIB_fib_Reserved     228 /* char[32] */
#define FIB_SIZE             260

/* The AmigaOS 3.1 filesystems (FFS, ram-handler) keep no owner information:
 * Examine() reports fib_OwnerUID/GID = 0 and SetOwner() fails with
 * ERROR_ACTION_NOT_KNOWN (verified on the reference). */
static void _write_owner_info(uint32_t fib68k, uint32_t owner_info)
{
    m68k_write_memory_16(fib68k + FIB_fib_OwnerUID, (owner_info >> 16) & 0xffffU);
    m68k_write_memory_16(fib68k + FIB_fib_OwnerGID, owner_info & 0xffffU);
}

/* Read file comment from xattr or sidecar file */
static void _read_file_comment(const char *linux_path, uint32_t fib68k)
{
    char comment[80];
    memset(comment, 0, sizeof(comment));
    
    #ifdef HAVE_XATTR
    /* Try to read from extended attribute first */
    ssize_t len = getxattr(linux_path, "user.amiga.comment", comment, sizeof(comment) - 1);
    if (len > 0) {
        comment[len] = '\0';
        for (int i = 0; i < (int)len && i < 79; i++) {
            m68k_write_memory_8(fib68k + FIB_fib_Comment + i, comment[i]);
        }
        m68k_write_memory_8(fib68k + FIB_fib_Comment + ((len < 79) ? len : 79), 0);
        return;
    }
    #endif
    
    /* Fallback: try sidecar file */
    char sidecar_path[PATH_MAX + 10];
    snprintf(sidecar_path, sizeof(sidecar_path), "%s.comment", linux_path);
    
    FILE *f = fopen(sidecar_path, "r");
    if (f) {
        if (fgets(comment, sizeof(comment), f)) {
            /* Remove trailing newline if present */
            int clen = strlen(comment);
            if (clen > 0 && comment[clen - 1] == '\n') {
                comment[clen - 1] = '\0';
                clen--;
            }
            for (int i = 0; i < clen && i < 79; i++) {
                m68k_write_memory_8(fib68k + FIB_fib_Comment + i, comment[i]);
            }
            m68k_write_memory_8(fib68k + FIB_fib_Comment + ((clen < 79) ? clen : 79), 0);
        }
        fclose(f);
        return;
    }
    
    /* No comment found - already cleared to 0 by FIB clear */
    m68k_write_memory_8(fib68k + FIB_fib_Comment, 0);
}

/* a drawer has no size; RAM: has blocks of 1024 bytes and counts one more than
 * the file fills (3.1, probe dos/dirsize) */
static void _fib_size(uint32_t fib68k, const char *linux_path, const struct stat *st)
{
    uint32_t size = S_ISDIR(st->st_mode) ? 0 : (uint32_t)st->st_size;
    uint32_t blocks = S_ISDIR(st->st_mode) ? 1 : (uint32_t)((st->st_size + 511) / 512);

    if (_is_on_ram_disk(linux_path))
        blocks = size / 1024 + 1;
    m68k_write_memory_32(fib68k + FIB_fib_Size, size);
    m68k_write_memory_32(fib68k + FIB_fib_NumBlocks, blocks);
}

/* Examine a lock (fill FileInfoBlock) */
int _dos_examine(uint32_t lock_id, uint32_t fib68k)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_examine(): lock_id=%d, fib68k=0x%08x\n", lock_id, fib68k);
    
    lock_entry_t *lock = _lock_get(lock_id);
    if (!lock) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_examine(): invalid lock_id\n");
        return 0;
    }
    
    struct stat st;
    if (stat(lock->linux_path, &st) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_examine(): stat failed: %s\n", strerror(errno));
        return 0;
    }
    
    /* Clear the FIB first */
    for (int i = 0; i < FIB_SIZE; i++) {
        m68k_write_memory_8(fib68k + i, 0);
    }
    
    /* Get the filename from the path; the root of a volume is
     * named after the volume (as on AmigaOS) */
    char volname[108];
    bool is_root = S_ISDIR(st.st_mode) && vfs_volume_root_name(lock->linux_path, volname, sizeof(volname));
    const char *filename = strrchr(lock->linux_path, '/');
    filename = vfs_amiga_component(filename ? filename + 1 : lock->linux_path);
    if (is_root)
        filename = volname;
    
    /* Fill the FileInfoBlock */
    m68k_write_memory_32(fib68k + FIB_fib_DiskKey, (uint32_t)st.st_ino);
    
    /* a volume's root is an ordinary directory too, not ST_ROOT: so say 3.1's
     * RAM handler and its disk file system (probe dos/fspacket) */
    int32_t type = S_ISDIR(st.st_mode) ? ST_USERDIR : ST_FILE;
    m68k_write_memory_32(fib68k + FIB_fib_DirEntryType, type);
    m68k_write_memory_32(fib68k + FIB_fib_EntryType, type);
    
    /* Write filename (null-terminated C string, NOT BSTR) */
    int namelen = strlen(filename);
    if (namelen > 107) namelen = 107;  /* Leave room for null terminator */
    for (int i = 0; i < namelen; i++) {
        m68k_write_memory_8(fib68k + FIB_fib_FileName + i, filename[i]);
    }
    m68k_write_memory_8(fib68k + FIB_fib_FileName + namelen, 0);  /* Null terminator */
    
    m68k_write_memory_32(fib68k + FIB_fib_Protection, _amiga_protection_path(lock->linux_path, st.st_mode));
    _fib_size(fib68k, lock->linux_path, &st);
    
    _unix_timespec_to_datestamp(st.st_mtime, st.st_mtim.tv_nsec, fib68k + FIB_fib_Date);
    
    /* Read file comment from xattr or sidecar */
    _read_file_comment(lock->linux_path, fib68k);
    
    _write_owner_info(fib68k, 0);
    
    /* a directory: ExNext() starts from its first entry */
    if (S_ISDIR(st.st_mode)) {
        int li = _lock_index(lock_id);
        exscan_t *x = exscan_find(li, fib68k);
        if (x)
            exscan_close(x);
        exscan_new(li, fib68k, lock->linux_path);
        DPRINTF(LOG_DEBUG, "lxa: _dos_examine(): opened dir handle for ExNext\n");
    }
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_examine(): success, type=%d, size=%ld\n", type, st.st_size);
    return 1;
}

/* Examine next entry in directory */
/*
 * FS-UAE keeps an Amiga file's protection bits, date and comment in a
 * "<name>.uaem" file next to it; app trees installed through FS-UAE carry
 * them (lxa-apps).  The emulated Amiga never sees those files, so a
 * directory scan skips "<name>.uaem" when "<name>" exists (Directory Opus
 * lists DOpus:s identically on lxa and AmigaOS 3.1: scenario dopus-select).
 */
static bool is_uae_sidecar(const char *dir, const char *name)
{
    size_t len = strlen(name);
    char path[PATH_MAX];
    struct stat st;

    if (len <= 5 || strcmp(name + len - 5, ".uaem") != 0)
        return false;
    if (snprintf(path, sizeof(path), "%s/%.*s", dir, (int)(len - 5), name) >= (int)sizeof(path))
        return false;
    return lstat(path, &st) == 0;
}

int _dos_exnext(uint32_t lock_id, uint32_t fib68k)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_exnext(): lock_id=%d, fib68k=0x%08x\n", lock_id, fib68k);
    
    lock_entry_t *lock = _lock_get(lock_id);
    if (!lock) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_exnext(): invalid lock_id\n");
        return 0;
    }
    
    if (!lock->is_dir) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_exnext(): not a directory\n");
        return 0;
    }
    
    int li = _lock_index(lock_id);
    exscan_t *x = exscan_find(li, fib68k);
    if (!x)
        x = exscan_new(li, fib68k, lock->linux_path);
    x->fresh = false;
    if (x->done)
        return 0; /* ERROR_NO_MORE_ENTRIES, until the next Examine() */
    if (!x->dir) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_exnext(): opendir failed: %s\n", strerror(errno));
        return 0;
    }
    
    /* Read next entry, skipping . and .. */
    struct dirent *de;
    while ((de = readdir(x->dir)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        if (is_uae_sidecar(lock->linux_path, de->d_name))
            continue;
        break;
    }
    
    if (!de) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_exnext(): no more entries\n");
        closedir(x->dir);
        x->dir = NULL;
        x->done = true;
        return 0; /* ERROR_NO_MORE_ENTRIES */
    }
    
    /* Build full path to get stat info */
    char fullpath[PATH_MAX];
    int n = snprintf(fullpath, sizeof(fullpath), "%s/%s", lock->linux_path, de->d_name);
    if (n >= (int)sizeof(fullpath)) {
        /* Path too long, skip this entry */
        DPRINTF(LOG_DEBUG, "lxa: _dos_exnext(): path too long, skipping\n");
        return _dos_exnext(lock_id, fib68k);
    }
    
    struct stat st;
    if (stat(fullpath, &st) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_exnext(): stat failed for %s: %s\n", fullpath, strerror(errno));
        /* Skip this entry and try next */
        return _dos_exnext(lock_id, fib68k);
    }
    
    /* Clear the FIB first */
    for (int i = 0; i < FIB_SIZE; i++) {
        m68k_write_memory_8(fib68k + i, 0);
    }
    
    /* Fill the FileInfoBlock */
    m68k_write_memory_32(fib68k + FIB_fib_DiskKey, (uint32_t)st.st_ino);
    
    int32_t type = S_ISDIR(st.st_mode) ? ST_USERDIR : ST_FILE;
    m68k_write_memory_32(fib68k + FIB_fib_DirEntryType, type);
    m68k_write_memory_32(fib68k + FIB_fib_EntryType, type);
    
    /* Write filename (null-terminated C string, NOT BSTR) */
    const char *name = vfs_amiga_component(de->d_name);
    int namelen = strlen(name);
    if (namelen > 107) namelen = 107;  /* Leave room for null terminator */
    for (int i = 0; i < namelen; i++) {
        m68k_write_memory_8(fib68k + FIB_fib_FileName + i, name[i]);
    }
    m68k_write_memory_8(fib68k + FIB_fib_FileName + namelen, 0);  /* Null terminator */
    
    m68k_write_memory_32(fib68k + FIB_fib_Protection, _amiga_protection_path(fullpath, st.st_mode));
    _fib_size(fib68k, fullpath, &st);
    
    _unix_timespec_to_datestamp(st.st_mtime, st.st_mtim.tv_nsec, fib68k + FIB_fib_Date);
    
    /* Read file comment from xattr or sidecar */
    _read_file_comment(fullpath, fib68k);
    
    _write_owner_info(fib68k, 0);
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_exnext(): success, name=%s, type=%d\n", de->d_name, type);
    return 1;
}

/* InfoData offsets (from dos/dos.h) */
#define ID_id_NumSoftErrors   0   /* LONG */
#define ID_id_UnitNumber      4   /* LONG */
#define ID_id_DiskState       8   /* LONG */
#define ID_id_NumBlocks       12  /* LONG */
#define ID_id_NumBlocksUsed   16  /* LONG */
#define ID_id_BytesPerBlock   20  /* LONG */
#define ID_id_DiskType        24  /* LONG */
#define ID_id_VolumeNode      28  /* BPTR */
#define ID_id_InUse           32  /* LONG */
#define ID_SIZE               36
#define ID_BLOCK              512   /* bytes in a block of a hard disk */

#define ID_VALIDATED        82   /* ID_VALIDATED */
#define ID_DOS_DISK    0x444F5300  /* 'DOS\0' */

/* Blocks of 1024 bytes that 3.1's RAM disk needs for a directory and what is
 * below it: one for the directory, for each file one and those of its
 * contents, one at least. */
static uint32_t _ram_blocks(const char *linux_path, int depth)
{
    DIR *dir = depth < 64 ? opendir(linux_path) : NULL;
    struct dirent *de;
    uint32_t n = 1;

    if (!dir)
        return n;
    while ((de = readdir(dir))) {
        char path[PATH_MAX];
        struct stat st;

        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..") ||
            snprintf(path, sizeof(path), "%s/%s", linux_path, de->d_name) >= (int)sizeof(path) ||
            lstat(path, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode))
            n += _ram_blocks(path, depth + 1);
        else
            n += 1 + (st.st_size > 1024 ? (uint32_t)((st.st_size + 1023) / 1024) : 1);
    }
    closedir(dir);
    return n;
}

/* Get volume info */
int _dos_info(uint32_t lock_id, uint32_t infodata68k)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_info(): lock_id=%d, infodata68k=0x%08x\n", lock_id, infodata68k);
    
    lock_entry_t *lock = _lock_get(lock_id);
    if (!lock) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_info(): invalid lock_id\n");
        return 0;
    }
    
    uint32_t vol = _volume_node_of_path(lock->linux_path);
    char ram[PATH_MAX];

    /* RAM: is as large as what is in it (probe dos/handlers) */
    if (_is_on_ram_disk(lock->linux_path) && vfs_resolve_path("RAM:", ram, sizeof(ram))) {
        uint32_t blocks = _ram_blocks(ram, 0);

        m68k_write_memory_32(infodata68k + ID_id_NumSoftErrors, 0);
        m68k_write_memory_32(infodata68k + ID_id_UnitNumber, (uint32_t)-1);
        m68k_write_memory_32(infodata68k + ID_id_DiskState, ID_VALIDATED);
        m68k_write_memory_32(infodata68k + ID_id_NumBlocks, blocks);
        m68k_write_memory_32(infodata68k + ID_id_NumBlocksUsed, blocks);
        m68k_write_memory_32(infodata68k + ID_id_BytesPerBlock, 1024);
        m68k_write_memory_32(infodata68k + ID_id_DiskType, ID_DOS_DISK);
        m68k_write_memory_32(infodata68k + ID_id_VolumeNode, vol >> 2);
        m68k_write_memory_32(infodata68k + ID_id_InUse, 0);
        return 1;
    }

    struct statvfs vfs;
    if (statvfs(lock->linux_path, &vfs) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_info(): statvfs failed: %s\n", strerror(errno));
        return 0;
    }
    
    /* Programs calculate the bytes that are free in 32 bits with a sign, and refuse to
     * save when that is negative or small (BeckerText II; probe dos/infosize).  A disk
     * larger than that is one of 2 GB here, with as much free as there is, 2 GB at most. */
    uint64_t most = INT32_MAX / ID_BLOCK;
    uint64_t blocks = (uint64_t)vfs.f_blocks * vfs.f_frsize / ID_BLOCK;
    uint64_t avail = (uint64_t)vfs.f_bavail * vfs.f_frsize / ID_BLOCK;

    if (blocks > most)
        blocks = most;
    if (avail > blocks)
        avail = blocks;

    /* Fill InfoData structure */
    m68k_write_memory_32(infodata68k + ID_id_NumSoftErrors, 0);
    m68k_write_memory_32(infodata68k + ID_id_UnitNumber, 0);
    m68k_write_memory_32(infodata68k + ID_id_DiskState, ID_VALIDATED);
    m68k_write_memory_32(infodata68k + ID_id_NumBlocks, (uint32_t)blocks);
    m68k_write_memory_32(infodata68k + ID_id_NumBlocksUsed, (uint32_t)(blocks - avail));
    m68k_write_memory_32(infodata68k + ID_id_BytesPerBlock, ID_BLOCK);
    m68k_write_memory_32(infodata68k + ID_id_DiskType, ID_DOS_DISK);
    /* the volume's DosList node, as on AmigaOS 3.1 (probe dos/infovol;
     * Fish IInfo prints its name) */
    m68k_write_memory_32(infodata68k + ID_id_VolumeNode, vol >> 2);
    m68k_write_memory_32(infodata68k + ID_id_InUse, 0);
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_info(): success, blocks=%u, used=%u\n",
            (unsigned)blocks, (unsigned)(blocks - avail));
    return 1;
}

/* Check if two locks refer to the same object */
int _dos_samelock(uint32_t lock1_id, uint32_t lock2_id)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_samelock(): lock1=%d, lock2=%d\n", lock1_id, lock2_id);
    
    if (lock1_id == lock2_id) return 0; /* LOCK_SAME */
    
    lock_entry_t *lock1 = _lock_get(lock1_id);
    lock_entry_t *lock2 = _lock_get(lock2_id);
    
    if (!lock1 || !lock2) return -1; /* LOCK_DIFFERENT */
    
    struct stat st1, st2;
    if (stat(lock1->linux_path, &st1) != 0) return -1;
    if (stat(lock2->linux_path, &st2) != 0) return -1;
    
    if (st1.st_dev == st2.st_dev && st1.st_ino == st2.st_ino) {
        return 0; /* LOCK_SAME */
    }
    
    /* the same Amiga volume (lxa's volumes may span host file systems:
     * SYS: is several host directories, RAM: may share /tmp with them) */
    {
        char a1[PATH_MAX], a2[PATH_MAX];
        if (vfs_path_to_amiga(lock1->linux_path, a1, sizeof(a1)) &&
            vfs_path_to_amiga(lock2->linux_path, a2, sizeof(a2))) {
            char *c1 = strchr(a1, ':'), *c2 = strchr(a2, ':');
            if (c1 && c2) {
                *c1 = *c2 = '\0';
                return strcasecmp(a1, a2) == 0 ? 1 : -1;   /* LOCK_SAME_VOLUME */
            }
        }
    }

    if (st1.st_dev == st2.st_dev) {
        return 1; /* LOCK_SAME_VOLUME */
    }

    return -1; /* LOCK_DIFFERENT */
}

/* Get parent directory of a lock */
uint32_t _dos_parentdir(uint32_t lock_id)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_parentdir(): lock_id=%d\n", lock_id);
    
    lock_entry_t *lock = _lock_get(lock_id);
    g_dos_last_error = 0;
    if (!lock) {
        g_dos_last_error = ERROR_INVALID_LOCK;
        return 0;
    }

    /* The root of a volume has no parent: ParentDir() returns 0.  Neither has
     * "ASSIGN:" itself, on a host directory outside every volume: walking on
     * into the host file system exposed host paths (Fred Fish ARPTools L
     * built a 300-byte path from them and overwrote its IORequest - Phase
     * 237). */
    char parent_path[PATH_MAX], parent_amiga[PATH_MAX];
    if (!vfs_parent(lock->linux_path, parent_path, sizeof(parent_path)) ||
        !vfs_path_to_amiga(parent_path, parent_amiga, sizeof(parent_amiga)))
        return 0;
    
    /* Create lock for parent */
    int new_lock_id = _lock_alloc();
    if (new_lock_id == 0) return 0;
    
    lock_entry_t *new_lock = &g_locks[new_lock_id];
    strncpy(new_lock->linux_path, parent_path, sizeof(new_lock->linux_path) - 1);
    strncpy(new_lock->amiga_path, parent_amiga, sizeof(new_lock->amiga_path) - 1);
    new_lock->is_dir = true;
    new_lock->dir = NULL;
    new_lock->access_mode = SHARED_LOCK;
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_parentdir(): parent=%s, amiga=%s, new_lock_id=%d\n", parent_path, parent_amiga, new_lock_id);
    return _lock_export(new_lock_id);
}

/* Create a directory */
uint32_t _dos_createdir(uint32_t name68k)
{
    char *amiga_path = _mgetstr(name68k);
    char linux_path[PATH_MAX];
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_createdir(): amiga_path=%s\n", amiga_path);
    
    _dos_path2linux(amiga_path, linux_path, sizeof(linux_path));
    
    /* "x/" makes no drawer (probe dos/slashnames) */
    char name[PATH_MAX];
    struct stat st;
    if (_cut_slash(amiga_path, name) || _no_name(amiga_path)) {
        bool there = stat(linux_path, &st) == 0;

        if (!there || _is_on_ram_disk(linux_path)) {
            g_dos_last_error = there ? ERROR_INVALID_COMPONENT_NAME : errno2Amiga();
            return 0;
        }
    }

    if (mkdir(linux_path, 0755) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_createdir(): mkdir failed: %s\n", strerror(errno));
        g_dos_last_error = errno2Amiga();
        return 0;
    }
    
    /* Return a lock on the new directory */
    int lock_id = _lock_alloc();
    if (lock_id == 0) return 0;
    
    lock_entry_t *lock = &g_locks[lock_id];
    strncpy(lock->linux_path, linux_path, sizeof(lock->linux_path) - 1);
    strncpy(lock->amiga_path, amiga_path, sizeof(lock->amiga_path) - 1);
    lock->is_dir = true;
    lock->dir = NULL;
    lock->access_mode = EXCLUSIVE_LOCK;
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_createdir(): success, lock_id=%d\n", lock_id);
    return _lock_export(lock_id);
}

/* Is there nothing in a directory?  (Yes, if it cannot be read: rmdir() will say.) */
static bool _dir_empty(const char *linux_path)
{
    DIR *dir = opendir(linux_path);
    struct dirent *de;
    bool empty = true;

    while (dir && empty && (de = readdir(dir)) != NULL)
        empty = !strcmp(de->d_name, ".") || !strcmp(de->d_name, "..");
    if (dir)
        closedir(dir);
    return empty;
}

static bool _no_last_name(const char *amiga_path)
{
    size_t len = strlen(amiga_path);

    return !len || amiga_path[len - 1] == ':' || amiga_path[len - 1] == '/';
}

/* what is locked or open below a renamed path goes along */
static void _rename_locks(const char *from, const char *to)
{
    char path[PATH_MAX];

    for (int i = 0; i < MAX_LOCKS; i++)
        if (g_locks[i].in_use && vfs_renamed_path(g_locks[i].linux_path, from, to, path, sizeof(path)))
            strcpy(g_locks[i].linux_path, path);
    for (int i = 0; i < MAX_OPEN_FILES; i++)
        if (g_open_files[i].in_use && g_open_files[i].path &&
            vfs_renamed_path(g_open_files[i].path, from, to, path, sizeof(path))) {
            free(g_open_files[i].path);
            g_open_files[i].path = strdup(path);
        }
}

/* Delete a file or directory */
int _dos_deletefile(uint32_t name68k)
{
    char *amiga_path = _mgetstr(name68k);
    char linux_path[PATH_MAX];
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_deletefile(): amiga_path=%s\n", amiga_path);
    
    _dos_name2linux(amiga_path, linux_path, sizeof(linux_path));
    
    struct stat st;
    if (lstat(linux_path, &st) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_deletefile(): stat failed: %s\n", strerror(errno));
        g_dos_last_error = errno2Amiga();
        return 0;
    }
    
    /* A drawer with something in it, whatever holds it; and the root of a
     * volume stays, and so does the drawer an assign stands for (probe
     * dos/roots). */
    if (S_ISDIR(st.st_mode)) {
        if (!_dir_empty(linux_path)) {
            g_dos_last_error = ERROR_DIRECTORY_NOT_EMPTY;
            return 0;
        }
        if (vfs_holds_root(linux_path) || vfs_assign_holds(linux_path)) {
            g_dos_last_error = ERROR_OBJECT_IN_USE;
            return 0;
        }
    }

    /* AmigaOS 3.1 (Tests/Probes/dos/locks): an object that is locked or
     * open, or protected from deletion, is not deleted */
    if (_object_in_use(st.st_dev, st.st_ino, true, 0, 0)) {
        g_dos_last_error = ERROR_OBJECT_IN_USE;
        return 0;
    }
    if (_amiga_protection_path(linux_path, st.st_mode) & FIBF_DELETE) {
        g_dos_last_error = ERROR_DELETE_PROTECTED;
        return 0;
    }

    int result;
    if (S_ISDIR(st.st_mode)) {
        result = rmdir(linux_path);
    } else {
        result = unlink(linux_path);
    }
    
    if (result != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_deletefile(): delete failed: %s\n", strerror(errno));
        /* Linux may report EEXIST for a non-empty directory */
        g_dos_last_error = (errno == EEXIST) ? ERROR_DIRECTORY_NOT_EMPTY : errno2Amiga();
        return 0;
    }

    if (!S_ISDIR(st.st_mode)) {
        char sidecar[PATH_MAX + 32];
        if (snprintf(sidecar, sizeof(sidecar), "%s" LINK_NAME_SUFFIX, linux_path) < (int)sizeof(sidecar)) {
            unlink(sidecar);
        }
    }

    DPRINTF(LOG_DEBUG, "lxa: _dos_deletefile(): success\n");
    return 1;
}

/* Rename a file or directory */
int _dos_rename(uint32_t old68k, uint32_t new68k)
{
    char *old_amiga = _mgetstr(old68k);
    char *new_amiga = _mgetstr(new68k);
    char old_linux[PATH_MAX], new_linux[PATH_MAX];
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_rename(): old=%s, new=%s\n", old_amiga, new_amiga);
    
    char old_name[PATH_MAX], new_name[PATH_MAX];
    bool old_slash = _cut_slash(old_amiga, old_name), new_slash = _cut_slash(new_amiga, new_name);
    _dos_name2linux(old_name, old_linux, sizeof(old_linux));
    bool new_known = _dos_name2linux(new_name, new_linux, sizeof(new_linux));
    
    char old_real[PATH_MAX], new_real[PATH_MAX], link_name[PATH_MAX + 32], new_link_name[PATH_MAX + 32];
    bool is_link;

    {
        /* AmigaOS 3.1 semantics (probes dos/locks, dos/roots): nothing moves
         * to another volume; both names need a last component ("ASSIGN:",
         * "" and "x//" name nothing that could be renamed; "x/" is x for the
         * source on a disk only: probe dos/slashnames); the source must
         * exist and must not be held exclusively (exclusive lock or
         * MODE_NEWFILE handle), and an existing target is never replaced.
         * The root of a volume never moves, also not with the drawer it is
         * in (lxa's drives may lie in one another). */
        struct stat st_old, st_new;
        uint32_t err = 0;
        bool have_old = lstat(old_linux, &st_old) == 0;
        bool old_in_file = !have_old && errno == ENOTDIR;
        bool have_new = lstat(new_linux, &st_new) == 0;
        bool new_in_file = !have_new && errno == ENOTDIR;
        bool same = have_old && have_new && st_new.st_dev == st_old.st_dev && st_new.st_ino == st_old.st_ino;
        bool ram = have_old && _is_on_ram_disk(old_linux);

        is_link = have_old && S_ISLNK(st_old.st_mode);
        if (*old_linux && new_known && !vfs_same_volume(old_linux, new_linux))
            err = ERROR_RENAME_ACROSS_DEVICES;
        else if (old_in_file || (old_slash && ram && !S_ISDIR(st_old.st_mode)))
            err = ERROR_OBJECT_WRONG_TYPE;
        else if (!have_old || _no_last_name(old_name) || (old_slash && ram))
            err = ERROR_OBJECT_NOT_FOUND;
        else if (_no_last_name(new_name))
            err = ERROR_INVALID_COMPONENT_NAME;
        else if (new_slash && !have_new)
            err = new_in_file ? ERROR_OBJECT_WRONG_TYPE : ERROR_OBJECT_NOT_FOUND;
        else if (new_slash && ram)
            err = S_ISDIR(st_new.st_mode) ? ERROR_INVALID_COMPONENT_NAME : ERROR_OBJECT_WRONG_TYPE;
        else if (new_slash)
            err = same ? ERROR_DIRECTORY_NOT_EMPTY : ERROR_OBJECT_EXISTS;
        else if (vfs_holds_root(old_linux) || _object_in_use(st_old.st_dev, st_old.st_ino, false, 0, 0))
            err = ERROR_OBJECT_IN_USE;
        else if (have_new && !same)
            err = ERROR_OBJECT_EXISTS;
        else if (S_ISDIR(st_old.st_mode)) {
            /* a directory cannot move into itself (ERROR_OBJECT_IN_USE on 3.1) */
            size_t ol = strlen(old_linux);
            if (strncmp(new_linux, old_linux, ol) == 0 && new_linux[ol] == '/')
                err = ERROR_OBJECT_IN_USE;
        }
        /* A relative link of the host would lead out of the volume from
         * there: for a program that is another volume. */
        if (!err && *new_linux && !vfs_may_move(old_linux, new_linux))
            err = ERROR_RENAME_ACROSS_DEVICES;

        if (err) {
            g_dos_last_error = err;
            return 0;
        }
    }

    {
        /* a case-only rename: the case-insensitive lookup found the source
         * itself; rename to the name as given */
        struct stat st_old, st_new;
        if (lstat(old_linux, &st_old) == 0 && lstat(new_linux, &st_new) == 0 &&
            st_old.st_dev == st_new.st_dev && st_old.st_ino == st_new.st_ino) {
            const char *base = new_amiga + strlen(new_amiga);
            char *slash = strrchr(new_linux, '/'), named[PATH_MAX];
            while (base > new_amiga && base[-1] != '/' && base[-1] != ':')
                base--;
            if (slash && *base) {
                *slash = 0;
                if (vfs_host_child(new_linux, base, named, sizeof(named)))
                    strcpy(new_linux, named);
                else
                    *slash = '/';
            }
        }
    }

    bool known = vfs_real_name(old_linux, old_real, sizeof(old_real)) &&
                 vfs_real_name(new_linux, new_real, sizeof(new_real));
    if (rename(old_linux, new_linux) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_rename(): rename failed: %s\n", strerror(errno));
        g_dos_last_error = errno2Amiga();
        return 0;
    }
    
    if (is_link) {
        snprintf(link_name, sizeof(link_name), "%s" LINK_NAME_SUFFIX, old_linux);
        snprintf(new_link_name, sizeof(new_link_name), "%s" LINK_NAME_SUFFIX, new_linux);
        rename(link_name, new_link_name);
    }
    /* locks and assigns stand for the object, not for its name */
    _rename_locks(old_linux, new_linux);
    if (known) {
        _rename_locks(old_real, new_real);
        vfs_renamed(old_real, new_real);
    }

    DPRINTF(LOG_DEBUG, "lxa: _dos_rename(): success\n");
    return 1;
}

/* Get path name from lock */
int _dos_namefromlock(uint32_t lock_id, uint32_t buf68k, uint32_t buflen)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_namefromlock(): lock_id=%d\n", lock_id);
    
    lock_entry_t *lock = _lock_get(lock_id);
    if (!lock) {
        g_dos_last_error = ERROR_OBJECT_NOT_FOUND;
        return 0;
    }
    
    /* AmigaOS names the object by its volume and its real name (case as
     * stored), whatever path was used to lock it (an assign, other case);
     * the path stored in the lock is the fallback */
    char canonical[PATH_MAX];
    const char *path = lock->amiga_path;
    if (lock->linux_path[0] && vfs_path_to_amiga(lock->linux_path, canonical, sizeof(canonical)))
        path = canonical;
    size_t len = strlen(path);
    if (len >= buflen) {
        g_dos_last_error = ERROR_LINE_TOO_LONG;
        return 0;
    }
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_namefromlock(): returning '%s'\n", path);
    
    for (size_t i = 0; i < len; i++) {
        m68k_write_memory_8(buf68k + i, path[i]);
    }
    m68k_write_memory_8(buf68k + len, '\0');
    
    return 1;
}

/*
 * Phase 4: Metadata operations
 */

/* Amiga protection bits from dos/dos.h (inverted logic - bit SET = protection denied) 
 * 
 * Layout:
 *   Bits 0-3:  Basic owner RWED (Read, Write, Execute, Delete)
 *   Bits 4-7:  Special flags (Archive, Pure, Script, Hold)
 *   Bits 8-11: Group RWED
 *   Bits 12-15: Other RWED
 */
#define FIBB_DELETE       0   /* Owner: delete */
#define FIBB_EXECUTE      1   /* Owner: execute */
#define FIBB_WRITE        2   /* Owner: write */
#define FIBB_READ         3   /* Owner: read */
#define FIBB_ARCHIVE      4   /* Archived bit */
#define FIBB_PURE         5   /* Pure bit (reentrant executable) */
#define FIBB_SCRIPT       6   /* Script bit */
#define FIBB_HOLD         7   /* Hold bit */
#define FIBB_GRP_DELETE   8   /* Group: delete */
#define FIBB_GRP_EXECUTE  9   /* Group: execute */
#define FIBB_GRP_WRITE    10  /* Group: write */
#define FIBB_GRP_READ     11  /* Group: read */
#define FIBB_OTR_DELETE   12  /* Other: delete */
#define FIBB_OTR_EXECUTE  13  /* Other: execute */
#define FIBB_OTR_WRITE    14  /* Other: write */
#define FIBB_OTR_READ     15  /* Other: read */

/* Set file protection bits (Amiga -> Linux mapping) */
int _dos_setprotection(uint32_t name68k, uint32_t protect)
{
    char *amiga_path = _mgetstr(name68k);
    char linux_path[PATH_MAX];
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_setprotection(): amiga_path=%s, protect=0x%08x\n", amiga_path, protect);
    
    _dos_path2linux(amiga_path, linux_path, sizeof(linux_path));
    
    /* Amiga protection bits are inverted (bit SET = permission denied)
     * Map to Unix permissions:
     * - Basic owner bits (0-3) map to user rwx
     * - Group bits (8-11) map to group rwx  
     * - Other bits (12-15) map to other rwx
     * - Delete bit controls write permission
     */
    mode_t mode = 0;
    
    /* Owner permissions (inverted Amiga bits - bit clear means permission granted) */
    if (!(protect & (1 << FIBB_READ)))    mode |= S_IRUSR;
    if (!(protect & (1 << FIBB_WRITE)))   mode |= S_IWUSR;
    if (!(protect & (1 << FIBB_EXECUTE))) mode |= S_IXUSR;
    
    /* Group permissions */
    if (!(protect & (1 << FIBB_GRP_READ)))    mode |= S_IRGRP;
    if (!(protect & (1 << FIBB_GRP_WRITE)))   mode |= S_IWGRP;
    if (!(protect & (1 << FIBB_GRP_EXECUTE))) mode |= S_IXGRP;
    
    /* Other permissions */
    if (!(protect & (1 << FIBB_OTR_READ)))    mode |= S_IROTH;
    if (!(protect & (1 << FIBB_OTR_WRITE)))   mode |= S_IWOTH;
    if (!(protect & (1 << FIBB_OTR_EXECUTE))) mode |= S_IXOTH;
    
    /* If no permissions set, default to rw-r--r-- */
    if (mode == 0) mode = 0644;
    
    /* keep the exact Amiga bits (h/s/p/a, rwed) in an xattr; writing a
     * user xattr needs write permission, so set it before the chmod */
    {
        char buf[16];
        struct stat st;
        if (stat(linux_path, &st) == 0 && !(st.st_mode & S_IWUSR))
            chmod(linux_path, (st.st_mode & 07777) | S_IWUSR);
        snprintf(buf, sizeof(buf), "%08x", protect);
        if (protect == 0)
            removexattr(linux_path, "user.amiga.protection");
        else
            setxattr(linux_path, "user.amiga.protection", buf, strlen(buf), 0);
    }

    if (chmod(linux_path, mode) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_setprotection(): chmod failed: %s\n", strerror(errno));
        return 0;
    }
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_setprotection(): success, mode=0%03o\n", mode);
    return 1;
}

/* Set file comment (stored as xattr or sidecar file) */
int _dos_setcomment(uint32_t name68k, uint32_t comment68k)
{
    char *amiga_path = _mgetstr(name68k);
    char *comment = _mgetstr(comment68k);
    char linux_path[PATH_MAX];
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_setcomment(): amiga_path=%s, comment=%s\n", amiga_path, comment);
    
    _dos_path2linux(amiga_path, linux_path, sizeof(linux_path));
    
    /* Check if file exists first */
    struct stat st;
    if (stat(linux_path, &st) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_setcomment(): file not found: %s\n", linux_path);
        return 0;
    }
    
    /* Try to use extended attributes first (Linux native) */
    #ifdef HAVE_XATTR
    if (comment && strlen(comment) > 0) {
        if (setxattr(linux_path, "user.amiga.comment", comment, strlen(comment), 0) == 0) {
            DPRINTF(LOG_DEBUG, "lxa: _dos_setcomment(): set xattr success\n");
            return 1;
        }
    } else {
        /* Empty comment = remove xattr */
        removexattr(linux_path, "user.amiga.comment");
        return 1;
    }
    #endif
    
    /* Fallback: use sidecar file (.comment extension) */
    char sidecar_path[PATH_MAX + 10];
    snprintf(sidecar_path, sizeof(sidecar_path), "%s.comment", linux_path);
    
    if (comment && strlen(comment) > 0) {
        FILE *f = fopen(sidecar_path, "w");
        if (!f) {
            DPRINTF(LOG_DEBUG, "lxa: _dos_setcomment(): failed to create sidecar: %s\n", strerror(errno));
            return 0;
        }
        fprintf(f, "%s", comment);
        fclose(f);
        DPRINTF(LOG_DEBUG, "lxa: _dos_setcomment(): sidecar created\n");
    } else {
        /* Empty comment = delete sidecar */
        unlink(sidecar_path);
    }
    
    return 1;
}

int _dos_setfiledate(uint32_t name68k, uint32_t date68k, uint32_t err68k)
{
    char *amiga_path = _mgetstr(name68k);
    char linux_path[PATH_MAX];
    struct stat st;
    struct timespec times[2];
    time_t unix_time;

    DPRINTF(LOG_DEBUG, "lxa: _dos_setfiledate(): amiga_path=%s, date=0x%08x\n",
            amiga_path ? amiga_path : "NULL", date68k);

    if (!amiga_path || !date68k)
    {
        m68k_write_memory_32(err68k, ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    _dos_path2linux(amiga_path, linux_path, sizeof(linux_path));
    if (stat(linux_path, &st) != 0)
    {
        m68k_write_memory_32(err68k, errno2Amiga());
        return 0;
    }

    unix_time = _datestamp68k_to_unix_time(date68k);
    times[0].tv_sec = st.st_atime;
    times[0].tv_nsec = 0;
    times[1].tv_sec = unix_time;
    times[1].tv_nsec = (long)((m68k_read_memory_32(date68k + 8) % 50U) * 20000000U);

    if (utimensat(AT_FDCWD, linux_path, times, 0) != 0)
    {
        m68k_write_memory_32(err68k, errno2Amiga());
        return 0;
    }

    m68k_write_memory_32(err68k, 0);
    return 1;
}

int _dos_readlink(uint32_t path68k, uint32_t buffer68k, uint32_t size, uint32_t err68k)
{
    char *amiga_path = _mgetstr(path68k);
    char linux_path[PATH_MAX];
    char target[PATH_MAX];
    ssize_t len;

    DPRINTF(LOG_DEBUG, "lxa: _dos_readlink(): amiga_path=%s, size=%u\n",
            amiga_path ? amiga_path : "NULL", size);

    if (!amiga_path || !buffer68k || size == 0)
    {
        m68k_write_memory_32(err68k, ERROR_REQUIRED_ARG_MISSING);
        return -1;
    }

    _dos_name2linux(amiga_path, linux_path, sizeof(linux_path));
    len = readlink(linux_path, target, sizeof(target) - 1);
    if (len < 0)
    {
        m68k_write_memory_32(err68k, errno2Amiga());
        return -1;
    }

    target[len] = '\0';

    if (vfs_read_link_name(linux_path, target, sizeof(target)))
        len = strlen(target);

    if ((size_t)len >= size)
    {
        m68k_write_memory_32(err68k, ERROR_BUFFER_OVERFLOW);
        return -2;
    }

    for (ssize_t i = 0; i <= len; i++)
        m68k_write_memory_8(buffer68k + (uint32_t)i, (uint8_t)target[i]);

    m68k_write_memory_32(err68k, 0);
    return (int)len;
}

int _dos_makelink(uint32_t name68k, uint32_t dest_param, int32_t soft, uint32_t err68k)
{
    char *name = _mgetstr(name68k);
    char name_linux[PATH_MAX];
    int result;

    DPRINTF(LOG_DEBUG, "lxa: _dos_makelink(): name=%s, dest=0x%08x, soft=%d\n",
            name ? name : "NULL", dest_param, soft);

    if (!name)
    {
        m68k_write_memory_32(err68k, ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    _dos_name2linux(name, name_linux, sizeof(name_linux));

    if (soft == LINK_SOFT)
    {
        char *dest_name = _mgetstr(dest_param);
        char dest_linux[PATH_MAX];

        if (!dest_name)
        {
            m68k_write_memory_32(err68k, ERROR_REQUIRED_ARG_MISSING);
            return 0;
        }

        /* no such path: a link that leads nowhere */
        if (!_dos_path2linux(dest_name, dest_linux, sizeof(dest_linux)))
            snprintf(dest_linux, sizeof(dest_linux), DEAD_LINK);

        result = symlink(dest_linux, name_linux);
        if (result == 0)
        {
            vfs_write_link_name(name_linux, dest_name);
        }
    }
    else
    {
        uint32_t lock_id = dest_param;
        lock_entry_t *lock = _lock_get(lock_id);

        if (!lock)
        {
            m68k_write_memory_32(err68k, ERROR_INVALID_LOCK);
            return 0;
        }

        /* to what a link leads to, never to the link itself: from another
         * drawer a relative one leads elsewhere */
        char real[PATH_MAX];

        result = -1;
        if (realpath(lock->linux_path, real)) {
            errno = EXDEV;
            if (vfs_same_volume(real, name_linux))
                result = link(real, name_linux);
        }
    }

    if (result != 0)
    {
        m68k_write_memory_32(err68k, errno2Amiga());
        return 0;
    }

    m68k_write_memory_32(err68k, 0);
    return 1;
}

/*
 * Phase 7: Assignment System
 *
 * These functions handle assign operations. Assigns are managed by the VFS
 * layer, and these functions bridge the m68k emucalls to VFS.
 */

/* Add or replace an assign */
int _dos_assign_add(uint32_t name68k, uint32_t path68k, uint32_t type)
{
    char *name = _mgetstr(name68k);
    char *path = _mgetstr(path68k);
    char linux_path[PATH_MAX];
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): name=%s, path=%s, type=%d\n", 
            name ? name : "NULL", path ? path : "NULL", type);
    
    if (!name || strlen(name) == 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): invalid name\n");
        return 0;
    }
    
    if (path && strlen(path) > 0) {
        _dos_path2linux(path, linux_path, sizeof(linux_path));
        DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): resolved Amiga path to: %s\n", linux_path);
        
        /* Verify the path exists */
        struct stat st;
        if (stat(linux_path, &st) != 0) {
            DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): path not found: %s (errno=%d)\n", linux_path, errno);
            return 0;
        }
        
        /* For directory assigns, ensure it's actually a directory */
        if (!S_ISDIR(st.st_mode)) {
            DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): not a directory: %s\n", linux_path);
            return 0;
        }
    } else {
        DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): empty path\n");
        linux_path[0] = '\0';
    }
    
    if (type == 3) {
        if (vfs_assign_add_path(name, linux_path)) {
            DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): add-path success\n");
            return 1;
        }

        DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): add-path failed\n");
        return 0;
    }

    /* type: 0 = ASSIGN_LOCK, 1 = ASSIGN_LATE, 2 = ASSIGN_PATH */
    assign_type_t atype = (type <= 2) ? (assign_type_t)type : ASSIGN_LOCK;

    DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): calling vfs_assign_add(name=%s, linux_path=%s, atype=%d)\n",
            name, linux_path, atype);

    if (vfs_assign_add(name, linux_path, atype)) {
        if (atype != ASSIGN_LOCK)
            vfs_assign_set_text(name, path);
        DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): success\n");
        return 1;
    }
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_assign_add(): vfs_assign_add failed\n");
    return 0;
}

/* Remove an assign */
int _dos_assign_remove(uint32_t name68k)
{
    char *name = _mgetstr(name68k);
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_assign_remove(): name=%s\n", name ? name : "NULL");
    
    if (!name || strlen(name) == 0) {
        return 0;
    }
    
    if (vfs_assign_remove(name)) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_assign_remove(): success\n");
        return 1;
    }
    
    return 0;
}

/* One assign: returns its type + 1 (1 lock, 2 late, 3 path; 0 if there is
 * no such assign) and writes its directories as Amiga paths, each
 * NUL-terminated, the list ended by an empty string (C:Assign, Phase 221). */
int _dos_assign_info(uint32_t name68k, uint32_t buf68k, uint32_t buflen)
{
    char *name = _mgetstr(name68k);
    const char *paths[32];
    char amiga[PATH_MAX];
    uint32_t offset = 0;
    int count, i;

    if (!name || !name[0] || !vfs_assign_exists(name))
        return 0;
    count = vfs_assign_get_paths(name, paths, 32);
    for (i = 0; i < count && buf68k; i++) {
        const char *p = paths[i];
        size_t len;
        if (!p)
            continue;
        if (_linux_path_to_amiga(p, amiga, sizeof(amiga)))
            p = amiga;
        len = strlen(p);
        if (offset + len + 2 >= buflen)
            break;
        for (size_t j = 0; j < len; j++)
            m68k_write_memory_8(buf68k + offset++, p[j]);
        m68k_write_memory_8(buf68k + offset++, 0);
    }
    if (buf68k && offset < buflen)
        m68k_write_memory_8(buf68k + offset, 0);
    return (int)vfs_assign_get_type(name) + 1;
}

/* List assigns - returns count and writes packed strings to buffer */
/* the entries of the dos DosList - devices (drives), their volumes and the
 * assigns - as "D<name>\0V<name>\0A<name>\0M<drawer>\0M<drawer>\0...\0"; L
 * instead of A is a late, P a path assign.  Returns a number that changes with
 * the entries and with what they stand for. */
int _dos_device_list(uint32_t buf68k, uint32_t buflen)
{
    const char *drives[64], *names[64], *paths[64];
    char amiga[PATH_MAX], self[80];
    int nd = vfs_drive_list(drives, 64);
    int na = vfs_assign_list(names, NULL, 64);
    uint32_t off = 0, state = 2166136261u;

    #define HASH(str) do { for (const char *h_ = (str); ; h_++) { \
        state = (state ^ (uint8_t)*h_) * 16777619u; if (!*h_) break; } } while (0)
    #define PUT(t, str) do { size_t l_ = strlen(str); \
        if (off + l_ + 3 >= buflen) goto full; \
        m68k_write_memory_8(buf68k + off++, (t)); \
        for (size_t j_ = 0; j_ < l_; j_++) m68k_write_memory_8(buf68k + off++, (str)[j_]); \
        m68k_write_memory_8(buf68k + off++, 0); HASH(str); } while (0)

    if (!buf68k || buflen < 4)
        return 0;
    for (int i = 0; i < nd; i++)
        PUT('D', drives[i]);
    for (int i = nd - 1; i >= 0; i--)       /* the one mounted last comes first */
        PUT('V', vfs_volume_of(drives[i]));
    for (int i = 0; i < na; i++) {
        assign_type_t type = vfs_assign_get_type(names[i]);
        const char *text = vfs_assign_get_text(names[i]);
        int np = vfs_assign_get_paths(names[i], paths, 64);

        PUT(type == ASSIGN_LATE ? 'L' : type == ASSIGN_PATH ? 'P' : 'A', names[i]);
        state = (state ^ (uint32_t)type) * 16777619u;
        if (type != ASSIGN_LOCK && text) {
            PUT('M', text);
            continue;
        }
        for (int j = 0; j < np; j++) {
            HASH(paths[j]);
            if (_linux_path_to_amiga(paths[j], amiga, sizeof(amiga)))
                PUT('M', amiga);
            else if (j == 0) {              /* on no volume: by its own name */
                snprintf(self, sizeof(self), "%s:", names[i]);
                PUT('M', self);
            }
        }
    }
full:
    #undef PUT
    #undef HASH
    m68k_write_memory_8(buf68k + off, 0);
    return (int)(state ? state : 1);
}

int _dos_assign_list(uint32_t buf68k, uint32_t buflen)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_assign_list(): buf=0x%08x, buflen=%d\n", buf68k, buflen);
    
    /* Get list of assigns from VFS */
    const char *names[64];
    const char *paths[64];
    char amiga_paths[64][PATH_MAX];
    int count = vfs_assign_list(names, paths, 64);
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_assign_list(): got %d assigns\n", count);
    
    if (buf68k == 0 || buflen == 0) {
        /* Just return the count */
        return count;
    }
    
    /* Write assigns to buffer as: name\0path\0name\0path\0...\0\0 */
    uint32_t offset = 0;
    int written = 0;
    
    for (int i = 0; i < count && offset < buflen - 2; i++) {
        size_t name_len = strlen(names[i]);
        const char *path = paths[i];
        size_t path_len;

        if (path && path[0] != '\0') {
            if (_linux_path_to_amiga(path, amiga_paths[i], sizeof(amiga_paths[i]))) {
                path = amiga_paths[i];
            }
        }

        path_len = path ? strlen(path) : 0;
        
        if (offset + name_len + 1 + path_len + 1 >= buflen - 1) {
            break; /* No more space */
        }
        
        /* Write name */
        for (size_t j = 0; j < name_len; j++) {
            m68k_write_memory_8(buf68k + offset++, names[i][j]);
        }
        m68k_write_memory_8(buf68k + offset++, '\0');
        
        /* Write path */
        if (path) {
            for (size_t j = 0; j < path_len; j++) {
                m68k_write_memory_8(buf68k + offset++, path[j]);
            }
        }
        m68k_write_memory_8(buf68k + offset++, '\0');
        
        written++;
    }
    
    /* Terminate with extra NUL */
    m68k_write_memory_8(buf68k + offset, '\0');
    
    return written;
}

int _dos_assign_remove_path(uint32_t name68k, uint32_t path68k)
{
    char *name = _mgetstr(name68k);
    char *path = _mgetstr(path68k);
    char linux_path[PATH_MAX];

    if (!name || !path || name[0] == '\0' || path[0] == '\0') {
        return 0;
    }

    if (!_dos_path2linux(path, linux_path, sizeof(linux_path)))
        return 0;

    return vfs_assign_remove_path(name, linux_path) ? 1 : 0;
}

int lxa_get_dos_use(int *locks, int *files)
{
    int nl = 0, nf = 0;

    for (int i = 1; i < MAX_LOCKS; i++)
        nl += g_locks[i].in_use;
    for (int i = 0; i < MAX_OPEN_FILES; i++)
        nf += g_open_files[i].in_use;
    if (locks)
        *locks = nl;
    if (files)
        *files = nf;
    return MAX_LOCKS - 1;
}

/* the drawers of the path may be made later */
static int _notify_stat(notify_entry_t *entry, struct stat *st)
{
    if (!entry->linux_path[0] && !vfs_resolve_path(entry->name, entry->linux_path, sizeof(entry->linux_path)))
        entry->linux_path[0] = 0;
    return entry->linux_path[0] ? stat(entry->linux_path, st) : -1;
}

static void _notify_snapshot(notify_entry_t *entry)
{
    struct stat st;

    if (_notify_stat(entry, &st) == 0) {
        entry->existed = true;
        entry->mtime = st.st_mtime;
        entry->size = st.st_size;
        entry->ino = st.st_ino;
        entry->dev = st.st_dev;
    } else {
        entry->existed = false;
        entry->mtime = 0;
        entry->size = 0;
        entry->ino = 0;
        entry->dev = 0;
    }
}

static bool _notify_changed(notify_entry_t *entry)
{
    struct stat st;
    bool exists_now = (_notify_stat(entry, &st) == 0);

    if (exists_now != entry->existed) {
        _notify_snapshot(entry);
        return true;
    }

    if (!exists_now) {
        return false;
    }

    if (st.st_mtime != entry->mtime ||
        st.st_size != entry->size ||
        st.st_ino != entry->ino ||
        st.st_dev != entry->dev) {
        _notify_snapshot(entry);
        return true;
    }

    return false;
}

int _dos_notify_start(uint32_t notify68k, uint32_t fullname68k, uint32_t flags)
{
    char *full_name = _mgetstr(fullname68k);

    if (!notify68k || !full_name || full_name[0] == '\0') {
        return 0;
    }

    for (int i = 0; i < MAX_NOTIFY_REQUESTS; i++) {
        if (g_notify_requests[i].in_use && g_notify_requests[i].notify68k == notify68k) {
            g_notify_requests[i].pending = (flags & NRF_NOTIFY_INITIAL) != 0;
            snprintf(g_notify_requests[i].name, sizeof(g_notify_requests[i].name), "%s", full_name);
            g_notify_requests[i].linux_path[0] = '\0';
            _notify_snapshot(&g_notify_requests[i]);
            return 1;
        }
    }

    for (int i = 0; i < MAX_NOTIFY_REQUESTS; i++) {
        if (!g_notify_requests[i].in_use) {
            g_notify_requests[i].in_use = true;
            g_notify_requests[i].notify68k = notify68k;
            g_notify_requests[i].pending = (flags & NRF_NOTIFY_INITIAL) != 0;
            snprintf(g_notify_requests[i].name, sizeof(g_notify_requests[i].name), "%s", full_name);
            g_notify_requests[i].linux_path[0] = '\0';
            _notify_snapshot(&g_notify_requests[i]);
            return 1;
        }
    }

    return 0;
}

void _dos_notify_end(uint32_t notify68k)
{
    for (int i = 0; i < MAX_NOTIFY_REQUESTS; i++) {
        if (g_notify_requests[i].in_use && g_notify_requests[i].notify68k == notify68k) {
            memset(&g_notify_requests[i], 0, sizeof(g_notify_requests[i]));
            break;
        }
    }
}

uint32_t _dos_notify_poll(void)
{
    for (int i = 0; i < MAX_NOTIFY_REQUESTS; i++) {
        if (!g_notify_requests[i].in_use) {
            continue;
        }

        if (!g_notify_requests[i].pending && !_notify_changed(&g_notify_requests[i])) {
            continue;
        }

        g_notify_requests[i].pending = false;
        return g_notify_requests[i].notify68k;
    }

    return 0;
}

/*
 * Phase 10: File Handle Utilities
 */

/* The host path of an open file: the one it was opened with, which is in a
 * volume also when a link of the host leads out of it.  When something else
 * has that name now, what the host says (/proc/self/fd or F_GETPATH). */
static int _get_path_from_fd(int fd, char *buf, size_t bufsize)
{
    for (int i = 0; i < MAX_OPEN_FILES; i++)
    {
        open_file_entry_t *f = &g_open_files[i];
        struct stat st;

        if (f->in_use && f->fd == fd && f->path && strlen(f->path) < bufsize && stat(f->path, &st) == 0 &&
            st.st_dev == f->dev && st.st_ino == f->ino)
        {
            strcpy(buf, f->path);
            return 1;
        }
    }
    if (lxa_fd_path(fd, buf, bufsize) < 0) {
        DPRINTF(LOG_DEBUG, "lxa: _get_path_from_fd(): fd path lookup failed for fd=%d: %s\n", fd, strerror(errno));
        return 0;
    }
    return 1;
}

/* Convert Linux path back to Amiga path (best effort) */
static int _linux_path_to_amiga(const char *linux_path, char *amiga_buf, size_t bufsize)
{
    if (vfs_path_to_amiga(linux_path, amiga_buf, bufsize)) {
        return 1;
    }
    
    /* No matching assign found - use the Linux path as-is */
    strncpy(amiga_buf, linux_path, bufsize - 1);
    amiga_buf[bufsize - 1] = '\0';
    return 1;
}

/* DupLockFromFH - Get a lock from an open file handle */
uint32_t _dos_duplockfromfh(uint32_t fh68k)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_duplockfromfh(): fh=0x%08x\n", fh68k);
    
    int fd = m68k_read_memory_32(fh68k + 36);   /* fh_Args */
    int kind = m68k_read_memory_32(fh68k + 32); /* fh_Func3 */
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_duplockfromfh(): fd=%d, kind=%d\n", fd, kind);
    
    if (kind == FILE_KIND_CONSOLE) {
        /* Console doesn't have a meaningful lock */
        return 0;
    }
    
    /* Get the path from the fd */
    char linux_path[PATH_MAX];
    if (!_get_path_from_fd(fd, linux_path, sizeof(linux_path))) {
        return 0;
    }
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_duplockfromfh(): linux_path='%s'\n", linux_path);
    
    /* The lock refers to the open object itself (RKRM: DupLockFromFH
     * returns a shared lock on the file the handle is open on). */
    /* Check if the path exists */
    struct stat st;
    if (stat(linux_path, &st) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_duplockfromfh(): stat failed: %s\n", strerror(errno));
        return 0;
    }
    
    /* Allocate a lock entry */
    int lock_id = _lock_alloc();
    if (lock_id == 0) {
        return 0;
    }
    
    lock_entry_t *lock = &g_locks[lock_id];
    strncpy(lock->linux_path, linux_path, sizeof(lock->linux_path) - 1);
    
    /* Try to build an Amiga path */
    char amiga_path[PATH_MAX];
    _linux_path_to_amiga(linux_path, amiga_path, sizeof(amiga_path));
    strncpy(lock->amiga_path, amiga_path, sizeof(lock->amiga_path) - 1);

    lock->is_dir = S_ISDIR(st.st_mode);
    lock->dir = NULL;
    lock->access_mode = SHARED_LOCK;
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_duplockfromfh(): returning lock_id=%d\n", lock_id);
    return _lock_export(lock_id);
}

/* ExamineFH - Examine an open file handle */
int _dos_examinefh(uint32_t fh68k, uint32_t fib68k)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_examinefh(): fh=0x%08x, fib=0x%08x\n", fh68k, fib68k);
    
    int fd = m68k_read_memory_32(fh68k + 36);   /* fh_Args */
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_examinefh(): fd=%d\n", fd);
    
    /* Get file info via fstat */
    struct stat st;
    if (fstat(fd, &st) != 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_examinefh(): fstat failed: %s\n", strerror(errno));
        return 0;
    }
    
    /* Clear the FIB first */
    for (int i = 0; i < FIB_SIZE; i++) {
        m68k_write_memory_8(fib68k + i, 0);
    }
    
    /* Get the filename from the fd */
    char linux_path[PATH_MAX];
    const char *filename = "";
    if (_get_path_from_fd(fd, linux_path, sizeof(linux_path))) {
        const char *last_slash = strrchr(linux_path, '/');
        filename = vfs_amiga_component(last_slash ? last_slash + 1 : linux_path);
    }
    
    /* Fill the FileInfoBlock */
    m68k_write_memory_32(fib68k + FIB_fib_DiskKey, (uint32_t)st.st_ino);
    
    int32_t type = S_ISDIR(st.st_mode) ? ST_USERDIR : ST_FILE;
    m68k_write_memory_32(fib68k + FIB_fib_DirEntryType, type);
    m68k_write_memory_32(fib68k + FIB_fib_EntryType, type);
    
    /* Write filename */
    int namelen = strlen(filename);
    if (namelen > 107) namelen = 107;
    for (int i = 0; i < namelen; i++) {
        m68k_write_memory_8(fib68k + FIB_fib_FileName + i, filename[i]);
    }
    m68k_write_memory_8(fib68k + FIB_fib_FileName + namelen, 0);
    
    m68k_write_memory_32(fib68k + FIB_fib_Protection, _amiga_protection_fd(fd, st.st_mode));
    _fib_size(fib68k, linux_path, &st);
    
    _unix_timespec_to_datestamp(st.st_mtime, st.st_mtim.tv_nsec, fib68k + FIB_fib_Date);
    
    /* Read file comment from xattr or sidecar */
    if (linux_path[0]) {
        _read_file_comment(linux_path, fib68k);
    }
    
    _write_owner_info(fib68k, 0);
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_examinefh(): success, type=%d, size=%ld\n", type, (long)st.st_size);
    return 1;
}

/* NameFromFH - Get the full path name from a file handle */
int _dos_namefromfh(uint32_t fh68k, uint32_t buf68k, uint32_t len)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_namefromfh(): fh=0x%08x, buf=0x%08x, len=%d\n", fh68k, buf68k, len);
    
    int fd = m68k_read_memory_32(fh68k + 36);   /* fh_Args */
    int kind = m68k_read_memory_32(fh68k + 32); /* fh_Func3 */
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_namefromfh(): fd=%d, kind=%d\n", fd, kind);
    
    if (kind == FILE_KIND_CONSOLE) {
        /* Console doesn't have a meaningful path */
        const char *console = "CONSOLE:";
        int clen = strlen(console);
        if ((uint32_t)clen >= len) {
            g_dos_last_error = ERROR_LINE_TOO_LONG;
            return 0;
        }
        for (int i = 0; i <= clen; i++) {
            m68k_write_memory_8(buf68k + i, console[i]);
        }
        return 1;
    }
    
    g_dos_last_error = ERROR_OBJECT_NOT_FOUND;
    /* Get the Linux path from the fd */
    char linux_path[PATH_MAX];
    if (!_get_path_from_fd(fd, linux_path, sizeof(linux_path))) {
        return 0;
    }
    
    /* Convert to Amiga path */
    char amiga_path[PATH_MAX];
    if (!_linux_path_to_amiga(linux_path, amiga_path, sizeof(amiga_path))) {
        return 0;
    }
    
    /* Write to m68k buffer */
    size_t path_len = strlen(amiga_path);
    if (path_len >= len) {
        g_dos_last_error = ERROR_LINE_TOO_LONG;
        return 0;
    }
    
    for (size_t i = 0; i <= path_len; i++) {
        m68k_write_memory_8(buf68k + i, amiga_path[i]);
    }
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_namefromfh(): returning '%s'\n", amiga_path);
    return 1;
}

/* ParentOfFH - Get a lock on the parent directory of an open file */
uint32_t _dos_parentoffh(uint32_t fh68k)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_parentoffh(): fh=0x%08x\n", fh68k);
    
    int fd = m68k_read_memory_32(fh68k + 36);   /* fh_Args */
    int kind = m68k_read_memory_32(fh68k + 32); /* fh_Func3 */
    
    if (kind == FILE_KIND_CONSOLE) {
        return 0;
    }
    
    /* Get the Linux path from the fd */
    char linux_path[PATH_MAX];
    if (!_get_path_from_fd(fd, linux_path, sizeof(linux_path))) {
        return 0;
    }
    
    /* Get the parent directory, never one outside the volumes */
    char parent[PATH_MAX];
    if (!vfs_parent(linux_path, parent, sizeof(parent))) {
        return 0;
    }
    strcpy(linux_path, parent);
    
    /* Check if parent exists */
    struct stat st;
    if (stat(linux_path, &st) != 0) {
        return 0;
    }
    
    /* Allocate a lock for the parent */
    int lock_id = _lock_alloc();
    if (lock_id == 0) {
        return 0;
    }
    
    lock_entry_t *lock = &g_locks[lock_id];
    strncpy(lock->linux_path, linux_path, sizeof(lock->linux_path) - 1);
    
    char amiga_path[PATH_MAX];
    _linux_path_to_amiga(linux_path, amiga_path, sizeof(amiga_path));
    strncpy(lock->amiga_path, amiga_path, sizeof(lock->amiga_path) - 1);

    lock->is_dir = TRUE;
    lock->dir = NULL;
    lock->access_mode = SHARED_LOCK;
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_parentoffh(): returning lock_id=%d\n", lock_id);
    return _lock_export(lock_id);
}

/* OpenFromLock - Convert a lock to a file handle (lock is consumed) */
int _dos_openfromlock(uint32_t lock_id, uint32_t fh68k)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_openfromlock(): lock_id=%d, fh=0x%08x\n", lock_id, fh68k);
    
    lock_entry_t *lock = _lock_get(lock_id);
    if (!lock) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_openfromlock(): invalid lock_id\n");
        return 0;
    }
    
    /* Can only open files, not directories */
    if (lock->is_dir) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_openfromlock(): cannot open directory\n");
        return 0;
    }
    
    /* Open the file for reading, unless its name leads elsewhere by now */
    if (vfs_link_misled(lock->linux_path)) {
        m68k_write_memory_32(fh68k + 40, ERROR_OBJECT_NOT_FOUND);  /* fh_Arg2 */
        return 0;
    }
    int fd = open(lock->linux_path, O_RDONLY);
    if (fd < 0) {
        DPRINTF(LOG_DEBUG, "lxa: _dos_openfromlock(): open failed: %s\n", strerror(errno));
        m68k_write_memory_32(fh68k + 40, errno2Amiga());  /* fh_Arg2 */
        return 0;
    }
    
    /* Set up the file handle */
    fd = lxa_fd_virtualize(fd);
    m68k_write_memory_32(fh68k + 36, fd);                /* fh_Args */
    m68k_write_memory_32(fh68k + 32, FILE_KIND_REGULAR); /* fh_Func3 */
    m68k_write_memory_32(fh68k + 8, _volume_port(_volume_node_of_path(lock->linux_path)));     /* fh_Type */
    _open_file_register(fh68k, fd, lock->access_mode == EXCLUSIVE_LOCK, lock->linux_path);

    /* Free the lock - it's consumed */
    _lock_free(lock_id);
    
    DPRINTF(LOG_DEBUG, "lxa: _dos_openfromlock(): success, fd=%d\n", fd);
    return 1;
}

static bool _has_input(int fd, int timeout_ms)
{
    struct pollfd p = { .fd = fd, .events = POLLIN };

    /* an error is an answer, too: Read() reports it */
    return poll(&p, 1, timeout_ms) > 0;
}

/* WaitForChar - Check if input is available on a file handle */
int _dos_waitforchar(uint32_t fh68k, uint32_t timeout_us)
{
    DPRINTF(LOG_DEBUG, "lxa: _dos_waitforchar(): fh=0x%08x, timeout=%u us\n", fh68k, timeout_us);
    
    int fd = m68k_read_memory_32(fh68k + 36);   /* fh_Args */
    int kind = m68k_read_memory_32(fh68k + 32); /* fh_Func3 */

    if (kind == FILE_KIND_CONSOLE && !lxa_host_console_input_empty())
        return 1;
    if (kind == FILE_KIND_CONSOLE)
        fd = STDIN_FILENO;

    /* liblxa: the host stdin is detached; no injected input means the
     * timeout elapses (in virtual time, so it stays deterministic). */
    if (kind == FILE_KIND_CONSOLE && g_console_stdin_detached)
    {
        vclock_advance_us(timeout_us);
        return 0;
    }
    
    /* a handle that is no host file (NIL:, a handler's, a garbage
     * pointer, an fd out of range): no input arrives, the timeout elapses.  FD_SET() must not
     * see such an fd (Fred Fish Xlisp: host SIGBUS, Phase 237b). */
    if ((kind != FILE_KIND_REGULAR && kind != FILE_KIND_CONSOLE) || fd < 0 || fd >= FD_SETSIZE)
    {
        if (g_console_stdin_detached)
            vclock_advance_us(timeout_us);
        return 0;
    }

    /* liblxa runs on the virtual clock: never block in real time - poll,
     * and let the timeout pass in virtual time (Fred Fish Hextract waited
     * on a non-console handle and stalled the emulator in wall-clock time) */
    if (g_console_stdin_detached)
    {
        if (_has_input(fd, 0))
            return 1;
        vclock_advance_us(timeout_us);
        return 0;
    }

    /* The other tasks go on during a long wait: dos.library asks again after
     * each tick.  Not on the virtual clock, where a tick takes no time. */
    if (timeout_us >= WAITFORCHAR_TICK_US && !vclock_deterministic())
        return _has_input(fd, 0) ? 1 : WAITFORCHAR_AGAIN;

    /* lxa's own timer signal interrupts the wait 50 times a second */
    struct timespec start, now;
    int64_t left = timeout_us;

    clock_gettime(CLOCK_MONOTONIC, &start);
    while (!_has_input(fd, left > 200000 ? 200 : (int)((left + 999) / 1000)))
    {
        clock_gettime(CLOCK_MONOTONIC, &now);
        left = timeout_us - ((now.tv_sec - start.tv_sec) * 1000000LL + (now.tv_nsec - start.tv_nsec) / 1000);
        if (left <= 0 || lxa_cli_must_end())
            return 0;
    }
    return 1;
}
