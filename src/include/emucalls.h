#ifndef HAVE_EMUCALLS_H
#define HAVE_EMUCALLS_H

/*
 * The instruction of an emulator call; its number is in D0.  Motorola has reserved
 * this opcode, and every 680x0 takes the exception for an illegal instruction.
 * It must not be ILLEGAL ($4AFC), which belongs to the programs: debuggers put it
 * where a program is to stop, whatever D0 holds then (probe exec/illegal).
 *
 * The limit: lxa does not look where the opcode is, because its disk libraries and
 * its own commands use it in RAM, too.  A program that comes upon $4AFB with the
 * number of a call in D0, a runaway one for instance, makes that call instead of
 * taking the exception; EMU_CALL_STOP ends lxa then without a word.  With any other
 * number in D0 it is an illegal instruction.
 *
 * lxa's libraries and devices on disk may be used on another system (an Amiga, a free
 * Kickstart).  They look for the RomTag with this name, which only lxa's ROM has, and
 * make no call without it: disklib_in_lxa() in sys/Libs/disklib_support.c.
 */
#define LXA_ROMTAG_NAME        "lxa.rom"
#define EMU_CALL_OPCODE        0x4afb
#define EMU_CALL_INSTR         ".short 0x4afb"

#define EMU_CALL_LPUTC         1
#define EMU_CALL_STOP          2
#define EMU_CALL_TRACE         3
#define EMU_CALL_LPUTS         4
#define EMU_CALL_EXCEPTION     5
#define EMU_CALL_WAIT          6
#define EMU_CALL_LOADED        7
#define EMU_CALL_MONITOR       8
#define EMU_CALL_LOADFILE      9
#define EMU_CALL_SYMBOL       10
#define EMU_CALL_GETSYSTIME   11
#define EMU_CALL_GETARGS      12
#define EMU_CALL_DELAY        13   /* Delay with interrupt processing: d1=milliseconds */
#define EMU_CALL_SUPERVISOR   14   /* () -> 1 if the caller runs in supervisor mode (interrupt) */
#define EMU_CALL_GETSTACK     15   /* () -> stack size requested for the program (0: default) */
#define EMU_CALL_GETPRI       16   /* () -> priority for the program (0, as from a shell) */
#define EMU_CALL_EXIT        127

/*
 * DOS Library emucalls (1000-1999)
 */

/* Basic File I/O (Phase 2) */
#define EMU_CALL_DOS_OPEN      1000
#define EMU_CALL_DOS_READ      1001
#define EMU_CALL_DOS_SEEK      1002
#define EMU_CALL_DOS_CLOSE     1003
#define EMU_CALL_DOS_INPUT     1004
#define EMU_CALL_DOS_OUTPUT    1005
#define EMU_CALL_DOS_WRITE     1006

/* Locks & Examination API (Phase 3) */
#define EMU_CALL_DOS_LOCK      1007  /* Lock(name, mode) -> lock_id or 0 */
#define EMU_CALL_DOS_UNLOCK    1008  /* UnLock(lock_id) */
#define EMU_CALL_DOS_DUPLOCK   1009  /* DupLock(lock_id) -> lock_id */
#define EMU_CALL_DOS_EXAMINE   1010  /* Examine(lock_id, fib68k) -> success */
#define EMU_CALL_DOS_EXNEXT    1011  /* ExNext(lock_id, fib68k) -> success */
#define EMU_CALL_DOS_INFO      1012  /* Info(lock_id, infodata68k) -> success */
#define EMU_CALL_DOS_SAMELOCK  1013  /* SameLock(lock1, lock2) -> result */
#define EMU_CALL_DOS_PARENTDIR 1014  /* ParentDir(lock_id) -> lock_id */
#define EMU_CALL_DOS_CREATEDIR 1015  /* CreateDir(name) -> lock_id */
#define EMU_CALL_DOS_CURRENTDIR 1016 /* CurrentDir(lock_id) -> old_lock_id */
#define EMU_CALL_DOS_DELETE    1017  /* DeleteFile(name) -> success */
#define EMU_CALL_DOS_RENAME    1018  /* Rename(old, new) -> success */
#define EMU_CALL_DOS_SETPROTECTION 1019 /* SetProtection(name, mask) -> success */
#define EMU_CALL_DOS_SETCOMMENT 1020 /* SetComment(name, comment) -> success */
#define EMU_CALL_DOS_NAMEFROMLOCK 1021 /* NameFromLock(lock, buf, len) -> success */
#define EMU_CALL_DOS_FLUSH     1022  /* Flush(fh) -> success */

