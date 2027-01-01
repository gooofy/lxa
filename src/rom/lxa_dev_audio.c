/*
 * lxa audio.device implementation
 *
 * Hosted compatibility implementation for channel allocation, timed playback,
 * wait-cycle/finish/pervol requests, and audio interrupt delivery.
 */

#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <exec/errors.h>
#include <exec/interrupts.h>
#include <exec/lists.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <devices/audio.h>
#include <devices/timer.h>
#include <hardware/intbits.h>

#include "util.h"

#define VERSION    37
#define REVISION   10
#define EXDEVNAME  "audio"
#define EXDEVVER   " 37.10 (26.4.91)\r\n"

#define AUDIO_CHANNELS 4
#define AUDIO_MAX_MASK 0x0f
#define AUDIO_INT_VECTOR(ch) (INTB_AUD0 + (ch))

char __aligned _g_audio_ExDevName [] = EXDEVNAME ".device";
char __aligned _g_audio_ExDevID   [] = EXDEVNAME EXDEVVER;
char __aligned _g_audio_Copyright [] = "(C)opyright 2026 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_audio_VERSTRING [] = "\0$VER: " EXDEVNAME EXDEVVER;

extern struct ExecBase *SysBase;

struct AudioChannel
{
    struct List  ac_WriteList;
    WORD         ac_AllocKey;
    BYTE         ac_Precedence;
    UBYTE        ac_Channel;
    BOOL         ac_Stopped;
    BOOL         ac_Playing;
    UWORD        ac_Period;
    UWORD        ac_Volume;
    UWORD        ac_CyclesRemaining;
    ULONG        ac_CyclesEnded;    /* on the host, not handled here yet */
    struct IOAudio *ac_Handed;      /* the last write that the host has */
};

struct AudioPrivate
{
    struct List         ap_PendingAllocations;
    struct List         ap_MiscRequests;
    WORD                ap_KeyGen;
    struct AudioChannel ap_Channels[AUDIO_CHANNELS];
};

struct AudioBase
{
    struct Device  ab_Device;
    BPTR           ab_SegList;
    struct AudioPrivate ab_Private;
};

static struct AudioPrivate *audio_private(struct AudioBase *audio)
{
    return &audio->ab_Private;
}

static struct List *audio_pending_allocations(struct AudioBase *audio)
{
    return &audio_private(audio)->ap_PendingAllocations;
}

static struct List *audio_misc_requests(struct AudioBase *audio)
{
    return &audio_private(audio)->ap_MiscRequests;
}

static struct AudioChannel *audio_channel_state(struct AudioBase *audio, UBYTE channel)
{
    return &audio_private(audio)->ap_Channels[channel];
}

static WORD audio_next_key(struct AudioBase *audio)
{
    do
    {
        audio_private(audio)->ap_KeyGen++;
    }
    while (audio_private(audio)->ap_KeyGen == 0);

    return audio_private(audio)->ap_KeyGen;
}

static struct IOAudio *audio_list_head(struct List *list)
{
    return (struct IOAudio *)GETHEAD(list);
}

static BOOL audio_request_is_on_list(struct List *list, struct IOAudio *io)
{
    struct Node *node;

    for (node = GETHEAD(list); node; node = GETSUCC(node))
    {
        if (node == (struct Node *)io)
        {
            return TRUE;
        }
    }

    return FALSE;
}

static void audio_reply_request(struct IOAudio *io, BYTE error)
{
    io->ioa_Request.io_Error = error;
    ReplyMsg(&io->ioa_Request.io_Message);
}

static void audio_call_interrupt(APTR handler, APTR data)
{
    if (!handler)
    {
        return;
    }

    __asm volatile (
        "move.l  a5,-(sp)\n\t"
        "move.l  %0,a5\n\t"
        "move.l  %1,a1\n\t"
        "jsr     (a5)\n\t"
        "move.l  (sp)+,a5"
        :
        : "r" (handler), "r" (data)
        : "a0", "a1", "d0", "d1", "memory"
    );
}

static void audio_dispatch_irq(UBYTE channel)
{
    UBYTE vector_num = AUDIO_INT_VECTOR(channel);
    struct IntVector *iv;
    struct Interrupt *handler;
    struct Interrupt *server;
    APTR code;

    if (vector_num >= 16)
    {
        return;
    }

    iv = &SysBase->IntVects[vector_num];
    code = iv->iv_Code;
    handler = (struct Interrupt *)iv->iv_Node;

    if (handler && code && (ULONG)code != ~0UL)
    {
        /* a handler vector: iv_Data holds the handler's is_Data, not a
         * server list */
        audio_call_interrupt(code, handler->is_Data);
        return;
    }

    for (server = (struct Interrupt *)GETHEAD((struct List *)iv->iv_Data);
         server;
         server = (struct Interrupt *)GETSUCC(server))
    {
        audio_call_interrupt(server->is_Code, server->is_Data);
    }
}

