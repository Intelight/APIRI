/*
 * fioman_shm.c - shared-memory front end for the user-space fioman daemon.
 *
 * Replaces what /dev/fio provided in the kernel module:
 *
 *   open()/release()  ->  FIO_OP_REGISTER / FIO_OP_DEREGISTER  (+ dead-client sweep)
 *   ioctl()           ->  one request slot, marshalled into the very same
 *                         FIO_IOC_* structure and handed to fioman_ioctl()
 *   blocking read     ->  parked here, re-run on wake-up, timed out here
 *
 * fioman_ioctl() is the unmodified reference dispatcher, so every range check
 * and every handler behaves exactly as before.  What this file adds is what the
 * kernel used to do implicitly:
 *
 *   * Slots are untrusted shared memory: the request header is snapshotted once,
 *     input is copied to a private buffer before use, and output is built in a
 *     private zeroed buffer and copied back, so handlers never touch shared
 *     memory (no TOCTOU, no overrun into a neighbour, no stale data leaking
 *     from one client's reply into another's).
 *   * Every length is checked against the slot capacity before a handler can
 *     use it (copy_to_user() used to fault; here it would silently overrun).
 *   * Handles are checked against the caller's pid: a handle is only usable by
 *     the process that registered it.
 */
#define _GNU_SOURCE
#include <kcompat.h>
#include <stdalign.h>

#include "fioman.h"
#include "fiomsg.h"
#include "fiodriver.h"
#include "fio_shm.h"
#include "fioman_shm.h"

#define NSESS   64                       /* <= 256: index is 8 bits of the handle */
#define GUARD   64

/* ---- sessions: one per fio_register(), the equivalent of one open("/dev/fio") */

struct session {
    int        used;
    uint32_t   serial;                   /* 23-bit, in the handle: stale handles die */
    pid_t      pid;
    uint64_t   start;
    struct file filp;                    /* kept (never freed): see kcompat fasync notes */
};
static struct session g_sess[NSESS];
static uint32_t g_serial;

/* ---- a request, snapshotted out of shared memory ------------------------------ */

struct req {
    struct fio_srv_req sr;
    uint32_t op;
    int32_t  handle, dev;
    uint32_t a[4];
    uint32_t in_len, out_cap, timeout_ms;
    pid_t    pid, tid;
    uint64_t start;
};
struct result { int32_t rc; uint32_t out_len; uint32_t v[2]; };

struct parked { int used; struct req q; int64_t deadline_ns; };
static struct parked g_park[FIO_SHM_NSLOTS];

/* private bounce buffers; the daemon is single-threaded */
static alignas(16) uint8_t g_in[FIO_SHM_DATA];
static alignas(16) uint8_t g_out[FIO_SHM_DATA + GUARD];

#define CANARY 0xA5

/* ---- helpers -------------------------------------------------------------------- */

static int in_ok(const struct req *q, uint64_t bytes)  { return bytes <= q->in_len; }
static int out_ok(const struct req *q, uint64_t bytes) { return bytes <= q->out_cap && bytes <= FIO_SHM_DATA; }
#define ELEMS(n, T) ((uint64_t)(n) * sizeof(T))

static struct session *sess_find(const struct req *q)
{
    uint32_t idx = FIO_HANDLE_INDEX(q->handle);
    if (q->handle < 0 || idx >= NSESS)
        return NULL;
    struct session *s = &g_sess[idx];
    if (!s->used || s->serial != FIO_HANDLE_GEN(q->handle) || s->pid != q->pid)
        return NULL;
    return s;
}

static void finish(struct req *q, const struct result *r)
{
    struct fio_slot *sl = q->sr.slot;
    uint32_t n = r->rc >= 0 ? r->out_len : 0;
    if (n > FIO_SHM_DATA)
        n = FIO_SHM_DATA;
    if (n)
        memcpy(sl->data, g_out, n);
    sl->out[0] = r->v[0];
    sl->out[1] = r->v[1];
    fio_srv_complete(&q->sr, r->rc, n);
}

/* ---- the translation table: slot -> FIO_IOC_* -> fioman_ioctl() ------------------ */

#define IOC(cmd, arg)  fioman_ioctl(f, (cmd), (unsigned long)(arg))