/* Phase 7: Assignment System */
#define EMU_CALL_DOS_ASSIGN_ADD    1030  /* AssignAdd(name, path, type) -> success; type 3 appends path */
#define EMU_CALL_DOS_ASSIGN_REMOVE 1031  /* AssignRemove(name) -> success */
#define EMU_CALL_DOS_ASSIGN_LIST   1032  /* AssignList(buf, buflen) -> count */
#define EMU_CALL_DOS_ASSIGN_REMOVE_PATH 1033  /* AssignRemovePath(name, path) -> success */
/* 1034 is free (was GetDeviceProc, which works on the DosList now) */
#define EMU_CALL_DOS_NOTIFY_START  1035  /* StartNotify(notify, fullname, flags) -> success */
#define EMU_CALL_DOS_NOTIFY_END    1036  /* EndNotify(notify) */
#define EMU_CALL_DOS_NOTIFY_POLL   1037  /* Poll next changed notify -> notify ptr, 0, or: */
#define LXA_NOTIFY_BREAK           1     /* ... Ctrl-C at the terminal lxa was started from */
#define EMU_CALL_DOS_ASSIGN_INFO   1038  /* AssignInfo(name, buf, buflen) -> type+1 (0: none); buf = paths, NUL-separated */

/* Phase 10: File Handle Utilities */
#define EMU_CALL_DOS_DUPLOCKFROMFH 1040  /* DupLockFromFH(fh) -> lock_id */
#define EMU_CALL_DOS_EXAMINEFH     1041  /* ExamineFH(fh, fib68k) -> success */
#define EMU_CALL_DOS_NAMEFROMFH    1042  /* NameFromFH(fh, buf, len) -> success */
#define EMU_CALL_DOS_PARENTOFFH    1043  /* ParentOfFH(fh) -> lock_id */
#define EMU_CALL_DOS_OPENFROMLOCK  1044  /* OpenFromLock(lock) -> fh */
#define EMU_CALL_DOS_WAITFORCHAR   1045  /* WaitForChar(fh, timeout) -> success, or: */
#define WAITFORCHAR_AGAIN          2     /* nothing yet, ask again after a tick */
#define WAITFORCHAR_TICK_US        20000
#define EMU_CALL_DOS_SETFILESIZE   1046  /* SetFileSize(fh, offset, mode) -> size */
#define EMU_CALL_DOS_SETFILEDATE   1047  /* SetFileDate(name, date, errptr) -> success */
#define EMU_CALL_DOS_READLINK      1048  /* ReadLink(path, buffer, size, errptr) -> len */
#define EMU_CALL_DOS_MAKELINK      1049  /* MakeLink(name, dest, soft, errptr) -> success */
#define EMU_CALL_DOS_LOCKRECORD    1054  /* LockRecord(fh, offset, length, mode, timeout) -> success */
#define EMU_CALL_DOS_UNLOCKRECORD  1055  /* UnLockRecord(fh, offset, length) -> success */
#define EMU_CALL_DOS_CHANGEMODE    1056  /* ChangeMode(type, object, newmode, errptr) -> success */
#define EMU_CALL_DOS_SETOWNER      1057  /* SetOwner(name, owner_info, errptr) -> success */
#define EMU_CALL_DOS_LOCK_TABLES   1072  /* (locks, volumes, fs port): FileLock and volume node tables (Phase 237c) */
#define EMU_CALL_DOS_VOLNODE       1073  /* (name) -> the DLT_VOLUME node of a volume */
#define EMU_CALL_DOS_IOCOST        1074  /* (on) 0: batch file-operation costs (LoadSeg), 1: charge them */
#define EMU_CALL_DOS_IOCOST_TAKE   1075  /* (buf) -> 0/1; the end of the file operations' time (cycles hi/lo) to buf */
#define EMU_CALL_DOS_IOCOST_BUSY   1076  /* (hi, lo) consume the cycles left until then */
#define EMU_CALL_DOS_IOSLEEP       1077  /* (task, hi, lo) -> 0/1: the task sleeps until then */
#define EMU_CALL_DOS_IOWAKE        1078  /* (idle) -> a sleeping task whose time has come, or 0;
                                            idle: the clock skips to the next one within the slice;
                                            (2, task): forget the task */
