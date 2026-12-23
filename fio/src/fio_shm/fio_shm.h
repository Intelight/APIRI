/*
 * fio_shm.h - shared-memory transport between the FIO API library (client)
 *             and the FIO manager daemon (fioman).
 *
 * Replaces the /dev/fio ioctl interface of the APIRI reference implementation.
 * Both sides include this header and the same fioapi.h (for FIO_* types), and
 * must be built with the same FIO_SHM_NSLOTS / FIO_SHM_DATA values.
 *
 * ----------------------------------------------------------------------------
 * MODEL
 *
 *   One POSIX shm object (FIO_SHM_NAME, i.e. /dev/shm/fioapi) holds a header
 *   and FIO_SHM_NSLOTS call slots.  A call occupies one slot from submission
 *   to completion.  Slots are NOT tied to sessions: a session is the daemon's
 *   own state, identified by the opaque FIO_APP_HANDLE it returned for
 *   FIO_OP_REGISTER (see FIO_HANDLE_*), so several threads may share one
 *   handle, exactly as they could share an ioctl fd.
 *
 *   Everything that was a user pointer in the ioctl structs is copied through
 *   slot->data[]; there are no pointers in shared memory.
 *
 * SLOT LIFECYCLE   (state is the low 8 bits of slot->st, ticket the rest)
 *
 *     FREE --client CAS--> CLAIMED --client CAS--> REQ --daemon CAS--> BUSY
 *       ^                                                         |
 *       |   client reads result, CAS DONE->FREE                   | daemon CAS
 *       +------------------------------ DONE <-------------------+ BUSY->DONE
 *       ^                                                         |
 *       +------ daemon CAS ABANDONED->FREE <-- client CAS REQ/BUSY->ABANDONED
 *                (client gave up: timeout, daemon death)
 *
 *   * The ticket is unique per call.  Every CAS names it, so a client that
 *     woke late (or a daemon that restarted) cannot touch a slot that has
 *     since been recycled.
 *   * BUSY may last a long time: the daemon can park a request (e.g.
 *     FIO_OP_FRAME_READ with a timeout) and keep serving others, completing
 *     it later.
 *   * The daemon must treat slot contents as UNTRUSTED (any client can write
 *     any slot): range-check op, in_len, out_len, handle, dev, args.
 *
 * WAKE-UPS
 *   daemon -> client : sem_post(&slot->done) after storing DONE.
 *   client -> daemon : sem_post(&shm->req_sem), only if shm->daemon_sleeping.
 *   The daemon sets daemon_sleeping (seq_cst), rescans the slots, and only
 *   then blocks in sem_wait; see fio_srv_next() in fio_shm_server.c.
 *
 * ERRORS
 *   slot->ret follows the kernel driver's convention: >= 0 is the ioctl
 *   return value, < 0 is -errno.  The client maps that to -1 + errno.
 *   Client-generated errno values: ENOTCONN (no daemon), ECONNRESET (daemon
 *   restarted mid-call), ETIMEDOUT, EMSGSIZE (data larger than the slot),
 *   EAGAIN (no free slot), EPROTO (ABI mismatch).
 *
 * DAEMON RESTART
 *   The daemon must NOT shm_unlink() the object.  fio_srv_open() re-initialises
 *   it in place and bumps daemon_gen, so already-mapped clients see the new
 *   daemon.  All session handles from older generations must be rejected.
 *
 * CLIENT DEATH
 *   The kernel driver released a process's registrations when its fd closed.
 *   The daemon must do the same: it has client_pid/client_start for each
 *   call, and should also remember them per session (taken from FIO_OP_REGISTER)
 *   and poll with fio_srv_pid_alive().
 * ----------------------------------------------------------------------------
 */
#ifndef FIO_SHM_H
#define FIO_SHM_H

#include <stddef.h>
#include <stdalign.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <semaphore.h>
#include <sys/types.h>

#include "fioapi.h"

#define FIO_SHM_NAME     "/fioapi"
#define FIO_SHM_MAGIC    0x4F494646u            /* 'FFIO' */
#define FIO_SHM_ABI      2u                    /* 2: + TS2_PORT1_STATE, WD_RATE_SET (nextfio) */

#ifndef FIO_SHM_NSLOTS
#define FIO_SHM_NSLOTS   32                     /* concurrent calls in flight */
#endif
#ifndef FIO_SHM_DATA
#define FIO_SHM_DATA     4096                   /* payload bytes per slot */
#endif