static long dispatch(struct session *s, struct req *q, struct result *r)
{
    struct file *f = &s->filp;
    const uint32_t *a = q->a;
    long rc;

    switch (q->op) {

    case FIO_OP_FIOD_REGISTER: {
        FIO_IOC_FIOD x = { .port = a[0], .fiod = a[1] };
        return IOC(FIOMAN_IOC_REG_FIOD, &x); }
    case FIO_OP_FIOD_DEREGISTER: return IOC(FIOMAN_IOC_DEREG_FIOD, (long)q->dev);
    case FIO_OP_FIOD_ENABLE:     return IOC(FIOMAN_IOC_ENABLE_FIOD, (long)q->dev);
    case FIO_OP_FIOD_DISABLE:    return IOC(FIOMAN_IOC_DISABLE_FIOD, (long)q->dev);
    case FIO_OP_QUERY_FIOD: {
        FIO_IOC_FIOD x = { .port = a[0], .fiod = a[1] };
        return IOC(FIOMAN_IOC_QUERY_FIOD, &x); }

    case FIO_OP_APIVER: {
        if (!out_ok(q, 80)) return -EINVAL;
        rc = IOC(FIOMAN_IOC_VERSION_GET, g_out);      /* copies strlen() bytes, no NUL */
        r->out_len = 80;
        return rc; }

    /* ---- reservations --------------------------------------------------------- */
    case FIO_OP_RESV_SET: {
        FIO_IOC_RESERVE_SET x = { .dev_handle = q->dev, .data = g_in, .count = a[0] };
        if (!in_ok(q, x.count)) return -EINVAL;
        return IOC(FIOMAN_IOC_RESERVE_SET, &x); }
    case FIO_OP_RESV_GET: {
        FIO_IOC_RESERVE_GET x = { .dev_handle = q->dev, .view = a[0], .data = g_out, .count = a[1] };
        if (!out_ok(q, x.count)) return -EINVAL;
        r->out_len = x.count;
        return IOC(FIOMAN_IOC_RESERVE_GET, &x); }
    case FIO_OP_CHAN_RESV_SET: {
        FIO_IOC_CHANNEL_RESERVE_SET x = { .dev_handle = q->dev, .data = g_in, .count = a[0] };
        if (!in_ok(q, x.count)) return -EINVAL;
        return IOC(FIOMAN_IOC_CHANNEL_RESERVE_SET, &x); }
    case FIO_OP_CHAN_RESV_GET: {
        FIO_IOC_CHANNEL_RESERVE_GET x = { .dev_handle = q->dev, .view = a[0], .data = g_out, .count = a[1] };
        if (!out_ok(q, x.count)) return -EINVAL;
        r->out_len = x.count;
        return IOC(FIOMAN_IOC_CHANNEL_RESERVE_GET, &x); }

    /* ---- outputs -------------------------------------------------------------- */
    case FIO_OP_OUTPUTS_SET: {
        FIO_IOC_OUTPUTS_SET x = { .dev_handle = q->dev, .ls_plus = g_in,
                                  .ls_minus = g_in + (a[0] <= FIO_SHM_DATA ? a[0] : 0),
                                  .num_ls_bytes = a[0] };
        if (!in_ok(q, 2ull * a[0])) return -EINVAL;
        return IOC(FIOMAN_IOC_OUTPUTS_SET, &x); }
    case FIO_OP_OUTPUTS_GET: {
        FIO_IOC_OUTPUTS_GET x = { .dev_handle = q->dev, .view = a[0], .ls_plus = g_out,
                                  .ls_minus = g_out + (a[1] <= FIO_SHM_DATA ? a[1] : 0),
                                  .num_ls_bytes = a[1] };
        if (!out_ok(q, 2ull * a[1])) return -EINVAL;
        r->out_len = 2 * a[1];
        return IOC(FIOMAN_IOC_OUTPUTS_GET, &x); }
    case FIO_OP_TXN_BEGIN:  return IOC(FIOMAN_IOC_TRANSACTION_BEGIN, 0);
    case FIO_OP_TXN_COMMIT: return IOC(FIOMAN_IOC_TRANSACTION_COMMIT, 0);

    /* ---- channel maps --------------------------------------------------------- */
    case FIO_OP_CHAN_MAP_COUNT: {
        FIO_IOC_CHAN_MAP_COUNT x = { .dev_handle = q->dev, .view = a[0] };
        return IOC(FIOMAN_IOC_CHAN_MAP_COUNT, &x); }
    case FIO_OP_CHAN_MAP_GET: {
        FIO_IOC_CHAN_MAP_GET x = { .dev_handle = q->dev, .view = a[0],
                                   .map = (FIO_CHANNEL_MAP *)g_out, .count = a[1] };
        if (!out_ok(q, ELEMS(a[1], FIO_CHANNEL_MAP))) return -EINVAL;
        r->out_len = ELEMS(a[1], FIO_CHANNEL_MAP);
        return IOC(FIOMAN_IOC_CHAN_MAP_GET, &x); }
    case FIO_OP_CHAN_MAP_SET: {
        FIO_IOC_CHAN_MAP_SET x = { .dev_handle = q->dev, .map = (FIO_CHANNEL_MAP *)g_in, .count = a[0] };
        if (!in_ok(q, ELEMS(a[0], FIO_CHANNEL_MAP))) return -EINVAL;
        return IOC(FIOMAN_IOC_CHAN_MAP_SET, &x); }

    case FIO_OP_INPUTS_GET: {
        FIO_IOC_INPUTS_GET x = { .dev_handle = q->dev, .inputs_type = a[0], .data = g_out,
                                 .num_data_bytes = a[1] };
        if (!out_ok(q, x.num_data_bytes)) return -EINVAL;
        r->out_len = x.num_data_bytes;
        return IOC(FIOMAN_IOC_INPUTS_GET, &x); }

    /* ---- device specific scalars ---------------------------------------------- */
    case FIO_OP_MMU_FLASH_GET: {
        FIO_MMU_FLASH_BIT v = 0;
        FIO_IOC_MMU_FLASH_BIT_GET x = { .dev_handle = q->dev, .view = a[0], .fb = &v };
        rc = IOC(FIOMAN_IOC_MMU_FLASH_BIT_GET, &x);
        r->v[0] = (uint32_t)v;
        return rc; }
    case FIO_OP_MMU_FLASH_SET: {
        FIO_IOC_MMU_FLASH_BIT_SET x = { .dev_handle = q->dev, .fb = a[0] };
        return IOC(FIOMAN_IOC_MMU_FLASH_BIT_SET, &x); }
    case FIO_OP_TS_FMS_GET: {
        FIO_TS_FM_STATE v = 0;
        FIO_IOC_TS_FMS_GET x = { .dev_handle = q->dev, .view = a[0], .fms = &v };
        rc = IOC(FIOMAN_IOC_TS_FMS_GET, &x);
        r->v[0] = (uint32_t)v;
        return rc; }
    case FIO_OP_TS_FMS_SET: {
        FIO_IOC_TS_FMS_SET x = { .dev_handle = q->dev, .fms = a[0] };
        return IOC(FIOMAN_IOC_TS_FMS_SET, &x); }
    case FIO_OP_TS1_VM_GET: {
        FIO_TS1_VM_STATE v = 0;
        FIO_IOC_TS1_VM_GET x = { .dev_handle = q->dev, .view = a[0], .vms = &v };
        rc = IOC(FIOMAN_IOC_TS1_VM_GET, &x);
        r->v[0] = (uint32_t)v;
        return rc; }
    case FIO_OP_TS1_VM_SET: {
        FIO_IOC_TS1_VM_SET x = { .dev_handle = q->dev, .vms = a[0] };
        return IOC(FIOMAN_IOC_TS1_VM_SET, &x); }
    case FIO_OP_CMU_CFG_COUNT: return IOC(FIOMAN_IOC_CMU_CFG_CHANGE_COUNT, (long)q->dev);
    case FIO_OP_CMU_DC_GET: {
        FIO_CMU_DC_MASK v = 0;
        FIO_IOC_CMU_DC_GET x = { .dev_handle = q->dev, .view = a[0], .mask = &v };
        rc = IOC(FIOMAN_IOC_CMU_DC_GET, &x);
        r->v[0] = (uint32_t)v;
        return rc; }
    case FIO_OP_CMU_DC_SET: {
        FIO_IOC_CMU_DC_SET x = { .dev_handle = q->dev, .mask = a[0] };
        return IOC(FIOMAN_IOC_CMU_DC_SET, &x); }
    case FIO_OP_CMU_FSA_GET: {
        FIO_CMU_FSA v = 0;
        FIO_IOC_CMU_FSA_GET x = { .dev_handle = q->dev, .view = a[0], .fsa = &v };
        rc = IOC(FIOMAN_IOC_CMU_FSA_GET, &x);
        r->v[0] = (uint32_t)v;
        return rc; }
    case FIO_OP_CMU_FSA_SET: {
        FIO_IOC_CMU_FSA_SET x = { .dev_handle = q->dev, .fsa = a[0] };
        return IOC(FIOMAN_IOC_CMU_FSA_SET, &x); }

    /* ---- status, schedules, filters ------------------------------------------- */
    case FIO_OP_STATUS_GET: {
        FIO_IOC_FIOD_STATUS x = { .dev_handle = q->dev, .status = (FIO_FIOD_STATUS *)g_out };
        if (!out_ok(q, sizeof(FIO_FIOD_STATUS))) return -EINVAL;
        r->out_len = sizeof(FIO_FIOD_STATUS);
        return IOC(FIOMAN_IOC_FIOD_STATUS_GET, &x); }
    case FIO_OP_STATUS_RESET: return IOC(FIOMAN_IOC_FIOD_STATUS_RESET, (long)q->dev);
    case FIO_OP_FRAME_SCHD_GET: {
        FIO_IOC_FIOD_FRAME_SCHD_GET x = { .dev_handle = q->dev, .view = a[0],
                                          .frame_schd = (FIO_FRAME_SCHD *)g_out, .count = a[1] };
        if (!out_ok(q, ELEMS(a[1], FIO_FRAME_SCHD))) return -EINVAL;
        r->out_len = ELEMS(a[1], FIO_FRAME_SCHD);
        return IOC(FIOMAN_IOC_FIOD_FRAME_SCHD_GET, &x); }
    case FIO_OP_FRAME_SCHD_SET: {
        FIO_IOC_FIOD_FRAME_SCHD_SET x = { .dev_handle = q->dev,
                                          .frame_schd = (FIO_FRAME_SCHD *)g_in, .count = a[0] };
        if (!in_ok(q, ELEMS(a[0], FIO_FRAME_SCHD))) return -EINVAL;
        return IOC(FIOMAN_IOC_FIOD_FRAME_SCHD_SET, &x); }
    case FIO_OP_FILTER_GET: {
        FIO_IOC_FIOD_INPUTS_FILTER_GET x = { .dev_handle = q->dev, .view = a[0],
                                             .input_filter = (FIO_INPUT_FILTER *)g_out, .count = a[1] };
        if (!out_ok(q, ELEMS(a[1], FIO_INPUT_FILTER))) return -EINVAL;
        r->out_len = ELEMS(a[1], FIO_INPUT_FILTER);
        return IOC(FIOMAN_IOC_FIOD_INPUTS_FILTER_GET, &x); }
    case FIO_OP_FILTER_SET: {
        FIO_IOC_FIOD_INPUTS_FILTER_SET x = { .dev_handle = q->dev,
                                             .input_filter = (FIO_INPUT_FILTER *)g_in, .count = a[0] };
        if (!in_ok(q, ELEMS(a[0], FIO_INPUT_FILTER))) return -EINVAL;
        return IOC(FIOMAN_IOC_FIOD_INPUTS_FILTER_SET, &x); }

    /* ---- frames --------------------------------------------------------------- */
    case FIO_OP_FRAME_READ: {
        unsigned int seq = 0;
        FIO_IOC_FIOD_FRAME_READ x = { .dev_handle = q->dev, .rx_frame = a[0], .seq_number = &seq,
                                      .buf = g_out, .count = a[1], .timeout = a[2] };
        if (!out_ok(q, x.count)) return -EINVAL;
        rc = IOC(FIOMAN_IOC_FIOD_FRAME_READ, &x);
        if (rc >= 0) {
            r->out_len = (uint32_t)rc;
            r->v[0] = seq;
        }
        return rc; }
    case FIO_OP_FRAME_WRITE: {
        FIO_IOC_FIOD_FRAME_WRITE x = { .dev_handle = q->dev, .tx_frame = a[0],
                                       .payload = g_in, .count = a[1] };
        if (!in_ok(q, x.count)) return -EINVAL;
        return IOC(FIOMAN_IOC_FIOD_FRAME_WRITE, &x); }
    case FIO_OP_FRAME_SIZE: {
        unsigned int seq = 0;
        FIO_IOC_FIOD_FRAME_SIZE x = { .dev_handle = q->dev, .rx_frame = a[0], .seq_number = &seq };
        rc = IOC(FIOMAN_IOC_FIOD_FRAME_SIZE, &x);
        r->v[0] = seq;
        return rc; }

    /* ---- notification: signals go to the thread that registered --------------- */
    case FIO_OP_NOTIFY_REG: {
        FIO_IOC_FIOD_FRAME_NOTIFY_REG x = { .dev_handle = q->dev, .rx_frame = a[0], .notify = a[1] };
        return IOC(FIOMAN_IOC_FIOD_FRAME_NOTIFY_REG, &x); }
    case FIO_OP_NOTIFY_DEREG: {
        FIO_IOC_FIOD_FRAME_NOTIFY_DEREG x = { .dev_handle = q->dev, .rx_frame = a[0] };
        return IOC(FIOMAN_IOC_FIOD_FRAME_NOTIFY_DEREG, &x); }
    case FIO_OP_NOTIFY_QUERY: {
        FIO_IOC_QUERY_NOTIFY_INFO x = { .notify_info = (FIO_NOTIFY_INFO *)g_out };
        if (!out_ok(q, sizeof(FIO_NOTIFY_INFO))) return -EINVAL;
        r->out_len = sizeof(FIO_NOTIFY_INFO);
        return IOC(FIOMAN_IOC_QUERY_NOTIFY_INFO, &x); }

    case FIO_OP_SET_TIME_OFFSET: {
        int off = (int32_t)a[0];
        return IOC(FIOMAN_IOC_SET_LOCAL_TIME_OFFSET, &off); }

    /* ---- input transitions ---------------------------------------------------- */
    case FIO_OP_TRANS_GET: {
        FIO_IOC_INPUTS_TRANS_GET x = { .dev_handle = q->dev, .view = a[0], .data = g_out, .count = a[1] };
        if (!out_ok(q, x.count)) return -EINVAL;
        r->out_len = x.count;
        return IOC(FIOMAN_IOC_INPUTS_TRANS_GET, &x); }
    case FIO_OP_TRANS_SET: {
        FIO_IOC_INPUTS_TRANS_SET x = { .dev_handle = q->dev, .data = g_in, .count = a[0] };
        if (!in_ok(q, x.count)) return -EINVAL;
        return IOC(FIOMAN_IOC_INPUTS_TRANS_SET, &x); }
    case FIO_OP_TRANS_READ: {
        FIO_TRANS_STATUS st = 0;
        FIO_IOC_INPUTS_TRANS_READ x = { .dev_handle = q->dev, .status = &st,
                                        .trans_buf = (FIO_TRANS_BUFFER *)g_out, .count = a[0] };
        if (!out_ok(q, ELEMS(a[0], FIO_TRANS_BUFFER))) return -EINVAL;
        rc = IOC(FIOMAN_IOC_INPUTS_TRANS_READ, &x);
        if (rc > 0)
            r->out_len = (uint32_t)(rc * sizeof(FIO_TRANS_BUFFER));
        r->v[0] = (uint32_t)st;
        return rc; }

    /* ---- watchdog / health monitor -------------------------------------------- */
    case FIO_OP_WD_REG:    return IOC(FIOMAN_IOC_WD_REG, (long)q->dev);
    case FIO_OP_WD_DEREG:  return IOC(FIOMAN_IOC_WD_DEREG, (long)q->dev);
    case FIO_OP_WD_HB:     return IOC(FIOMAN_IOC_WD_HB, (long)q->dev);
    case FIO_OP_WD_RES_GET: {
        unsigned int out = 0;
        FIO_IOC_FIOD_WD_RES_GET x = { .dev_handle = q->dev, .output = &out };
        rc = IOC(FIOMAN_IOC_WD_RES_GET, &x);
        r->v[0] = out;
        return rc; }
    case FIO_OP_WD_RES_SET: {
        FIO_IOC_FIOD_WD_RES_SET x = { .dev_handle = q->dev, .output = a[0] };
        return IOC(FIOMAN_IOC_WD_RES_SET, &x); }
    case FIO_OP_HM_REG:    return IOC(FIOMAN_IOC_HM_REG, (long)a[0]);
    case FIO_OP_HM_DEREG:  return IOC(FIOMAN_IOC_HM_DEREG, 0);
    case FIO_OP_HM_HB:     return IOC(FIOMAN_IOC_HM_HEARTBEAT, 0);
    case FIO_OP_HM_RESET:  return IOC(FIOMAN_IOC_HM_RESET, 0);

    /* ---- Intelight nextfio additions ------------------------------------------ */
#ifdef TS2_PORT1_STATE
    case FIO_OP_TS2_PORT1_STATE: {
        FIO_TS2_PORT1_STATE st = FIO_TS2_PORT1_DISABLED;
        FIO_IOC_TS2_PORT1_STATE x = { .port = a[0], .state = &st };
        rc = IOC(FIOMAN_IOC_TS2_PORT1_STATE, &x);
        r->v[0] = (uint32_t)st;
        return rc; }
#endif
#ifdef NEW_WATCHDOG
    case FIO_OP_WD_RATE_SET: {
        FIO_IOC_FIOD_WD_RATE_SET x = { .dev_handle = q->dev, .rate = a[0] };
        return IOC(FIOMAN_IOC_WD_RATE_SET, &x); }
#endif
    }
    return -ENOTTY;                       /* what the kernel returned for an unknown ioctl */
}