#define EMU_CALL_DOS_DEVICE_LIST   1071  /* (buf, buflen) -> count; "D"/"V"/"A" + name, NUL-separated (Phase 237c) */
#define EMU_CALL_DOS_ISINTERACTIVE 1070  /* (host fd of a console handle) -> 0/1; LXA_STDIO_FILE=1 makes stdin/stdout "files" */
#define EMU_CALL_DOS_LASTERROR     1069  /* () -> AmigaDOS error code of the last failed
                                              * Lock/CreateDir/DeleteFile/Rename/ParentDir */

/* Phase 78-P: trackdisk.device hosted image I/O */
#define EMU_CALL_TRACKDISK_READ    1050  /* TrackdiskRead(unit, data, len, offset, ext) -> ioerr */
#define EMU_CALL_TRACKDISK_WRITE   1051  /* TrackdiskWrite(unit, data, len, offset, ext) -> ioerr */
#define EMU_CALL_TRACKDISK_FORMAT  1052  /* TrackdiskFormat(unit, data, len, offset, ext) -> ioerr */
#define EMU_CALL_TRACKDISK_SEEK    1053  /* TrackdiskSeek(unit, offset, ext) -> ioerr */

/*
 * Graphics Library emucalls (2000-2999)
 *
 * Phase 13: Graphics Foundation
 * These emucalls bridge the m68k graphics.library to host SDL2 display.
 */

/* Display Management */
#define EMU_CALL_GFX_INIT          2000  /* Initialize display subsystem */
#define EMU_CALL_GFX_SHUTDOWN      2001  /* Shutdown display subsystem */
#define EMU_CALL_GFX_OPEN_DISPLAY  2002  /* Open display: (width, height, depth) -> handle */
#define EMU_CALL_GFX_CLOSE_DISPLAY 2003  /* Close display: (handle) */
#define EMU_CALL_GFX_REFRESH       2004  /* Refresh display: (handle) */

/* Palette Management */
#define EMU_CALL_GFX_SET_COLOR     2010  /* Set color: (handle, index, rgb) */
#define EMU_CALL_GFX_SET_PALETTE4  2011  /* Set palette RGB4: (handle, start, count, colors_ptr) */
#define EMU_CALL_GFX_SET_PALETTE32 2012  /* Set palette RGB32: (handle, start, count, colors_ptr) */

/* Pixel/Rect Operations */
#define EMU_CALL_GFX_WRITE_PIXEL   2020  /* Write pixel: (handle, x, y, pen) */
#define EMU_CALL_GFX_READ_PIXEL    2021  /* Read pixel: (handle, x, y) -> pen */
#define EMU_CALL_GFX_RECT_FILL     2022  /* Fill rect: (handle, x1, y1, x2, y2, pen) */
#define EMU_CALL_GFX_DRAW_LINE     2023  /* Draw line: (handle, x1, y1, x2, y2, pen) */