/* Largest payloads the API can produce (see static asserts below). */
#define FIO_SHM_MAX_FRAME 1024                  /* FIOMAN_MAX_{TX,RX}_FRAME_SIZE */

/* ---- operations: one per ioctl of the reference driver ------------------ */
/*
 * Argument map.  "h" = slot->handle, "d" = slot->dev, a0..a3 = slot->arg[],
 * in/out = slot->data[] (in is consumed before out is written, they overlap),
 * v0/v1 = slot->out[0..1].  Result is slot->ret (+ out_len for data).
 *
 *  op                    h  d   a0          a1       a2       in data               out data / values       ret
 *  REGISTER              -  -                                                                               new h (>=0)
 *  DEREGISTER            h
 *  FIOD_REGISTER         h     port        fiod                                                              new d (>=0)
 *  FIOD_DEREGISTER/ENABLE/DISABLE  h d
 *  QUERY_FIOD            h     port        fiod                                                              >=0 / -errno
 *  APIVER                h                                                         char[80] driver version
 *  RESV_SET              h d   count                          u8[count]
 *  RESV_GET              h d   view        count                                   u8[count]
 *  CHAN_RESV_SET         h d   count                          u8[count]
 *  CHAN_RESV_GET         h d   view        count                                   u8[count]
 *  OUTPUTS_SET           h d   num                            plus[num] minus[num]
 *  OUTPUTS_GET           h d   view        num                                     plus[num] minus[num]
 *  TXN_BEGIN/COMMIT      h
 *  CHAN_MAP_COUNT        h d   view                                                                          count
 *  CHAN_MAP_GET          h d   view        count                                   FIO_CHANNEL_MAP[count]
 *  CHAN_MAP_SET          h d   count                          FIO_CHANNEL_MAP[count]
 *  INPUTS_GET            h d   type        num                                     u8[num]
 *  MMU_FLASH_GET/SET     h d   view / bit                                          v0 = bit (GET)
 *  TS_FMS_GET/SET        h d   view / state                                        v0 = state (GET)
 *  TS1_VM_GET/SET        h d   view / state                                        v0 = state (GET)
 *  CMU_CFG_COUNT         h d                                                                                 count
 *  CMU_DC_GET/SET        h d   view / mask                                         v0 = mask (GET)
 *  CMU_FSA_GET/SET       h d   view / fsa                                          v0 = fsa (GET)
 *  STATUS_GET            h d                                                       FIO_FIOD_STATUS
 *  STATUS_RESET          h d
 *  FRAME_SCHD_GET        h d   view        count                                   FIO_FRAME_SCHD[count]
 *  FRAME_SCHD_SET        h d   count                          FIO_FRAME_SCHD[count]
 *  FILTER_GET            h d   view        count                                   FIO_INPUT_FILTER[count]
 *  FILTER_SET            h d   count                          FIO_INPUT_FILTER[count]
 *  FRAME_READ            h d   rx_frame    count    timeout   (slot->timeout_ms)    u8[ret]  v0 = seq     bytes   MAY BE DEFERRED
 *                                                    (nextfio's fio_fiod_frame_read() has no timeout argument and sends 0:
 *                                                     -ETIMEDOUT at once if no frame is ready.  Only the
 *                                                     fio_fiod_frame_read_wait() extension sends a non-zero one.)
 *  FRAME_WRITE           h d   tx_frame    count              u8[count]
 *  FRAME_SIZE            h d   rx_frame                                            v0 = seq                size
 *  NOTIFY_REG            h d   rx_frame    notify             (daemon: remember slot->client_pid/tid,
 *                                                              raise FIO_SIGIO at that thread via tgkill/sigqueue)
 *  NOTIFY_DEREG          h d   rx_frame
 *  NOTIFY_QUERY          h                                                         FIO_NOTIFY_INFO         0 / -errno
 *  SET_TIME_OFFSET       h     (uint32_t)(int32_t)seconds
 *  TRANS_GET             h d   view        count                                   u8[count]
 *  TRANS_SET             h d   count                          u8[count]
 *  TRANS_READ            h d   count                                               FIO_TRANS_BUFFER[ret] v0 = FIO_TRANS_STATUS   entries
 *  WD_REG/WD_DEREG/WD_HB h d
 *  WD_RES_GET            h d                                                       v0 = output
 *  WD_RES_SET            h d   output
 *  HM_REG                h     timeout
 *  HM_DEREG/HB/RESET     h
 *  TS2_PORT1_STATE       h     port                                                v0 = FIO_TS2_PORT1_STATE   0 / -errno
 *  WD_RATE_SET           h d   rate
 */