/* a write without ADIOF_PERVOL plays with what the channel has */
static BOOL audio_brings_pervol(struct AudioChannel *channel, struct IOAudio *io)
{
    return (io->ioa_Request.io_Flags & ADIOF_PERVOL) || channel->ac_Period == 0;
}

/* Gives the host the writes it does not have.  It plays them without a gap
 * and keeps their time (audio_tick_channel()); this device, which looks only
 * once a frame, could not. */
static void audio_host_hand_over(struct AudioChannel *channel)
{
    struct IOAudio *io = (struct IOAudio *)GETHEAD(&channel->ac_WriteList);
    UWORD period = channel->ac_Period;
    UWORD volume = channel->ac_Volume;
    BOOL handed = channel->ac_Handed != NULL;

    for (; io; io = (struct IOAudio *)GETSUCC(io))
    {
        /* the channel's values are those of the head once it plays */
        if (audio_brings_pervol(channel, io) &&
            !(channel->ac_Playing && io == (struct IOAudio *)GETHEAD(&channel->ac_WriteList)))
        {
            period = io->ioa_Period;
            volume = io->ioa_Volume;
        }
        if (handed)
        {
            handed = io != channel->ac_Handed;
            continue;
        }
        if (!emucall5(EMU_CALL_AUDIO_PLAY,
                      ((ULONG)io->ioa_Cycles << 8) | (ULONG)channel->ac_Channel,
                      (ULONG)io->ioa_Data,
                      io->ioa_Length,
                      period,
                      volume))
        {
            return;     /* full: at the next look */
        }
        channel->ac_Handed = io;
    }
}

/* The channel falls silent and what was to follow is dropped. */
static void audio_host_stop(struct AudioChannel *channel)
{
    channel->ac_Handed = NULL;
    channel->ac_CyclesEnded = 0;
    emucall2(EMU_CALL_AUDIO_STOP, channel->ac_Channel, FALSE);
}

/* Takes back all writes but the head.  FALSE: the head has just ended and the
 * next one may play already, so audio_tick_channel() is due. */
static BOOL audio_host_take_back(struct AudioChannel *channel)
{
    if (!emucall2(EMU_CALL_AUDIO_STOP, channel->ac_Channel, TRUE))
    {
        return FALSE;
    }
    channel->ac_Handed = (struct IOAudio *)GETHEAD(&channel->ac_WriteList);
    return TRUE;
}

static UBYTE audio_lowest_channel(UBYTE mask)
{
    UBYTE ch;

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        if (mask & (1U << ch))
        {
            return ch;
        }
    }

    return AUDIO_CHANNELS;
}

static BOOL audio_key_matches(struct AudioChannel *channel, WORD key)
{
    return channel->ac_AllocKey != 0 && channel->ac_AllocKey == key;
}

static void audio_set_request_mask(struct IOAudio *io, UBYTE mask)
{
    io->ioa_Request.io_Unit = (struct Unit *)(ULONG)mask;
}

static void audio_clear_request_mask(struct IOAudio *io)
{
    io->ioa_Request.io_Unit = NULL;
}

static void audio_start_channel_if_possible(struct AudioBase *audio,
                                            struct AudioChannel *channel);

static void audio_abort_misc_for_mask(struct AudioBase *audio, UBYTE mask, BYTE error)
{
    struct IOAudio *io;
    struct IOAudio *next;

    for (io = (struct IOAudio *)GETHEAD(audio_misc_requests(audio));
         io;
         io = next)
    {
        next = (struct IOAudio *)GETSUCC(io);
        if (((UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK) & mask)
        {
            Remove((struct Node *)io);
            audio_reply_request(io, error);
        }
    }
}

static void audio_complete_current_write(struct AudioBase *audio,
                                         struct AudioChannel *channel,
                                         BYTE error)
{
    struct IOAudio *io = audio_list_head(&channel->ac_WriteList);

    if (!io)
    {
        channel->ac_Playing = FALSE;
        return;
    }

    if (channel->ac_Handed == io)
    {
        channel->ac_Handed = NULL;
    }
    Remove((struct Node *)io);
    channel->ac_Playing = FALSE;
    audio_reply_request(io, error);

    if (GETHEAD(&channel->ac_WriteList))
    {
        audio_start_channel_if_possible(audio, channel);
    }
}

static void audio_abort_channel(struct AudioBase *audio,
                                struct AudioChannel *channel,
                                BYTE error)
{
    struct IOAudio *io;
    struct IOAudio *next;
    UBYTE mask = (1U << channel->ac_Channel);

    audio_host_stop(channel);

    for (io = (struct IOAudio *)GETHEAD(&channel->ac_WriteList);
         io;
         io = next)
    {
        next = (struct IOAudio *)GETSUCC(io);
        Remove((struct Node *)io);
        audio_reply_request(io, error);
    }

    audio_abort_misc_for_mask(audio, mask, error);
    channel->ac_Playing = FALSE;
    channel->ac_Stopped = FALSE;
    channel->ac_CyclesRemaining = 0;
}

static void audio_release_mask(struct AudioBase *audio, UBYTE mask)
{
    UBYTE ch;

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        if (mask & (1U << ch))
        {
    audio_abort_channel(audio, audio_channel_state(audio, ch), IOERR_ABORTED);
    audio_channel_state(audio, ch)->ac_AllocKey = 0;
    audio_channel_state(audio, ch)->ac_Precedence = ADALLOC_MINPREC;
        }
    }
}