/* Bitmap Updates */
#define EMU_CALL_GFX_UPDATE_PLANAR 2030  /* Update from planar: (handle, x, y, w, h, planes_ptr, bpr, depth) */
#define EMU_CALL_GFX_UPDATE_CHUNKY 2031  /* Update from chunky: (handle, x, y, w, h, pixels_ptr, pitch) */

/* Text() interception hook (Phase 130)
 *
 * Called from _graphics_Text() before rendering each text string.
 * D1 = emulated pointer to string (CONST_STRPTR)
 * D2 = character count (UWORD)
 * D3 = x position (WORD, after baseline/layer adjustment)
 * D4 = y position (WORD, after baseline/layer adjustment)
 * Returns nothing.
 */
#define EMU_CALL_GFX_TEXT_HOOK     2051

/* Bitmap-to-bitmap blit (Phase 112)
 *
 * Host-side native-C implementation of graphics.library BltBitMap().
 * D1 points to a packed argument struct in m68k memory (see
 * struct LxaBltBitMapArgs in src/rom/lxa_graphics.c). Returns the
 * planesAffected mask in D0.
 *
 * BltBitMap dispatches to native host code, never to interpreted m68k.
 * All 256 minterms supported.
 */
#define EMU_CALL_GFX_BLT_BITMAP    2050  /* Native BltBitMap: (args_ptr) -> planesAffected */
#define EMU_CALL_GFX_BLT_CLEAR     2052  /* BltClear fill: (addr, bytes, pattern word) */
#define EMU_CALL_GFX_CHARGE        2053  /* (us, plane words): a RastPort blit's 3.1 time (Phase 237e) */

/* RTG (Phases 241/242): d1 = RTG_OP_*, d2..d5 = arguments (src/include/lxa_rtg.h) */
#define EMU_CALL_GFX_RTG           2070

/* Query Functions */
#define EMU_CALL_GFX_GET_SIZE      2040  /* Get display size: (handle) -> packed w/h/d */
#define EMU_CALL_GFX_AVAILABLE     2041  /* Check if SDL2 available: () -> bool */
#define EMU_CALL_GFX_POLL_EVENTS   2042  /* Poll events: () -> quit_requested */

/*
 * Intuition Library emucalls (3000-3999)
 *
 * Phase 13.5: Screen Management
 * These emucalls bridge the m68k intuition.library to host display.
 */

/* Screen Management */
#define EMU_CALL_INT_OPEN_SCREEN   3000  /* OpenScreen: (width, height, depth, title_ptr) -> display_handle */
#define EMU_CALL_INT_CLOSE_SCREEN  3001  /* CloseScreen: (display_handle) -> success */
#define EMU_CALL_INT_REFRESH_SCREEN 3002 /* RefreshScreen: (display_handle, planes_ptr, bpr, depth) */
#define EMU_CALL_INT_SET_SCREEN_BITMAP 3003 /* SetScreenBitmap: (display_handle, planes_ptr, bpr_depth) */

/* Input Handling (Phase 14) */
#define EMU_CALL_INT_POLL_INPUT    3010  /* Poll for input: () -> event_type (0=none, 1=mouse, 2=key, 3=close) */
#define EMU_CALL_INT_GET_MOUSE_POS 3011  /* Get mouse position: () -> (x << 16) | y */
#define EMU_CALL_INT_GET_MOUSE_BTN 3012  /* Get mouse button state: () -> button_code (IECODE_LBUTTON, etc) */
#define EMU_CALL_INT_GET_KEY       3013  /* Get key event: () -> rawkey | (qualifier << 16) */
#define EMU_CALL_INT_GET_EVENT_WIN 3014  /* Get the window a close event is for: () -> struct Window * */
#define EMU_CALL_INT_GET_EVENT_SCR 3015  /* Get the screen a pointer event is for: () -> struct Screen *, 0: the one at the position */

