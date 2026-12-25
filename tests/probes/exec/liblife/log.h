/* the calls lxaprobe.library notes, shared with the probes that write
 * the library */
#include <exec/ports.h>

#define LOG_NAME "lxaprobe.log"
#define LOG_MAX  64

enum { LOG_PLAIN, LOG_INIT_FAILS, LOG_INIT_WAITS, LOG_OPEN_FAILS };

struct Log {
    struct MsgPort port;            /* public, LOG_NAME */
    struct Task *opener;
    LONG mode, n;
    /* called by each vector in its own context, may be NULL */
    void (*hook)(struct Log *log, char what);
    struct { char what; UBYTE forbidden, byOpener, pad; } ev[LOG_MAX];
};