static void audio_try_pending_allocations(struct AudioBase *audio);

static void audio_free_mask(struct AudioBase *audio, UBYTE mask)
{
    audio_release_mask(audio, mask);
    audio_try_pending_allocations(audio);
}

static void audio_steal_mask(struct AudioBase *audio, UBYTE mask)
{
    audio_release_mask(audio, mask);
}

static void audio_start_channel_if_possible(struct AudioBase *audio,
                                            struct AudioChannel *channel)
{
    struct IOAudio *io;

    if (channel->ac_Stopped || channel->ac_Playing)
    {
        return;
    }

    io = audio_list_head(&channel->ac_WriteList);
    if (!io)
    {
        return;
    }

    if (!channel->ac_Handed)
    {
        audio_host_hand_over(channel);
    }

    if (audio_brings_pervol(channel, io))
    {
        channel->ac_Period = io->ioa_Period;
        channel->ac_Volume = io->ioa_Volume;
    }

    channel->ac_CyclesRemaining = io->ioa_Cycles;
    channel->ac_Playing = TRUE;

    if ((io->ioa_Request.io_Flags & ADIOF_WRITEMESSAGE) &&
        io->ioa_WriteMsg.mn_ReplyPort)
    {
        ReplyMsg(&io->ioa_WriteMsg);
    }
}

static void audio_tick_channel(struct AudioBase *audio,
                               struct AudioChannel *channel);

static void audio_finish_immediately(struct AudioBase *audio,
                                     struct AudioChannel *channel)
{
    audio_tick_channel(audio, channel);
    if (!audio_list_head(&channel->ac_WriteList))
    {
        return;
    }

    audio_host_stop(channel);
    audio_complete_current_write(audio, channel, 0);
}

static UBYTE audio_validate_mask(struct AudioBase *audio, UBYTE requested_mask, WORD key)
{
    UBYTE matched = 0;
    UBYTE ch;

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        if ((requested_mask & (1U << ch)) && audio_key_matches(audio_channel_state(audio, ch), key))
        {
            matched |= (1U << ch);
        }
    }

    return matched;
}

static BOOL audio_choose_allocation(struct AudioBase *audio,
                                    struct IOAudio *io,
                                    UBYTE *selected_mask,
                                    UBYTE *stolen_mask)
{
    BYTE precedence = io->ioa_Request.io_Message.mn_Node.ln_Pri;
    UBYTE best_mask = 0;
    UBYTE best_stolen = 0;
    ULONG best_cost = 0xffffffffUL;
    UBYTE index;

    *selected_mask = 0;
    *stolen_mask = 0;

    for (index = 0; index < io->ioa_Length && index < 16; index++)
    {
        UBYTE mask = io->ioa_Data[index] & AUDIO_MAX_MASK;
        UBYTE ch;
        BOOL ok = TRUE;
        UBYTE steal = 0;
        ULONG cost = 0;

        if (mask == 0)
        {
            *selected_mask = 0;
            *stolen_mask = 0;
            return TRUE;
        }

        for (ch = 0; ch < AUDIO_CHANNELS; ch++)
        {
            struct AudioChannel *channel = audio_channel_state(audio, ch);

            if (!(mask & (1U << ch)))
            {
                continue;
            }

            if (channel->ac_AllocKey == 0)
            {
                continue;
            }

            if (channel->ac_Precedence >= precedence)
            {
                ok = FALSE;
                break;
            }

            steal |= (1U << ch);
            cost += (ULONG)((LONG)channel->ac_Precedence - ADALLOC_MINPREC);
        }

        if (!ok)
        {
            continue;
        }

        if (steal == 0)
        {
            *selected_mask = mask;
            *stolen_mask = 0;
            return TRUE;
        }

        if (cost < best_cost)
        {
            best_cost = cost;
            best_mask = mask;
            best_stolen = steal;
        }
    }

    if (best_mask != 0)
    {
        *selected_mask = best_mask;
        *stolen_mask = best_stolen;
        return TRUE;
    }

    return FALSE;
}

