/* the calls lxaprobe.library and lxaprobe.device note, shared with the probes
 * that write those files */
#include <exec/ports.h>
#include <exec/io.h>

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
    struct IORequest *io;           /* the device's Open and Close: the request */
};