enum fio_op {
    FIO_OP_NONE = 0,
    FIO_OP_REGISTER, FIO_OP_DEREGISTER,
    FIO_OP_FIOD_REGISTER, FIO_OP_FIOD_DEREGISTER, FIO_OP_FIOD_ENABLE, FIO_OP_FIOD_DISABLE,
    FIO_OP_QUERY_FIOD, FIO_OP_APIVER,
    FIO_OP_RESV_SET, FIO_OP_RESV_GET, FIO_OP_CHAN_RESV_SET, FIO_OP_CHAN_RESV_GET,
    FIO_OP_OUTPUTS_SET, FIO_OP_OUTPUTS_GET, FIO_OP_TXN_BEGIN, FIO_OP_TXN_COMMIT,
    FIO_OP_CHAN_MAP_COUNT, FIO_OP_CHAN_MAP_GET, FIO_OP_CHAN_MAP_SET,
    FIO_OP_INPUTS_GET,
    FIO_OP_MMU_FLASH_GET, FIO_OP_MMU_FLASH_SET,
    FIO_OP_TS_FMS_GET, FIO_OP_TS_FMS_SET, FIO_OP_TS1_VM_GET, FIO_OP_TS1_VM_SET,
    FIO_OP_CMU_CFG_COUNT, FIO_OP_CMU_DC_GET, FIO_OP_CMU_DC_SET,
    FIO_OP_CMU_FSA_GET, FIO_OP_CMU_FSA_SET,
    FIO_OP_STATUS_GET, FIO_OP_STATUS_RESET,
    FIO_OP_FRAME_SCHD_GET, FIO_OP_FRAME_SCHD_SET, FIO_OP_FILTER_GET, FIO_OP_FILTER_SET,
    FIO_OP_FRAME_READ, FIO_OP_FRAME_WRITE, FIO_OP_FRAME_SIZE,
    FIO_OP_NOTIFY_REG, FIO_OP_NOTIFY_DEREG, FIO_OP_NOTIFY_QUERY,
    FIO_OP_SET_TIME_OFFSET,
    FIO_OP_TRANS_GET, FIO_OP_TRANS_SET, FIO_OP_TRANS_READ,
    FIO_OP_WD_REG, FIO_OP_WD_DEREG, FIO_OP_WD_RES_GET, FIO_OP_WD_RES_SET, FIO_OP_WD_HB,
    FIO_OP_HM_REG, FIO_OP_HM_DEREG, FIO_OP_HM_HB, FIO_OP_HM_RESET,
    FIO_OP_TS2_PORT1_STATE,         /* Intelight nextfio: TS2 port 1 disable pin */
    FIO_OP_WD_RATE_SET,             /* Intelight nextfio: watchdog toggle rate */
    FIO_OP_MAX
};

/* ---- FIO_APP_HANDLE encoding (daemon side; opaque to clients) ----------- */
/* Non-negative int: [30:8] daemon generation / session serial, [7:0] index. */
#define FIO_HANDLE_MAKE(gen, idx) \
    ((int32_t)((((uint32_t)(gen) & 0x7FFFFFu) << 8) | ((uint32_t)(idx) & 0xFFu)))
#define FIO_HANDLE_INDEX(h)  ((uint32_t)(h) & 0xFFu)
#define FIO_HANDLE_GEN(h)    (((uint32_t)(h) >> 8) & 0x7FFFFFu)

/* ---- slot state word ----------------------------------------------------- */
enum fio_slot_state {
    FIO_SLOT_FREE = 0, FIO_SLOT_CLAIMED, FIO_SLOT_REQ, FIO_SLOT_BUSY,
    FIO_SLOT_DONE, FIO_SLOT_ABANDONED
};
/* The state word is 32 bits so it is lock-free on 32-bit CPUs (PowerPC32 has no
 * 64-bit lwarx/stwcx).  [31:4] = per-slot ticket, [3:0] = state.  A slot's ticket
 * is bumped each time the slot is claimed, so a stale CAS naming an old ticket
 * can never match a recycled slot (it would take 2^28 reuses of the same slot). */