static void audio_commit_allocation(struct AudioBase *audio,
                                    struct IOAudio *io,
                                    UBYTE mask)
{
    WORD key = io->ioa_AllocKey;
    BYTE precedence = io->ioa_Request.io_Message.mn_Node.ln_Pri;
    UBYTE ch;

    if (key == 0)
    {
        key = audio_next_key(audio);
        io->ioa_AllocKey = key;
    }

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        if (mask & (1U << ch))
        {
            struct AudioChannel *channel = audio_channel_state(audio, ch);

            channel->ac_AllocKey = key;
            channel->ac_Precedence = precedence;
            channel->ac_Stopped = FALSE;
        }
    }

    audio_set_request_mask(io, mask);
    io->ioa_Request.io_Error = 0;
}

static BOOL audio_allocate_now(struct AudioBase *audio,
                               struct IOAudio *io,
                               BOOL allow_queue)
{
    UBYTE selected_mask;
    UBYTE stolen_mask;

    io->ioa_Request.io_Error = 0;
    audio_clear_request_mask(io);

    if (!audio_choose_allocation(audio, io, &selected_mask, &stolen_mask))
    {
        if ((io->ioa_Request.io_Flags & ADIOF_NOWAIT) || !allow_queue)
        {
            io->ioa_Request.io_Error = ADIOERR_ALLOCFAILED;
            return TRUE;
        }

        AddTail(audio_pending_allocations(audio), (struct Node *)io);
        io->ioa_Request.io_Flags &= ~IOF_QUICK;
        return FALSE;
    }

    if (stolen_mask != 0)
    {
        audio_steal_mask(audio, stolen_mask);
    }

    audio_commit_allocation(audio, io, selected_mask);
    return TRUE;
}

static void audio_try_pending_allocations(struct AudioBase *audio)
{
    struct IOAudio *io;
    struct IOAudio *next;

    for (io = (struct IOAudio *)GETHEAD(audio_pending_allocations(audio));
         io;
         io = next)
    {
        next = (struct IOAudio *)GETSUCC(io);
        Remove((struct Node *)io);
        if (!audio_allocate_now(audio, io, FALSE))
        {
            AddTail(audio_pending_allocations(audio), (struct Node *)io);
            continue;
        }

        if (!(io->ioa_Request.io_Flags & IOF_QUICK))
        {
            ReplyMsg(&io->ioa_Request.io_Message);
        }
    }
}

static BOOL audio_handle_waitcycle(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE channel_num = audio_lowest_channel(requested);
    struct AudioChannel *channel;

    audio_clear_request_mask(io);
    io->ioa_Request.io_Error = 0;

    if (channel_num >= AUDIO_CHANNELS)
    {
        io->ioa_Request.io_Error = ADIOERR_NOALLOCATION;
        return TRUE;
    }

    channel = audio_channel_state(audio, channel_num);
    if (!audio_key_matches(channel, io->ioa_AllocKey))
    {
        io->ioa_Request.io_Error = ADIOERR_NOALLOCATION;
        return TRUE;
    }

    audio_set_request_mask(io, (1U << channel_num));
    if (!channel->ac_Playing || !audio_list_head(&channel->ac_WriteList) || channel->ac_Stopped)
    {
        return TRUE;
    }

    AddTail(audio_misc_requests(audio), (struct Node *)io);
    io->ioa_Request.io_Flags &= ~IOF_QUICK;
    return FALSE;
}

static BOOL audio_handle_pervol(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE matched = audio_validate_mask(audio, requested, io->ioa_AllocKey);
    UBYTE ch;

    audio_set_request_mask(io, matched);
    io->ioa_Request.io_Error = (matched != 0) ? 0 : ADIOERR_NOALLOCATION;

    if (!matched)
    {
        return TRUE;
    }

    if (io->ioa_Request.io_Flags & ADIOF_SYNCCYCLE)
    {
        for (ch = 0; ch < AUDIO_CHANNELS; ch++)
        {
            if ((matched & (1U << ch)) && audio_channel_state(audio, ch)->ac_Playing && !audio_channel_state(audio, ch)->ac_Stopped)
            {
                AddTail(audio_misc_requests(audio), (struct Node *)io);
                io->ioa_Request.io_Flags &= ~IOF_QUICK;
                return FALSE;
            }
        }
    }

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        if (matched & (1U << ch))
        {
            audio_channel_state(audio, ch)->ac_Period = io->ioa_Period;
            audio_channel_state(audio, ch)->ac_Volume = io->ioa_Volume;
        }
    }

    return TRUE;
}