/* Rootless Windowing (Phase 15) */
#define EMU_CALL_INT_OPEN_WINDOW   3020  /* Open window: (screen_handle, x, y, w, h, title_ptr) -> window_handle */
#define EMU_CALL_INT_CLOSE_WINDOW  3021  /* Close window: (window_handle) -> success */
#define EMU_CALL_INT_MOVE_WINDOW   3022  /* Move window: (window_handle, x, y) -> success */
#define EMU_CALL_INT_SIZE_WINDOW   3023  /* Resize window: (window_handle, w, h) -> success */
#define EMU_CALL_INT_WINDOW_TOFRONT 3024 /* Bring window to front: (window_handle) -> success */
#define EMU_CALL_INT_WINDOW_TOBACK  3025 /* Send window to back: (window_handle) -> success */
#define EMU_CALL_INT_SET_TITLE     3026  /* Set window title: (window_handle, title_ptr) -> success */
#define EMU_CALL_INT_REFRESH_WINDOW 3027 /* Refresh window: (window_handle, planes_ptr, bpr, depth) */
#define EMU_CALL_INT_GET_ROOTLESS  3028  /* Get rootless mode: () -> bool */
#define EMU_CALL_INT_ATTACH_WINDOW 3029  /* Attach emulated Window*: (window_handle, window_ptr) -> success */
#define EMU_CALL_INT_FORCE_FULL_REDRAW 3030 /* Force IDCMP_REFRESHWINDOW to all open windows: () -> count */
#define EMU_CALL_INT_INPUT_PENDING 3031 /* Input event or forced redraw waiting: () -> bool (Phase 251) */

/*
 * Timer Device emucalls (3500-3599)
 *
 * Phase 45: Async I/O & Timer Completion
 * These emucalls manage the host-side timer queue for TR_ADDREQUEST.
 */
#define EMU_CALL_TIMER_ADD         3500  /* Add timer request: d1=ioreq_ptr, d2=delay_secs, d3=delay_micros -> success */
#define EMU_CALL_TIMER_REMOVE      3501  /* Remove timer request: d1=ioreq_ptr -> success */
#define EMU_CALL_TIMER_CHECK       3502  /* Check expired timers: () -> count */
#define EMU_CALL_TIMER_GET_EXPIRED 3503  /* Get next expired timer: () -> ioreq_ptr or 0 */
#define EMU_CALL_TIMER_FRAMES      3504  /* Frames gone by since the start, never set nor stepped: () -> count */

/*
 * Audio Device emucalls (3600-3699)
 */
#define EMU_CALL_AUDIO_PLAY        3600  /* Play a write after those before it: d1=(cycles<<8)|channel, d2=data, d3=len, d4=period, d5=volume; 0: too many wait */
#define EMU_CALL_AUDIO_STOP        3601  /* Stop a channel: d1=channel, d2=only what is queued; 0: a write has ended, ask for the progress first */
#define EMU_CALL_AUDIO_PROGRESS    3602  /* d1=channel: (cycles that ended since the last call << 1) | still playing */

/*
 * Console Device emucalls (4000-4099)
 */
#define EMU_CALL_CON_READ          4000  /* Read from console: (buf, len) -> bytes_read (-1 if no data yet) */
#define EMU_CALL_CON_INPUT_READY   4001  /* Check if input is ready: () -> bool */

/*
 * Test Infrastructure emucalls (4100-4199)
 *
 * Phase 21: UI Testing Infrastructure
 * These emucalls allow automated testing by injecting input events
 * and capturing screen output programmatically.
 */

/* Input Injection */
#define EMU_CALL_TEST_INJECT_KEY     4100  /* Inject key: d1=rawkey, d2=qualifier, d3=down -> success */
#define EMU_CALL_TEST_INJECT_STRING  4101  /* Inject string as keys: a0=string_ptr -> success */
#define EMU_CALL_TEST_INJECT_MOUSE   4102  /* Inject mouse: d1=(x<<16)|y, d2=buttons, d3=event_type -> success */