/* ---- run one request (also used to re-run a parked read) ---------------------------- */

static void session_close(struct session *s);

static void exec(struct req *q, struct result *r)
{
    memset(r, 0, sizeof *r);
    memset(g_out, 0, FIO_SHM_DATA);
    memset(g_out + FIO_SHM_DATA, CANARY, GUARD);

    struct session *s = sess_find(q);
    if (!s) {
        r->rc = -EBADF;
        return;
    }
    kc_set_current(q->pid, q->tid);          /* f_setown(current->pid) in notify registration */
    r->rc = (int32_t)dispatch(s, q, r);

    for (int i = 0; i < GUARD; i++) {
        if (g_out[FIO_SHM_DATA + i] != CANARY) {
            fprintf(stderr, "fioman: op %u overran its output buffer\n", q->op);
            r->rc = -EIO;
            r->out_len = 0;
            break;
        }
    }
}

/* ---- sessions ----------------------------------------------------------------------- */

static void complete_parked_for(struct session *s, int32_t rc)
{
    for (int i = 0; i < FIO_SHM_NSLOTS; i++) {
        struct parked *p = &g_park[i];
        if (p->used && sess_find(&p->q) == s) {
            struct result r = { .rc = rc };
            finish(&p->q, &r);
            p->used = 0;
        }
    }
}