static BOOL audio_handle_finish(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE matched = audio_validate_mask(audio, requested, io->ioa_AllocKey);
    UBYTE ch;

    audio_set_request_mask(io, matched);
    io->ioa_Request.io_Error = (matched != 0) ? 0 : ADIOERR_NOALLOCATION;

    if (!matched)
    {
        return TRUE;
    }

    if (io->ioa_Request.io_Flags & ADIOF_SYNCCYCLE)
    {
        for (ch = 0; ch < AUDIO_CHANNELS; ch++)
        {
            if ((matched & (1U << ch)) && audio_channel_state(audio, ch)->ac_Playing && !audio_channel_state(audio, ch)->ac_Stopped)
            {
                AddTail(audio_misc_requests(audio), (struct Node *)io);
                io->ioa_Request.io_Flags &= ~IOF_QUICK;
                return FALSE;
            }
        }
    }

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        if (matched & (1U << ch))
        {
            audio_finish_immediately(audio, audio_channel_state(audio, ch));
        }
    }

    return TRUE;
}

static BOOL audio_handle_write(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE channel_num = audio_lowest_channel(requested);
    struct AudioChannel *channel;

    audio_clear_request_mask(io);
    io->ioa_Request.io_Error = 0;

    if (channel_num >= AUDIO_CHANNELS || !io->ioa_Data || io->ioa_Length < 2 || (io->ioa_Length & 1))
    {
        io->ioa_Request.io_Error = (channel_num >= AUDIO_CHANNELS) ? ADIOERR_NOALLOCATION : IOERR_BADLENGTH;
        return TRUE;
    }

    channel = audio_channel_state(audio, channel_num);
    if (!audio_key_matches(channel, io->ioa_AllocKey))
    {
        io->ioa_Request.io_Error = ADIOERR_NOALLOCATION;
        return TRUE;
    }

    /* the head may have ended since the last VBlank */
    audio_tick_channel(audio, channel);

    audio_set_request_mask(io, (1U << channel_num));
    AddTail(&channel->ac_WriteList, (struct Node *)io);
    io->ioa_Request.io_Flags &= ~IOF_QUICK;
    if (channel->ac_Playing)
    {
        audio_host_hand_over(channel);
    }
    else
    {
        audio_start_channel_if_possible(audio, channel);
    }
    return FALSE;
}

static BOOL audio_handle_read(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE channel_num = audio_lowest_channel(requested);
    struct AudioChannel *channel;

    audio_clear_request_mask(io);
    io->ioa_Request.io_Error = 0;
    io->ioa_Data = NULL;

    if (channel_num >= AUDIO_CHANNELS)
    {
        io->ioa_Request.io_Error = ADIOERR_NOALLOCATION;
        return TRUE;
    }

    channel = audio_channel_state(audio, channel_num);
    if (!audio_key_matches(channel, io->ioa_AllocKey))
    {
        io->ioa_Request.io_Error = ADIOERR_NOALLOCATION;
        return TRUE;
    }

    audio_set_request_mask(io, (1U << channel_num));
    if (!channel->ac_Stopped)
    {
        io->ioa_Data = (UBYTE *)audio_list_head(&channel->ac_WriteList);
    }

    return TRUE;
}

static BOOL audio_handle_null_cmd(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE matched = audio_validate_mask(audio, requested, io->ioa_AllocKey);

    audio_set_request_mask(io, matched);
    io->ioa_Request.io_Error = (matched != 0) ? 0 : ADIOERR_NOALLOCATION;
    return TRUE;
}

static BOOL audio_handle_flush(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE matched = audio_validate_mask(audio, requested, io->ioa_AllocKey);
    UBYTE ch;

    audio_set_request_mask(io, matched);
    io->ioa_Request.io_Error = (matched != 0) ? 0 : ADIOERR_NOALLOCATION;

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        if (matched & (1U << ch))
        {
            audio_abort_channel(audio, audio_channel_state(audio, ch), IOERR_ABORTED);
        }
    }

    return TRUE;
}

static BOOL audio_handle_reset(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE matched = audio_validate_mask(audio, requested, io->ioa_AllocKey);
    UBYTE ch;

    audio_set_request_mask(io, matched);
    io->ioa_Request.io_Error = (matched != 0) ? 0 : ADIOERR_NOALLOCATION;

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        if (matched & (1U << ch))
        {
            audio_abort_channel(audio, audio_channel_state(audio, ch), IOERR_ABORTED);
        }
    }

    return TRUE;
}