/* Screen Capture */
#define EMU_CALL_TEST_CAPTURE_SCREEN 4110  /* Capture screen: a0=filename_ptr, d1=display_handle -> success */
#define EMU_CALL_TEST_CAPTURE_WINDOW 4111  /* Capture window: a0=filename_ptr, d1=window_handle -> success */
#define EMU_CALL_TEST_COMPARE_SCREEN 4112  /* Compare screen to PNG: a0=filename_ptr, d1=display_handle -> similarity (0-100) */

/* Test Control */
#define EMU_CALL_TEST_SET_HEADLESS   4120  /* Set headless mode: d1=enable -> previous_state */
#define EMU_CALL_TEST_GET_HEADLESS   4121  /* Get headless mode: () -> is_headless */
#define EMU_CALL_TEST_WAIT_IDLE      4122  /* Wait for event queue empty: d1=timeout_ms -> success */

/*
 * IEEE Double Precision Math emucalls (5000-5099)
 *
 * Phase 61: mathieeedoubbas.library
 * These emucalls bridge the m68k IEEE double math to host native double.
 * Double values are passed/returned as two 32-bit values: d1=hi, d2=lo
 * For two-operand functions: d1:d2=left, d3:d4=right
 */
#define EMU_CALL_IEEEDP_FIX          5000  /* IEEEDPFix: d1:d2=double -> d0=LONG */
#define EMU_CALL_IEEEDP_FLT          5001  /* IEEEDPFlt: d1=LONG -> d0:d1=double */
#define EMU_CALL_IEEEDP_CMP          5002  /* IEEEDPCmp: d1:d2=left, d3:d4=right -> d0=-1,0,1 */
#define EMU_CALL_IEEEDP_TST          5003  /* IEEEDPTst: d1:d2=double -> d0=-1,0,1 */
#define EMU_CALL_IEEEDP_ABS          5004  /* IEEEDPAbs: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_NEG          5005  /* IEEEDPNeg: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_ADD          5006  /* IEEEDPAdd: d1:d2=left, d3:d4=right -> d0:d1=double */
#define EMU_CALL_IEEEDP_SUB          5007  /* IEEEDPSub: d1:d2=left, d3:d4=right -> d0:d1=double */
#define EMU_CALL_IEEEDP_MUL          5008  /* IEEEDPMul: d1:d2=left, d3:d4=right -> d0:d1=double */
#define EMU_CALL_IEEEDP_DIV          5009  /* IEEEDPDiv: d1:d2=dividend, d3:d4=divisor -> d0:d1=double */
#define EMU_CALL_IEEEDP_FLOOR        5010  /* IEEEDPFloor: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_CEIL         5011  /* IEEEDPCeil: d1:d2=double -> d0:d1=double */

/*
 * IEEE Double Precision Transcendental Math emucalls (5020-5039)
 *
 * Phase 61: mathieeedoubtrans.library
 * Transcendental functions (sin, cos, exp, log, etc.)
 */
#define EMU_CALL_IEEEDP_ATAN         5020  /* IEEEDPAtan: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_SIN          5021  /* IEEEDPSin: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_COS          5022  /* IEEEDPCos: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_TAN          5023  /* IEEEDPTan: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_SINCOS       5024  /* IEEEDPSincos: d1:d2=double, a0=cosptr -> d0:d1=sin */
#define EMU_CALL_IEEEDP_SINH         5025  /* IEEEDPSinh: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_COSH         5026  /* IEEEDPCosh: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_TANH         5027  /* IEEEDPTanh: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_EXP          5028  /* IEEEDPExp: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_LOG          5029  /* IEEEDPLog: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_POW          5030  /* IEEEDPPow: d1:d2=base, d3:d4=exp -> d0:d1=double */
#define EMU_CALL_IEEEDP_SQRT         5031  /* IEEEDPSqrt: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_TIEEE        5032  /* IEEEDPTieee: d1:d2=double -> d0=single */
#define EMU_CALL_IEEEDP_FIEEE        5033  /* IEEEDPFieee: d1=single -> d0:d1=double */
#define EMU_CALL_IEEEDP_ASIN         5034  /* IEEEDPAsin: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_ACOS         5035  /* IEEEDPAcos: d1:d2=double -> d0:d1=double */
#define EMU_CALL_IEEEDP_LOG10        5036  /* IEEEDPLog10: d1:d2=double -> d0:d1=double */