static void session_close(struct session *s)
{
    kc_printk("fioman: session %u (pid %d) closed\n", s->serial, (int)s->pid);
    complete_parked_for(s, -EBADF);
    kc_set_current(s->pid, 0);
    fioman_release(NULL, &s->filp);          /* deregisters fiods, stops hm timer, frees */
    kc_file_invalidate(&s->filp);            /* its fasync entries are now dead */
    s->used = 0;
}

static int64_t session_open(struct req *q, struct result *r)
{
    for (int i = 0; i < NSESS; i++) {
        struct session *s = &g_sess[i];
        if (s->used)
            continue;
        kc_file_init(&s->filp);
        kc_set_current(q->pid, q->tid);
        int rc = fioman_open(NULL, &s->filp);
        if (rc < 0)
            return rc;
        g_serial = (g_serial + 1) & 0x7FFFFF;
        if (g_serial == 0)
            g_serial = 1;
        s->used = 1;
        s->serial = g_serial;
        s->pid = q->pid;
        s->start = fio_shm_proc_start(q->pid);   /* read by us, not taken from the slot (0 if no /proc) */
        r->rc = FIO_HANDLE_MAKE(s->serial, i);
        return 0;
    }
    return -EMFILE;
}

/* ---- public ---------------------------------------------------------------------------- */