static BOOL audio_handle_setprec(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE matched = audio_validate_mask(audio, requested, io->ioa_AllocKey);
    UBYTE ch;

    audio_set_request_mask(io, matched);
    io->ioa_Request.io_Error = (matched != 0) ? 0 : ADIOERR_NOALLOCATION;

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        if (matched & (1U << ch))
        {
            audio_channel_state(audio, ch)->ac_Precedence = io->ioa_Request.io_Message.mn_Node.ln_Pri;
        }
    }

    audio_try_pending_allocations(audio);
    return TRUE;
}

static BOOL audio_handle_free(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE requested = (UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK;
    UBYTE matched = audio_validate_mask(audio, requested, io->ioa_AllocKey);

    audio_set_request_mask(io, matched);
    io->ioa_Request.io_Error = (matched != 0) ? 0 : ADIOERR_NOALLOCATION;

    if (matched)
    {
        audio_free_mask(audio, matched);
    }

    return TRUE;
}

static BOOL audio_process_command(struct AudioBase *audio, struct IOAudio *io)
{
    switch (io->ioa_Request.io_Command)
    {
        case CMD_CLEAR:
        case CMD_UPDATE:
            return audio_handle_null_cmd(audio, io);

        case CMD_FLUSH:
            return audio_handle_flush(audio, io);

        case CMD_RESET:
            return audio_handle_reset(audio, io);

        case CMD_READ:
            return audio_handle_read(audio, io);

        case CMD_WRITE:
            return audio_handle_write(audio, io);

        case ADCMD_ALLOCATE:
            return audio_allocate_now(audio, io, TRUE);

        case ADCMD_FREE:
            return audio_handle_free(audio, io);

        case ADCMD_SETPREC:
            return audio_handle_setprec(audio, io);

        case ADCMD_PERVOL:
            return audio_handle_pervol(audio, io);

        case ADCMD_FINISH:
            return audio_handle_finish(audio, io);

        case ADCMD_WAITCYCLE:
            return audio_handle_waitcycle(audio, io);

        case CMD_STOP:
        case CMD_START:
            return audio_handle_null_cmd(audio, io);

        default:
            io->ioa_Request.io_Error = IOERR_NOCMD;
            return TRUE;
    }
}

static void audio_process_misc_for_channel(struct AudioBase *audio,
                                           struct AudioChannel *channel,
                                           BOOL *finish_now)
{
    struct IOAudio *io;
    struct IOAudio *next;
    UBYTE mask = (1U << channel->ac_Channel);

    for (io = (struct IOAudio *)GETHEAD(audio_misc_requests(audio));
         io;
         io = next)
    {
        next = (struct IOAudio *)GETSUCC(io);

        if (!(((UBYTE)(ULONG)io->ioa_Request.io_Unit & AUDIO_MAX_MASK) & mask))
        {
            continue;
        }

        switch (io->ioa_Request.io_Command)
        {
            case ADCMD_WAITCYCLE:
                Remove((struct Node *)io);
                audio_reply_request(io, 0);
                break;

            case ADCMD_PERVOL:
                channel->ac_Period = io->ioa_Period;
                channel->ac_Volume = io->ioa_Volume;
                Remove((struct Node *)io);
                audio_reply_request(io, 0);
                break;

            case ADCMD_FINISH:
                Remove((struct Node *)io);
                audio_reply_request(io, 0);
                *finish_now = TRUE;
                break;

            default:
                break;
        }
    }
}

/* What the host has played since the last look. */
static void audio_tick_channel(struct AudioBase *audio,
                               struct AudioChannel *channel)
{
    ULONG progress;

    if (!channel->ac_Playing || channel->ac_Stopped)
    {
        return;
    }

    progress = emucall1(EMU_CALL_AUDIO_PROGRESS, channel->ac_Channel);
    channel->ac_CyclesEnded += progress >> 1;

    while (channel->ac_Playing && channel->ac_CyclesEnded)
    {
        BOOL finish_now = FALSE;

        channel->ac_CyclesEnded--;
        audio_dispatch_irq(channel->ac_Channel);
        audio_process_misc_for_channel(audio, channel, &finish_now);

        if (finish_now)
        {
            audio_host_stop(channel);
            audio_complete_current_write(audio, channel, 0);
            return;
        }

        if (channel->ac_CyclesRemaining == 1)
        {
            audio_complete_current_write(audio, channel, 0);
        }
        else if (channel->ac_CyclesRemaining > 1)
        {
            channel->ac_CyclesRemaining--;
        }
    }

    if (!channel->ac_Playing)
    {
        return;
    }
    if (!(progress & 1))
    {
        /* ask again: a write may just have been started */
        progress = emucall1(EMU_CALL_AUDIO_PROGRESS, channel->ac_Channel);
        channel->ac_CyclesEnded += progress >> 1;
    }
    if (progress == 0 && channel->ac_CyclesRemaining)
    {
        /* the program has taken the channel over by its registers */
        audio_host_stop(channel);
        audio_complete_current_write(audio, channel, 0);
        return;
    }
    audio_host_hand_over(channel);
}

VOID _audio_VBlankHook(void)
{
    struct Node *node;
    struct AudioBase *audio = NULL;
    int ch;

    for (node = GETHEAD(&SysBase->DeviceList); node; node = GETSUCC(node))
    {
        if (node->ln_Name && strcmp((const char *)node->ln_Name, _g_audio_ExDevName) == 0)
        {
            audio = (struct AudioBase *)node;
            break;
        }
    }

    if (!audio)
    {
        return;
    }

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        audio_tick_channel(audio, audio_channel_state(audio, ch));
    }
}