#define FIO_ST_STATE(w)    ((uint32_t)(w) & 0xFu)
#define FIO_ST_TICKET(w)   ((uint32_t)(w) >> 4)
#define FIO_ST_MAKE(s, t)  ((((uint32_t)(t) & 0x0FFFFFFFu) << 4) | ((uint32_t)(s) & 0xFu))

struct fio_slot {
    _Atomic uint32_t st;            /* (ticket << 4) | state */

    /* request: written by the client while CLAIMED, read by the daemon */
    uint32_t op;                    /* enum fio_op */
    int32_t  handle;                /* FIO_APP_HANDLE */
    int32_t  dev;                   /* FIO_DEV_HANDLE */
    uint32_t arg[4];
    uint32_t in_len;                /* valid bytes in data[] */
    uint32_t out_cap;               /* bytes the client can accept back */
    uint32_t timeout_ms;            /* how long the daemon may defer (blocking ops) */
    int32_t  client_pid;
    int32_t  client_tid;
    uint64_t client_start;          /* informational only: the daemon does not trust it (it reads
                                     * /proc/<pid>/stat itself when the client registers) */

    /* response: written by the daemon while BUSY */
    int32_t  ret;                   /* >=0 result, <0 -errno */
    uint32_t out_len;               /* valid bytes in data[] */
    uint32_t out[2];                /* scalar results */

    sem_t    done;                  /* process-shared; posted after DONE */
    alignas(64) uint8_t data[FIO_SHM_DATA];
};

struct fio_shm {
    _Atomic uint32_t magic;         /* FIO_SHM_MAGIC once initialised */
    uint32_t abi;
    uint32_t struct_size;           /* sizeof(struct fio_shm) */
    uint32_t nslots;
    uint32_t data_size;
    _Atomic uint32_t ready;         /* 1 while a daemon is serving */
    _Atomic uint32_t daemon_gen;    /* bumped on every daemon start */
    _Atomic int32_t  daemon_pid;
    _Atomic uint32_t daemon_sleeping;
    sem_t            req_sem;       /* process-shared; wakes the daemon */
    alignas(64) struct fio_slot slot[FIO_SHM_NSLOTS];
};

/* The client reads these five words straight from the file to diagnose a mismatch before mapping it. */
_Static_assert(offsetof(struct fio_shm, magic) == 0 && offsetof(struct fio_shm, abi) == 4 &&
               offsetof(struct fio_shm, struct_size) == 8 && offsetof(struct fio_shm, nslots) == 12 &&
               offsetof(struct fio_shm, data_size) == 16, "fio_shm header layout changed");
_Static_assert(sizeof(FIO_FIOD_STATUS) <= FIO_SHM_DATA, "FIO_SHM_DATA too small for FIO_FIOD_STATUS");
_Static_assert(FIO_SHM_MAX_FRAME <= FIO_SHM_DATA, "FIO_SHM_DATA too small for a frame");
_Static_assert(sizeof(FIO_NOTIFY_INFO) <= 64, "unexpected FIO_NOTIFY_INFO size");
/* Atomics in shared memory must be lock-free: a library fallback (libatomic) uses
 * process-local locks and would not synchronise two processes.  Only 32-bit and
 * pointer-sized atomics are used, which every target we care about provides. */
_Static_assert(ATOMIC_INT_LOCK_FREE == 2, "32-bit atomics must be lock-free for shared memory");
_Static_assert(ATOMIC_POINTER_LOCK_FREE == 2, "pointer atomics must be lock-free");

/* ---- helpers shared by client and daemon -------------------------------- */

/* Process start time (clock ticks since boot) from /proc/<pid>/stat, field 22.
 * Returns 0 if the process does not exist or the file cannot be parsed. */
static inline uint64_t fio_shm_proc_start(pid_t pid)
{
    char path[48], buf[1024];
    snprintf(path, sizeof path, "/proc/%d/stat", (int)pid);
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    char *p = strrchr(buf, ')');            /* comm may contain spaces/parens */
    if (!p || !p[1])
        return 0;
    p += 2;                                  /* now at field 3 (state) */
    for (int field = 3; field < 22; field++) {
        p = strchr(p, ' ');
        if (!p)
            return 0;
        p++;
    }
    return strtoull(p, NULL, 10);
}

#endif /* FIO_SHM_H */