/*
 * IEEE Single Precision Basic Math emucalls (5100-5111)
 *
 * Phase 77: mathieeesingbas.library
 * These emucalls bridge the m68k IEEE single math to host native float.
 * Single-precision values are 32-bit IEEE 754, passed in a single register.
 * One-operand: d1=float -> d0=float (or d0=LONG for Fix)
 * Two-operand: d1=left, d2=right -> d0=float (or d0=LONG for Cmp)
 */
#define EMU_CALL_IEEESP_FIX          5100  /* IEEESPFix: d1=float -> d0=LONG */
#define EMU_CALL_IEEESP_FLT          5101  /* IEEESPFlt: d1=LONG -> d0=float */
#define EMU_CALL_IEEESP_CMP          5102  /* IEEESPCmp: d1=left, d2=right -> d0=-1,0,1 */
#define EMU_CALL_IEEESP_TST          5103  /* IEEESPTst: d1=float -> d0=-1,0,1 */
#define EMU_CALL_IEEESP_ABS          5104  /* IEEESPAbs: d1=float -> d0=float */
#define EMU_CALL_IEEESP_NEG          5105  /* IEEESPNeg: d1=float -> d0=float */
#define EMU_CALL_IEEESP_ADD          5106  /* IEEESPAdd: d1=left, d2=right -> d0=float */
#define EMU_CALL_IEEESP_SUB          5107  /* IEEESPSub: d1=left, d2=right -> d0=float */
#define EMU_CALL_IEEESP_MUL          5108  /* IEEESPMul: d1=left, d2=right -> d0=float */
#define EMU_CALL_IEEESP_DIV          5109  /* IEEESPDiv: d1=dividend, d2=divisor -> d0=float */
#define EMU_CALL_IEEESP_FLOOR        5110  /* IEEESPFloor: d1=float -> d0=float */
#define EMU_CALL_IEEESP_CEIL         5111  /* IEEESPCeil: d1=float -> d0=float */

/*
 * mathieeesingtrans.library: one call for all of its functions
 * d1 = number of the function (LXA_SPT_*), d2 = float, d3 = exponent (Pow)
 * -> d0 = float, d1 = cosine (Sincos)
 */
#define EMU_CALL_IEEESP_TRANS        5112

#define LXA_SPT_ATAN    0
#define LXA_SPT_SIN     1
#define LXA_SPT_COS     2
#define LXA_SPT_TAN     3
#define LXA_SPT_SINCOS  4
#define LXA_SPT_SINH    5
#define LXA_SPT_COSH    6
#define LXA_SPT_TANH    7
#define LXA_SPT_EXP     8
#define LXA_SPT_LOG     9
#define LXA_SPT_POW     10
#define LXA_SPT_SQRT    11
#define LXA_SPT_ASIN    12
#define LXA_SPT_ACOS    13
#define LXA_SPT_LOG10   14

/*
 * Motorola FFP/mathtrans helpers (5120-5136)
 *
 * These bridge Motorola Fast Floating Point values to host-native math.
 * FFP values are passed as raw 32-bit words in data registers.
 */