static struct Library * __g_lxa_audio_InitDev(register struct Library *dev __asm("d0"),
                                              register BPTR seglist __asm("a0"),
                                              register struct ExecBase *sysb __asm("a6"))
{
    struct AudioBase *audio = (struct AudioBase *)dev;
    UBYTE ch;

    audio->ab_SegList = seglist;
    audio_private(audio)->ap_KeyGen = 0x5a00;
    NEWLIST(audio_pending_allocations(audio));
    NEWLIST(audio_misc_requests(audio));

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        struct AudioChannel *channel = audio_channel_state(audio, ch);

        NEWLIST(&channel->ac_WriteList);
        channel->ac_AllocKey = 0;
        channel->ac_Precedence = ADALLOC_MINPREC;
        channel->ac_Channel = ch;
        channel->ac_Stopped = FALSE;
        channel->ac_Playing = FALSE;
        channel->ac_Period = 0;
        channel->ac_Volume = 0;
        channel->ac_CyclesRemaining = 0;
        channel->ac_CyclesEnded = 0;
        channel->ac_Handed = NULL;
    }

    return dev;
}

static __attribute__((used)) void __g_lxa_audio_Open(register struct Library *dev __asm("a6"),
                               register struct IORequest *ioreq __asm("a1"),
                               register ULONG unit __asm("d0"),
                               register ULONG flags __asm("d1"))
{
    struct AudioBase *audio = (struct AudioBase *)dev;
    struct IOAudio *io = (struct IOAudio *)ioreq;

    (void)audio;
    (void)unit;
    (void)flags;

    dev->lib_OpenCnt++;

    io->ioa_Request.io_Device = (struct Device *)dev;
    io->ioa_Request.io_Error = 0;
    io->ioa_Request.io_Unit = NULL;

    if (io->ioa_Length != 0)
    {
        io->ioa_Request.io_Flags |= ADIOF_NOWAIT;
        Disable();
        if (!audio_allocate_now((struct AudioBase *)dev, io, FALSE) || io->ioa_Request.io_Error != 0)
        {
            dev->lib_OpenCnt--;
            io->ioa_Request.io_Device = NULL;
            io->ioa_Request.io_Unit = NULL;
            if (io->ioa_Request.io_Error == 0)
            {
                io->ioa_Request.io_Error = ADIOERR_ALLOCFAILED;
            }
        }
        Enable();
        io->ioa_Request.io_Flags &= ~ADIOF_NOWAIT;
    }
}

OPEN_LEAVES_DEVICE(__g_lxa_audio_Open);

static BPTR __g_lxa_audio_Close(register struct Library *dev __asm("a6"),
                                register struct IORequest *ioreq __asm("a1"))
{
    struct AudioBase *audio = (struct AudioBase *)dev;
    struct IOAudio *io = (struct IOAudio *)ioreq;
    UBYTE mask = audio_validate_mask(audio, AUDIO_MAX_MASK, io->ioa_AllocKey);

    if (mask)
    {
        Disable();
        audio_free_mask(audio, mask);
        Enable();
    }

    dev->lib_OpenCnt--;
    /* AmigaOS 3.1 audio.device sets io_Device to -1, io_Unit to 0 */
    io->ioa_Request.io_Unit = NULL;
    io->ioa_Request.io_Device = (struct Device *)-1;
    return 0;
}

static BPTR __g_lxa_audio_Expunge(register struct Library *dev __asm("a6"))
{
    (void)dev;
    return 0;
}

static BPTR __g_lxa_audio_BeginIO(register struct Library *dev __asm("a6"),
                                  register struct IORequest *ioreq __asm("a1"))
{
    struct AudioBase *audio = (struct AudioBase *)dev;
    struct IOAudio *io = (struct IOAudio *)ioreq;

    io->ioa_Request.io_Message.mn_Node.ln_Type = NT_MESSAGE;
    io->ioa_Request.io_Error = 0;

    /* the VBlank interrupt works on the same lists */
    Disable();
    if (audio_process_command(audio, io))
    {
        if (!(io->ioa_Request.io_Flags & IOF_QUICK))
        {
            ReplyMsg(&io->ioa_Request.io_Message);
        }
    }
    Enable();

    return 0;
}