void fioshm_init(struct fio_shm *shm)
{
    (void)shm;
    memset(g_sess, 0, sizeof g_sess);
    memset(g_park, 0, sizeof g_park);
}

void fioshm_handle(struct fio_srv_req *sr)
{
    struct fio_slot *sl = sr->slot;
    struct req q;
    struct result r;

    /* snapshot: after this, nothing reads the request out of shared memory again */
    q.sr = *sr;
    q.op = sl->op;
    q.handle = sl->handle;
    q.dev = sl->dev;
    memcpy(q.a, sl->arg, sizeof q.a);
    q.in_len = sl->in_len;
    q.out_cap = sl->out_cap;
    q.timeout_ms = sl->timeout_ms;
    q.pid = sl->client_pid;
    q.tid = sl->client_tid;
    q.start = sl->client_start;

    memset(&r, 0, sizeof r);
    if (q.op == FIO_OP_NONE || q.op >= FIO_OP_MAX || q.in_len > FIO_SHM_DATA ||
        q.out_cap > FIO_SHM_DATA || q.pid <= 0) {
        r.rc = -EINVAL;
        finish(&q, &r);
        return;
    }
    memcpy(g_in, sl->data, q.in_len);

    if (q.op == FIO_OP_REGISTER) {
        int64_t e = session_open(&q, &r);
        if (e < 0)
            r.rc = (int32_t)e;
        finish(&q, &r);
        return;
    }
    if (q.op == FIO_OP_DEREGISTER) {
        struct session *s = sess_find(&q);
        if (s) {
            session_close(s);
            r.rc = 0;
        } else {
            r.rc = -EBADF;
        }
        finish(&q, &r);
        return;
    }

    exec(&q, &r);

    if (r.rc == FIOMAN_WOULD_BLOCK) {            /* frame_read: no response yet */
        if (q.timeout_ms == 0) {
            r.rc = -ETIMEDOUT;                   /* what wait_event_*_timeout(…, 0) gave */
        } else {
            for (int i = 0; i < FIO_SHM_NSLOTS; i++) {
                if (!g_park[i].used) {
                    g_park[i].used = 1;
                    g_park[i].q = q;
                    g_park[i].deadline_ns = kc_now_ns() + (int64_t)q.timeout_ms * 1000000LL;
                    return;                      /* stays BUSY until completed later */
                }
            }
            r.rc = -EBUSY;
        }
    }
    finish(&q, &r);
}