#define EMU_CALL_FFP_ATAN            5120  /* SPAtan:   d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_SIN             5121  /* SPSin:    d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_COS             5122  /* SPCos:    d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_TAN             5123  /* SPTan:    d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_SINCOS          5124  /* SPSincos: d1=ffp, d2=ffp* -> d0=sin, *d2=cos */
#define EMU_CALL_FFP_SINH            5125  /* SPSinh:   d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_COSH            5126  /* SPCosh:   d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_TANH            5127  /* SPTanh:   d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_EXP             5128  /* SPExp:    d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_LOG             5129  /* SPLog:    d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_POW             5130  /* SPPow:    d1=base, d2=power -> d0=ffp */
#define EMU_CALL_FFP_SQRT            5131  /* SPSqrt:   d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_TIEEE           5132  /* SPTieee:  d1=ffp -> d0=ieee single */
#define EMU_CALL_FFP_FIEEE           5133  /* SPFieee:  d1=ieee single -> d0=ffp */
#define EMU_CALL_FFP_ASIN            5134  /* SPAsin:   d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_ACOS            5135  /* SPAcos:   d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_LOG10           5136  /* SPLog10:  d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_FLOOR           5137  /* SPFloor:  d1=ffp -> d0=ffp */
#define EMU_CALL_FFP_CEIL            5138  /* SPCeil:   d1=ffp -> d0=ffp */

/* Phase 203: stub telemetry.  d1=lib name, d2=function name, d3=detail
 * (all C strings in emulated memory).  Reported by LXA_UNIMPLEMENTED(). */
#define EMU_CALL_UNIMPLEMENTED       5200
/* Phase 235: d1=library name -> d0=1 if LXA_OVERRIDE loads it from disk */
#define EMU_CALL_LIB_OVERRIDDEN      5201
/* Phase 238: Workbench backdrop window of the harness (LXA_WB_WINDOW=1, as
 * the reference's LoadWB window).  d1=0 -> d0=1 if wanted; d1=window:
 * registers it (not an application window in tree dumps / window counts) */
#define EMU_CALL_WB_WINDOW           5202
/* Phase 244: d1=task - a system task that only waits (input.device,
 * ramlib); like a held task it does not keep the emulation running */
#define EMU_CALL_SYSTEM_TASK         5203
/* Phase 276: d1=0 -> d0=1 if the program starts in the volume CWD:, the
 * Linux directory lxa was started in, instead of its own directory; d1=1:
 * CWD: cannot be locked, lxa ends */
#define EMU_CALL_START_DIR           5204
/* Phase 276: for the user's eyes: d1=alert number; d1=name of a library
 * somebody has asked for (or a device that could not be opened), d2=its base,
 * 0: it could not be opened */
#define EMU_CALL_ALERT               5205
#define EMU_CALL_LIBRARY             5206
/* Phase 276: -> d0=bytes to leave free before the first process, so that its
 * addresses differ from those in another lxa */
#define EMU_CALL_ADDRESS_OFFSET      5207
/* Phase 261: d1=interrupt server that this task has added; after a crash lxa
 * looks whether anybody can still be woken */
#define EMU_CALL_INT_SERVER          5212
/* Phase 261: the host's clipboard, for unit 0 of clipboard.device (lxa_clip.h) */
#define EMU_CALL_CLIP_ENABLED        5208  /* -> d0=1 if there is one to share */
#define EMU_CALL_CLIP_PUT            5209  /* d1=clip, d2=size: the newest is an Amiga program's; d1=0: a post */
#define EMU_CALL_CLIP_CHECK          5210  /* -> d0=size of a new clip of the host, or 0 */
#define EMU_CALL_CLIP_TAKE           5211  /* d1=where to put it; 0: drop it */
/* d1=struct LxaIScreenModePrefs to fill -> d0=0: the ROM's own Workbench mode;
 * 1: this mode, unless the preferences have one; 2: this mode, whatever they say */
#define EMU_CALL_WORKBENCH_MODE      5213
#define EMU_CALL_WORKBENCH_OPENS     5214  /* with that mode, or another */
/* d1=name of the file a device was loaded from, d2=its segment list: lxa tells
 * the user when it is not lxa's own */
#define EMU_CALL_DEVICE_FILE         5215
/* d1=interrupt of a CIA timer or input handler, d2=1: this task has added it,
 * 0: it is gone; as for EMU_CALL_INT_SERVER.  2: an input handler that was added
 * while it was in the list: for the log only */
#define EMU_CALL_WAKER               5216
/* the mouse pointers: lxa_pointer.h */
#define EMU_CALL_INT_POINTER         5217

#endif