static ULONG audio_abort_request(struct AudioBase *audio, struct IOAudio *io)
{
    UBYTE ch;

    if (audio_request_is_on_list(audio_pending_allocations(audio), io))
    {
        Remove((struct Node *)io);
        audio_reply_request(io, IOERR_ABORTED);
        return 0;
    }

    if (audio_request_is_on_list(audio_misc_requests(audio), io))
    {
        Remove((struct Node *)io);
        audio_reply_request(io, IOERR_ABORTED);
        return 0;
    }

    for (ch = 0; ch < AUDIO_CHANNELS; ch++)
    {
        struct AudioChannel *channel = audio_channel_state(audio, ch);

        /* what has ended meanwhile cannot be aborted any more */
        audio_tick_channel(audio, channel);
        while (audio_request_is_on_list(&channel->ac_WriteList, io))
        {
            BOOL is_head = io == audio_list_head(&channel->ac_WriteList);

            if (is_head)
            {
                audio_host_stop(channel);
                channel->ac_Playing = FALSE;
            }
            else if (!audio_host_take_back(channel))
            {
                audio_tick_channel(audio, channel);
                continue;
            }

            Remove((struct Node *)io);
            audio_reply_request(io, IOERR_ABORTED);
            if (is_head)
            {
                audio_start_channel_if_possible(audio, channel);
            }
            else
            {
                audio_host_hand_over(channel);
            }
            return 0;
        }
    }

    return (ULONG)-1;
}

static ULONG __g_lxa_audio_AbortIO(register struct Library *dev __asm("a6"),
                                   register struct IORequest *ioreq __asm("a1"))
{
    ULONG result;

    Disable();
    result = audio_abort_request((struct AudioBase *)dev, (struct IOAudio *)ioreq);
    Enable();

    return result;
}

struct MyDataInit
{
    UWORD ln_Type_Init     ; UWORD ln_Type_Offset     ; UWORD ln_Type_Content     ;
    UBYTE ln_Name_Init     ; UBYTE ln_Name_Offset     ; ULONG ln_Name_Content     ;
    UWORD lib_Flags_Init   ; UWORD lib_Flags_Offset   ; UWORD lib_Flags_Content   ;
    UWORD lib_Version_Init ; UWORD lib_Version_Offset ; UWORD lib_Version_Content ;
    UWORD lib_Revision_Init; UWORD lib_Revision_Offset; UWORD lib_Revision_Content;
    UBYTE lib_IdString_Init; UBYTE lib_IdString_Offset; ULONG lib_IdString_Content;
    ULONG ENDMARK;
};

extern APTR              __g_lxa_audio_FuncTab [];
extern struct MyDataInit __g_lxa_audio_DataTab;
extern struct InitTable  __g_lxa_audio_InitTab;
extern APTR              __g_lxa_audio_EndResident;

static struct Resident __aligned ROMTag =
{
    RTC_MATCHWORD,
    &ROMTag,
    &__g_lxa_audio_EndResident,
    RTF_AUTOINIT,
    VERSION,
    NT_DEVICE,
    0,
    &_g_audio_ExDevName[0],
    &_g_audio_ExDevID[0],
    &__g_lxa_audio_InitTab
};

APTR __g_lxa_audio_EndResident;
struct Resident *__lxa_audio_ROMTag = &ROMTag;

struct InitTable __g_lxa_audio_InitTab =
{
    (ULONG)sizeof(struct AudioBase),
    (APTR *)&__g_lxa_audio_FuncTab[0],
    (APTR)&__g_lxa_audio_DataTab,
    (APTR)__g_lxa_audio_InitDev
};

APTR __g_lxa_audio_FuncTab [] =
{
    __g_lxa_audio_OpenVec,
    __g_lxa_audio_Close,
    __g_lxa_audio_Expunge,
    0,
    __g_lxa_audio_BeginIO,
    __g_lxa_audio_AbortIO,
    (APTR)((LONG)-1)
};

struct MyDataInit __g_lxa_audio_DataTab =
{
    INITBYTE(OFFSET(Node, ln_Type), NT_DEVICE),
    0x80, (UBYTE)(ULONG)OFFSET(Node, ln_Name), (ULONG)&_g_audio_ExDevName[0],
    INITBYTE(OFFSET(Library, lib_Flags), LIBF_SUMUSED|LIBF_CHANGED),
    INITWORD(OFFSET(Library, lib_Version), VERSION),
    INITWORD(OFFSET(Library, lib_Revision), REVISION),
    0x80, (UBYTE)(ULONG)OFFSET(Library, lib_IdString), (ULONG)&_g_audio_ExDevID[0],
    (ULONG)0
};