void fioshm_service(void)
{
    int woke = kc_take_wake();
    int64_t now = kc_now_ns();

    for (int i = 0; i < FIO_SHM_NSLOTS; i++) {
        struct parked *p = &g_park[i];
        if (!p->used)
            continue;
        struct result r;
        if (!sess_find(&p->q)) {
            r.rc = -EBADF; r.out_len = 0; r.v[0] = r.v[1] = 0;
        } else if (woke || now >= p->deadline_ns) {
            exec(&p->q, &r);
            if (r.rc == FIOMAN_WOULD_BLOCK) {
                if (now < p->deadline_ns)
                    continue;                    /* still waiting */
                r.rc = -ETIMEDOUT;
                r.out_len = 0;
            }
        } else {
            continue;
        }
        finish(&p->q, &r);
        p->used = 0;
    }
}

int64_t fioshm_next_deadline_ns(void)
{
    int64_t best = -1;
    for (int i = 0; i < FIO_SHM_NSLOTS; i++)
        if (g_park[i].used && (best < 0 || g_park[i].deadline_ns < best))
            best = g_park[i].deadline_ns;
    return best;
}

int fioshm_sweep(void)
{
    int n = 0;
    for (int i = 0; i < NSESS; i++) {
        struct session *s = &g_sess[i];
        if (s->used && !fio_srv_pid_alive(s->pid, s->start)) {
            int k = kill(s->pid, 0), e = errno;
            kc_printk("fioman: sweep: pid %d judged dead: kill=%d errno=%d start recorded=%llu now=%llu\n",
                      (int)s->pid, k, k < 0 ? e : 0, (unsigned long long)s->start,
                      (unsigned long long)fio_shm_proc_start(s->pid));
            session_close(s);
            n++;
        }
    }
    return n;
}

void fioshm_shutdown(void)
{
    for (int i = 0; i < NSESS; i++)
        if (g_sess[i].used)
            session_close(&g_sess[i]);
}

int fioshm_session_count(void)
{
    int n = 0;
    for (int i = 0; i < NSESS; i++)
        n += g_sess[i].used;
    return n;
}
