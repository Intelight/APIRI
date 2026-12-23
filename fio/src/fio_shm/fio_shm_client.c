/*
 * fio_shm_client.c - FIO API (fio.h) implemented over shared memory.
 *
 * Drop-in replacement for fio.c of the APIRI reference implementation: same
 * public functions, same return convention (>= 0 / -1 with errno), but each
 * call is a request slot in /dev/shm/fioapi served by the fioman daemon
 * instead of an ioctl on /dev/fio.  See fio_shm.h for the protocol.
 *
 * Thread-safe: any number of threads may call concurrently, with the same or
 * different handles.  Tunables (environment):
 *   FIO_SHM_SPIN_US   busy-poll this long for the reply before sleeping
 *                     (default 0; helps latency only with a spare core)
 *   FIO_SHM_TIMEOUT_MS  per-call limit for non-blocking calls (default 5000)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>

/* nextfio's fioman.h always enables these driver features; fio.h only declares the matching API
 * functions when the macros are defined, so define them before it is included. */
#ifndef NEW_WATCHDOG
#define NEW_WATCHDOG 1
#endif
#ifndef TS2_PORT1_STATE
#define TS2_PORT1_STATE 1
#endif

#include "fio.h"
#include "fio_shm.h"
#include "fio_shm_ext.h"

#define DEFAULT_CALL_TIMEOUT_MS 5000
#define HEALTH_SLICE_MS         100     /* how often a waiter checks the daemon */

#if defined(__x86_64__) || defined(__i386__)
# define cpu_relax() __asm__ __volatile__("pause")
#elif defined(__aarch64__)
# define cpu_relax() __asm__ __volatile__("yield")
#else
# define cpu_relax() __asm__ __volatile__("" ::: "memory")
#endif

/* ------------------------------------------------------------------------- */
/* Process-wide state                                                        */
/* ------------------------------------------------------------------------- */

static _Atomic(struct fio_shm *) g_shm;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pid_t    g_pid;
static uint64_t g_start;
static unsigned g_spin_us;
static unsigned g_call_timeout_ms = DEFAULT_CALL_TIMEOUT_MS;
static int      g_atfork_done;

static __thread pid_t    t_tid;
static __thread uint32_t t_hint;

static uint64_t mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void realtime_after_ms(struct timespec *ts, unsigned ms)
{
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec  += ms / 1000;
    ts->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec++;
        ts->tv_nsec -= 1000000000L;
    }
}

/* After fork() the child is a different process as far as the daemon cares. */
static void atfork_child(void)
{
    g_pid   = getpid();
    g_start = fio_shm_proc_start(g_pid);
    t_tid   = 0;
}

/* EPROTO used to be silent.  Say what differs, once per process (FIO_SHM_QUIET=1 silences it). */
static void report_mismatch(const uint32_t h[5])
{
    static int reported;
    if (reported++ || getenv("FIO_SHM_QUIET"))
        return;
    fprintf(stderr,
            "fio_shm: this program and the running fioman were built differently "
            "(daemon/client: format version %u/%u, struct size %u/%u, slots %u/%u, slot bytes %u/%u). "
            "Rebuild both from the same fio_shm.h with the same toolchain, then restart fioman.\n",
            h[1], (unsigned)FIO_SHM_ABI, h[2], (unsigned)sizeof(struct fio_shm),
            h[3], (unsigned)FIO_SHM_NSLOTS, h[4], (unsigned)FIO_SHM_DATA);
}

static int attach(void)
{
    if (atomic_load_explicit(&g_shm, memory_order_acquire))
        return 0;

    int err = 0;
    pthread_mutex_lock(&g_lock);
    if (!atomic_load_explicit(&g_shm, memory_order_relaxed)) {
        int fd = shm_open(FIO_SHM_NAME, O_RDWR, 0);
        if (fd < 0) {
            err = (errno == ENOENT) ? ENOTCONN : errno;
        } else {
            struct stat st;
            uint32_t hdr[5];                    /* magic, abi, struct_size, nslots, data_size */
            if (fstat(fd, &st) < 0) {
                err = errno;
            } else if (pread(fd, hdr, sizeof hdr, 0) == (ssize_t)sizeof hdr &&
                       hdr[0] == FIO_SHM_MAGIC &&
                       (hdr[1] != FIO_SHM_ABI || hdr[2] != sizeof(struct fio_shm) ||
                        hdr[3] != FIO_SHM_NSLOTS || hdr[4] != FIO_SHM_DATA)) {
                report_mismatch(hdr);           /* checked first: a differently-sized segment is a
                                                 * mismatch, not "daemon still starting" */
                err = EPROTO;
            } else if ((size_t)st.st_size < sizeof(struct fio_shm)) {
                err = ENOTCONN;                 /* daemon still creating it */
            } else {
                void *m = mmap(NULL, sizeof(struct fio_shm), PROT_READ | PROT_WRITE,
                               MAP_SHARED, fd, 0);
                if (m == MAP_FAILED) {
                    err = errno;
                } else {
                    struct fio_shm *s = m;
                    if (atomic_load_explicit(&s->magic, memory_order_acquire) != FIO_SHM_MAGIC) {
                        err = ENOTCONN;         /* not initialised yet */
                        munmap(m, sizeof *s);
                    } else if (s->abi != FIO_SHM_ABI || s->struct_size != sizeof *s ||
                               s->nslots != FIO_SHM_NSLOTS || s->data_size != FIO_SHM_DATA) {
                        uint32_t hh[5] = { s->magic, s->abi, s->struct_size, s->nslots, s->data_size };
                        report_mismatch(hh);
                        err = EPROTO;           /* client/daemon built differently */
                        munmap(m, sizeof *s);
                    } else {
                        const char *e;
                        g_pid   = getpid();
                        g_start = fio_shm_proc_start(g_pid);
                        if ((e = getenv("FIO_SHM_SPIN_US")) != NULL)
                            g_spin_us = (unsigned)strtoul(e, NULL, 10);
                        if ((e = getenv("FIO_SHM_TIMEOUT_MS")) != NULL && atoi(e) > 0)
                            g_call_timeout_ms = (unsigned)atoi(e);
                        if (!g_atfork_done) {
                            pthread_atfork(NULL, NULL, atfork_child);
                            g_atfork_done = 1;
                        }
                        atomic_store_explicit(&g_shm, s, memory_order_release);
                    }
                }
            }
            close(fd);
        }
    }
    pthread_mutex_unlock(&g_lock);

    if (err) {
        errno = err;
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* One call = claim slot, publish, wait, collect                             */
/* ------------------------------------------------------------------------- */

struct call {
    uint32_t    op;
    int32_t     handle, dev;
    uint32_t    a[4];
    const void *in;   uint32_t in_len;      /* request payload ...           */
    const void *in2;  uint32_t in2_len;     /* ... followed by this          */
    void       *out;  uint32_t out_cap;     /* reply payload goes here ...   */
    void       *out2; uint32_t out2_cap;    /* ... and from data+out_cap here */
    uint32_t    timeout_ms;                 /* extra wait for blocking ops   */
    /* results */
    uint32_t    out_len;
    uint32_t    v[2];
};

static struct fio_slot *slot_claim(struct fio_shm *shm, uint32_t *ticket)
{
    if (!t_tid) {
        t_tid  = (pid_t)syscall(SYS_gettid);
        t_hint = (uint32_t)t_tid % FIO_SHM_NSLOTS;      /* spread threads out */
    }
    for (int round = 0; round < 2000; round++) {        /* ~100 ms worst case */
        for (uint32_t k = 0; k < FIO_SHM_NSLOTS; k++) {
            uint32_t i = (t_hint + k) % FIO_SHM_NSLOTS;
            struct fio_slot *sl = &shm->slot[i];
            uint32_t w = atomic_load_explicit(&sl->st, memory_order_relaxed);
            if (FIO_ST_STATE(w) != FIO_SLOT_FREE)
                continue;
            uint32_t t = (FIO_ST_TICKET(w) + 1) & 0x0FFFFFFFu;   /* new ticket for this claim */
            if (atomic_compare_exchange_strong_explicit(&sl->st, &w,
                    FIO_ST_MAKE(FIO_SLOT_CLAIMED, t),
                    memory_order_acquire, memory_order_relaxed)) {
                t_hint  = i;
                *ticket = t;
                return sl;
            }
        }
        usleep(50);
    }
    return NULL;
}

/* The daemon posts ->done right after storing DONE; take that post so the
 * semaphore count stays balanced. */
static void consume_post(struct fio_slot *sl)
{
    struct timespec ts;
    realtime_after_ms(&ts, 50);
    while (sem_timedwait(&sl->done, &ts) < 0 && errno == EINTR)
        ;
}

/* Stop waiting.  Returns 0 if the call turned out to have completed (take the
 * result), -1 with errno = err if it is abandoned. */
static int give_up(struct fio_slot *sl, uint32_t t, int err)
{
    for (;;) {
        uint32_t w = atomic_load_explicit(&sl->st, memory_order_acquire);
        if (FIO_ST_TICKET(w) != t)
            break;                              /* slot was reset: not ours any more */
        uint32_t s = FIO_ST_STATE(w);
        if (s == FIO_SLOT_DONE) {
            consume_post(sl);
            return 0;
        }
        if (s == FIO_SLOT_REQ || s == FIO_SLOT_BUSY) {
            if (atomic_compare_exchange_strong_explicit(&sl->st, &w,
                    FIO_ST_MAKE(FIO_SLOT_ABANDONED, t),
                    memory_order_acq_rel, memory_order_acquire))
                break;                          /* daemon frees it when it finishes */
            continue;
        }
        break;
    }
    errno = err;
    return -1;
}

static int slot_wait(struct fio_shm *shm, struct fio_slot *sl, uint32_t t,
                     uint32_t gen, unsigned timeout_ms)
{
    const uint32_t want = FIO_ST_MAKE(FIO_SLOT_DONE, t);
    const uint64_t deadline = mono_ns() + (uint64_t)timeout_ms * 1000000ull;
    int consumed = 0;

    if (g_spin_us) {
        uint64_t end = mono_ns() + (uint64_t)g_spin_us * 1000ull;
        do {
            if (atomic_load_explicit(&sl->st, memory_order_acquire) == want) {
                consume_post(sl);
                return 0;
            }
            cpu_relax();
        } while (mono_ns() < end);
    }

    for (;;) {
        if (atomic_load_explicit(&sl->st, memory_order_acquire) == want) {
            if (!consumed)
                consume_post(sl);
            return 0;
        }

        uint64_t now = mono_ns();
        if (now >= deadline)
            return give_up(sl, t, ETIMEDOUT);

        unsigned slice = HEALTH_SLICE_MS;
        uint64_t left_ms = (deadline - now) / 1000000ull + 1;
        if (left_ms < slice)
            slice = (unsigned)left_ms;

        struct timespec ts;
        realtime_after_ms(&ts, slice);
        if (sem_timedwait(&sl->done, &ts) == 0) {
            consumed = 1;                       /* loop re-checks the state word */
            continue;
        }
        if (errno == EINTR)                     /* e.g. FIO_SIGIO handler ran */
            continue;

        /* slice expired: is anybody still there? */
        if (atomic_load_explicit(&shm->daemon_gen, memory_order_acquire) != gen)
            return give_up(sl, t, ECONNRESET);
        pid_t dp = atomic_load_explicit(&shm->daemon_pid, memory_order_relaxed);
        if (dp > 0 && kill(dp, 0) < 0 && errno == ESRCH)
            return give_up(sl, t, ENOTCONN);
    }
}

/* Returns the driver-style result (>= 0) or -1 with errno set. */
static int fio_do(struct call *c)
{
    if (attach() < 0)
        return -1;
    struct fio_shm *shm = atomic_load_explicit(&g_shm, memory_order_acquire);

    if (!atomic_load_explicit(&shm->ready, memory_order_acquire)) {
        errno = ENOTCONN;
        return -1;
    }
    if ((uint64_t)c->in_len + c->in2_len > FIO_SHM_DATA ||
        (uint64_t)c->out_cap + c->out2_cap > FIO_SHM_DATA) {
        errno = EMSGSIZE;
        return -1;
    }

    uint32_t gen = atomic_load_explicit(&shm->daemon_gen, memory_order_acquire);
    uint32_t t;
    struct fio_slot *sl = slot_claim(shm, &t);
    if (!sl) {
        errno = EAGAIN;
        return -1;
    }

    sl->op         = c->op;
    sl->handle     = c->handle;
    sl->dev        = c->dev;
    memcpy(sl->arg, c->a, sizeof sl->arg);
    sl->in_len     = c->in_len + c->in2_len;
    sl->out_cap    = c->out_cap + c->out2_cap;
    sl->timeout_ms = c->timeout_ms;
    sl->client_pid = g_pid;
    sl->client_tid = t_tid;
    sl->client_start = g_start;
    sl->ret = 0;
    sl->out_len = 0;
    if (c->in_len)
        memcpy(sl->data, c->in, c->in_len);
    if (c->in2_len)
        memcpy(sl->data + c->in_len, c->in2, c->in2_len);

    /* publish; fails only if a daemon restart reset the slot under us */
    uint32_t claimed = FIO_ST_MAKE(FIO_SLOT_CLAIMED, t);
    if (!atomic_compare_exchange_strong_explicit(&sl->st, &claimed,
            FIO_ST_MAKE(FIO_SLOT_REQ, t), memory_order_seq_cst, memory_order_relaxed)) {
        errno = ECONNRESET;
        return -1;
    }
    if (atomic_load_explicit(&shm->daemon_sleeping, memory_order_seq_cst))
        sem_post(&shm->req_sem);

    if (slot_wait(shm, sl, t, gen, g_call_timeout_ms + c->timeout_ms) < 0)
        return -1;

    int32_t  ret     = sl->ret;
    uint32_t out_len = sl->out_len;
    if (out_len > FIO_SHM_DATA)
        out_len = FIO_SHM_DATA;
    c->out_len = out_len;
    c->v[0] = sl->out[0];
    c->v[1] = sl->out[1];

    if (ret >= 0) {
        uint32_t n1 = out_len < c->out_cap ? out_len : c->out_cap;
        if (c->out && n1)
            memcpy(c->out, sl->data, n1);
        if (c->out2 && out_len > c->out_cap) {
            uint32_t n2 = out_len - c->out_cap;
            if (n2 > c->out2_cap)
                n2 = c->out2_cap;
            memcpy(c->out2, sl->data + c->out_cap, n2);
        }
    }

    uint32_t done = FIO_ST_MAKE(FIO_SLOT_DONE, t);
    atomic_compare_exchange_strong_explicit(&sl->st, &done, FIO_ST_MAKE(FIO_SLOT_FREE, t),   /* keep ticket */
                                            memory_order_release, memory_order_relaxed);

    if (ret < 0) {
        errno = -ret;
        return -1;
    }
    return ret;
}

/* ------------------------------------------------------------------------- */
/* Small marshalling helpers                                                 */
/* ------------------------------------------------------------------------- */

#define NEED(p)  do { if (!(p)) { errno = EFAULT; return -1; } } while (0)

static int too_big(uint64_t bytes)
{
    if (bytes > FIO_SHM_DATA) {
        errno = EMSGSIZE;
        return 1;
    }
    return 0;
}

/* scalars only */
static int simple(uint32_t op, int32_t h, int32_t dev, uint32_t a0, uint32_t a1)
{
    struct call c = { .op = op, .handle = h, .dev = dev, .a = { a0, a1 } };
    return fio_do(&c);
}

/* scalar result in out[0] */
static int get_scalar(uint32_t op, int32_t h, int32_t dev, uint32_t a0, uint32_t *val)
{
    struct call c = { .op = op, .handle = h, .dev = dev, .a = { a0 } };
    int r = fio_do(&c);
    if (r >= 0)
        *val = c.v[0];
    return r;
}

/* array in */
static int put_array(uint32_t op, int32_t h, int32_t dev, uint32_t a0,
                     const void *p, uint64_t bytes)
{
    NEED(p);
    if (too_big(bytes))
        return -1;
    struct call c = { .op = op, .handle = h, .dev = dev, .a = { a0 },
                      .in = p, .in_len = (uint32_t)bytes };
    return fio_do(&c);
}

/* array out */
static int get_array(uint32_t op, int32_t h, int32_t dev, uint32_t a0, uint32_t a1,
                     void *p, uint64_t bytes)
{
    NEED(p);
    if (too_big(bytes))
        return -1;
    struct call c = { .op = op, .handle = h, .dev = dev, .a = { a0, a1 },
                      .out = p, .out_cap = (uint32_t)bytes };
    return fio_do(&c);
}

/* ------------------------------------------------------------------------- */
/* Public API (same signatures as fio.h)                                     */
/* ------------------------------------------------------------------------- */

FIO_APP_HANDLE fio_register(void)
{
    struct call c = { .op = FIO_OP_REGISTER };
    return fio_do(&c);                          /* daemon returns the handle */
}

int fio_deregister(FIO_APP_HANDLE h)
{
    return simple(FIO_OP_DEREGISTER, h, 0, 0, 0);
}

FIO_DEV_HANDLE fio_fiod_register(FIO_APP_HANDLE h, FIO_PORT port, FIO_DEVICE_TYPE dev)
{
    return simple(FIO_OP_FIOD_REGISTER, h, 0, (uint32_t)port, (uint32_t)dev);
}

int fio_fiod_deregister(FIO_APP_HANDLE h, FIO_DEV_HANDLE d)
{
    return simple(FIO_OP_FIOD_DEREGISTER, h, d, 0, 0);
}

int fio_fiod_enable(FIO_APP_HANDLE h, FIO_DEV_HANDLE d)
{
    return simple(FIO_OP_FIOD_ENABLE, h, d, 0, 0);
}

int fio_fiod_disable(FIO_APP_HANDLE h, FIO_DEV_HANDLE d)
{
    return simple(FIO_OP_FIOD_DISABLE, h, d, 0, 0);
}

int fio_query_fiod(FIO_APP_HANDLE h, FIO_PORT port, FIO_DEVICE_TYPE dev)
{
    return simple(FIO_OP_QUERY_FIOD, h, 0, (uint32_t)port, (uint32_t)dev);
}

char *fio_apiver(FIO_APP_HANDLE h, FIO_VERSION which)
{
    static char lkm_version[80] = "";

    if (which == FIO_VERSION_LIBRARY)
        return "Intelight, 2.01, 2.17";
    if (which == FIO_VERSION_LKM) {
        char tmp[sizeof lkm_version];
        struct call c = { .op = FIO_OP_APIVER, .handle = h,
                          .out = tmp, .out_cap = sizeof tmp };
        if (fio_do(&c) >= 0) {
            tmp[sizeof tmp - 1] = '\0';
            memcpy(lkm_version, tmp, sizeof tmp);
            return lkm_version;
        }
    }
    return NULL;
}

/* ---- outputs & reservations -------------------------------------------- */

int fio_fiod_outputs_reservation_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d,
                                     unsigned char *data, unsigned int count)
{
    return put_array(FIO_OP_RESV_SET, h, d, count, data, count);
}

int fio_fiod_outputs_reservation_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                                     unsigned char *data, unsigned int count)
{
    return get_array(FIO_OP_RESV_GET, h, d, (uint32_t)view, count, data, count);
}

int fio_fiod_channel_reservation_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d,
                                     unsigned char *data, unsigned int count)
{
    return put_array(FIO_OP_CHAN_RESV_SET, h, d, count, data, count);
}

int fio_fiod_channel_reservation_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                                     unsigned char *data, unsigned int count)
{
    return get_array(FIO_OP_CHAN_RESV_GET, h, d, (uint32_t)view, count, data, count);
}

int fio_fiod_outputs_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                         unsigned char *plus, unsigned char *minus, unsigned int num)
{
    NEED(plus);
    NEED(minus);
    if (too_big(2ull * num))
        return -1;
    struct call c = { .op = FIO_OP_OUTPUTS_GET, .handle = h, .dev = d,
                      .a = { (uint32_t)view, num },
                      .out = plus,  .out_cap = num,
                      .out2 = minus, .out2_cap = num };
    return fio_do(&c);
}

int fio_fiod_outputs_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d,
                         unsigned char *plus, unsigned char *minus, unsigned int num)
{
    NEED(plus);
    NEED(minus);
    if (too_big(2ull * num))
        return -1;
    struct call c = { .op = FIO_OP_OUTPUTS_SET, .handle = h, .dev = d, .a = { num },
                      .in = plus,  .in_len = num,
                      .in2 = minus, .in2_len = num };
    return fio_do(&c);
}

int fio_fiod_begin_outputs_set(FIO_APP_HANDLE h)
{
    return simple(FIO_OP_TXN_BEGIN, h, 0, 0, 0);
}

int fio_fiod_commit_outputs_set(FIO_APP_HANDLE h)
{
    return simple(FIO_OP_TXN_COMMIT, h, 0, 0, 0);
}

/* ---- channel maps ------------------------------------------------------- */

int fio_fiod_channel_map_count(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view)
{
    return simple(FIO_OP_CHAN_MAP_COUNT, h, d, (uint32_t)view, 0);
}

int fio_fiod_channel_map_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                             FIO_CHANNEL_MAP *map, unsigned int count)
{
    return get_array(FIO_OP_CHAN_MAP_GET, h, d, (uint32_t)view, count, map,
                     (uint64_t)count * sizeof *map);
}

int fio_fiod_channel_map_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d,
                             FIO_CHANNEL_MAP *map, unsigned int count)
{
    return put_array(FIO_OP_CHAN_MAP_SET, h, d, count, map, (uint64_t)count * sizeof *map);
}

/* ---- inputs ------------------------------------------------------------- */

int fio_fiod_inputs_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_INPUTS_TYPE type,
                        unsigned char *data, unsigned int num)
{
    return get_array(FIO_OP_INPUTS_GET, h, d, (uint32_t)type, num, data, num);
}

/* ---- device specific scalars -------------------------------------------- */

int fio_fiod_mmu_flash_bit_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                               FIO_MMU_FLASH_BIT *fb)
{
    uint32_t v;
    NEED(fb);
    int r = get_scalar(FIO_OP_MMU_FLASH_GET, h, d, (uint32_t)view, &v);
    if (r >= 0)
        *fb = (FIO_MMU_FLASH_BIT)v;
    return r;
}

int fio_fiod_mmu_flash_bit_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_MMU_FLASH_BIT fb)
{
    return simple(FIO_OP_MMU_FLASH_SET, h, d, (uint32_t)fb, 0);
}

int fio_fiod_ts_fault_monitor_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                                  FIO_TS_FM_STATE *fms)
{
    uint32_t v;
    NEED(fms);
    int r = get_scalar(FIO_OP_TS_FMS_GET, h, d, (uint32_t)view, &v);
    if (r >= 0)
        *fms = (FIO_TS_FM_STATE)v;
    return r;
}

int fio_fiod_ts_fault_monitor_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_TS_FM_STATE fms)
{
    return simple(FIO_OP_TS_FMS_SET, h, d, (uint32_t)fms, 0);
}

int fio_fiod_ts1_volt_monitor_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                                  FIO_TS1_VM_STATE *vms)
{
    uint32_t v;
    NEED(vms);
    int r = get_scalar(FIO_OP_TS1_VM_GET, h, d, (uint32_t)view, &v);
    if (r >= 0)
        *vms = (FIO_TS1_VM_STATE)v;
    return r;
}

int fio_fiod_ts1_volt_monitor_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_TS1_VM_STATE vms)
{
    return simple(FIO_OP_TS1_VM_SET, h, d, (uint32_t)vms, 0);
}

#ifdef TS2_PORT1_STATE
/* State of the TS2 port 1 disable pin (DCD on the SDLC port). */
int fio_ts2_port1_state(FIO_APP_HANDLE h, FIO_PORT port, FIO_TS2_PORT1_STATE *state)
{
    uint32_t v = 0;
    NEED(state);
    int r = get_scalar(FIO_OP_TS2_PORT1_STATE, h, 0, (uint32_t)port, &v);
    if (r >= 0)
        *state = (FIO_TS2_PORT1_STATE)v;
    return r;
}
#endif

int fio_fiod_cmu_config_change_count(FIO_APP_HANDLE h, FIO_DEV_HANDLE d)
{
    return simple(FIO_OP_CMU_CFG_COUNT, h, d, 0, 0);
}

int fio_fiod_cmu_dark_channel_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                                  FIO_CMU_DC_MASK *mask)
{
    uint32_t v;
    NEED(mask);
    int r = get_scalar(FIO_OP_CMU_DC_GET, h, d, (uint32_t)view, &v);
    if (r >= 0)
        *mask = (FIO_CMU_DC_MASK)v;
    return r;
}

int fio_fiod_cmu_dark_channel_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_CMU_DC_MASK mask)
{
    return simple(FIO_OP_CMU_DC_SET, h, d, (uint32_t)mask, 0);
}

int fio_fiod_cmu_fault_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                           FIO_CMU_FSA *fsa)
{
    uint32_t v;
    NEED(fsa);
    int r = get_scalar(FIO_OP_CMU_FSA_GET, h, d, (uint32_t)view, &v);
    if (r >= 0)
        *fsa = (FIO_CMU_FSA)v;
    return r;
}

int fio_fiod_cmu_fault_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_CMU_FSA fsa)
{
    return simple(FIO_OP_CMU_FSA_SET, h, d, (uint32_t)fsa, 0);
}

/* ---- status, schedules, filters ----------------------------------------- */

int fio_fiod_status_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_FIOD_STATUS *status)
{
    return get_array(FIO_OP_STATUS_GET, h, d, 0, 0, status, sizeof *status);
}

int fio_fiod_status_reset(FIO_APP_HANDLE h, FIO_DEV_HANDLE d)
{
    return simple(FIO_OP_STATUS_RESET, h, d, 0, 0);
}

int fio_fiod_frame_schedule_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                                FIO_FRAME_SCHD *schd, unsigned int count)
{
    return get_array(FIO_OP_FRAME_SCHD_GET, h, d, (uint32_t)view, count, schd,
                     (uint64_t)count * sizeof *schd);
}

int fio_fiod_frame_schedule_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d,
                                FIO_FRAME_SCHD *schd, unsigned int count)
{
    return put_array(FIO_OP_FRAME_SCHD_SET, h, d, count, schd, (uint64_t)count * sizeof *schd);
}

int fio_fiod_inputs_filter_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                               FIO_INPUT_FILTER *filt, unsigned int count)
{
    return get_array(FIO_OP_FILTER_GET, h, d, (uint32_t)view, count, filt,
                     (uint64_t)count * sizeof *filt);
}

int fio_fiod_inputs_filter_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d,
                               FIO_INPUT_FILTER *filt, unsigned int count)
{
    return put_array(FIO_OP_FILTER_SET, h, d, count, filt, (uint64_t)count * sizeof *filt);
}

/* ---- frames ------------------------------------------------------------- */

static int frame_read_impl(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, unsigned int rx_frame,
                          unsigned int *seq_number, unsigned char *buf,
                          unsigned int count, unsigned int timeout)
{
    NEED(buf);
    if (count > FIO_SHM_DATA)                   /* frames are <= 1024 bytes anyway */
        count = FIO_SHM_DATA;
    struct call c = { .op = FIO_OP_FRAME_READ, .handle = h, .dev = d,
                      .a = { rx_frame, count, timeout },
                      .out = buf, .out_cap = count, .timeout_ms = timeout };
    int r = fio_do(&c);
    if (r >= 0 && seq_number)
        *seq_number = c.v[0];
    return r;
}

/* nextfio API: no timeout argument.  Returns -1/ETIMEDOUT at once if no response frame has
 * arrived yet, exactly as the driver's wait_event_interruptible_timeout(..., 0) did. */
int fio_fiod_frame_read(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, unsigned int rx_frame,
                        unsigned int *seq_number, unsigned char *buf, unsigned int count)
{
    return frame_read_impl(h, d, rx_frame, seq_number, buf, count, 0);
}

/* EXTENSION (not in fio.h): block up to `timeout_ms` for the response frame.  The daemon parks the
 * request and keeps serving other clients, so this costs no polling. */
int fio_fiod_frame_read_wait(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, unsigned int rx_frame,
                             unsigned int *seq_number, unsigned char *buf,
                             unsigned int count, unsigned int timeout_ms)
{
    return frame_read_impl(h, d, rx_frame, seq_number, buf, count, timeout_ms);
}

int fio_fiod_frame_write(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, unsigned int tx_frame,
                         unsigned char *payload, unsigned int count)
{
    NEED(payload);
    if (too_big(count))
        return -1;
    struct call c = { .op = FIO_OP_FRAME_WRITE, .handle = h, .dev = d,
                      .a = { tx_frame, count }, .in = payload, .in_len = count };
    return fio_do(&c);
}

int fio_fiod_frame_size(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, unsigned int rx_frame,
                        unsigned int *seq_number)
{
    struct call c = { .op = FIO_OP_FRAME_SIZE, .handle = h, .dev = d, .a = { rx_frame } };
    int r = fio_do(&c);
    if (r >= 0 && seq_number)
        *seq_number = c.v[0];
    return r;
}

/* ---- frame notification (delivered by the daemon as FIO_SIGIO) ---------- */

int fio_fiod_frame_notify_register(FIO_APP_HANDLE h, FIO_DEV_HANDLE d,
                                   unsigned int rx_frame, FIO_NOTIFY notify)
{
    return simple(FIO_OP_NOTIFY_REG, h, d, rx_frame, (uint32_t)notify);
}

int fio_fiod_frame_notify_deregister(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, unsigned int rx_frame)
{
    return simple(FIO_OP_NOTIFY_DEREG, h, d, rx_frame, 0);
}

int fio_query_frame_notify_status(FIO_APP_HANDLE h, FIO_NOTIFY_INFO *info)
{
    NEED(info);
    struct call c = { .op = FIO_OP_NOTIFY_QUERY, .handle = h,
                      .out = info, .out_cap = sizeof *info };
    return fio_do(&c);
}

/* ---- time --------------------------------------------------------------- */

int fio_set_local_time_offset(FIO_APP_HANDLE h, const int *tzsec_offset)
{
    NEED(tzsec_offset);
    return simple(FIO_OP_SET_TIME_OFFSET, h, 0, (uint32_t)(int32_t)*tzsec_offset, 0);
}

/* ---- input transitions -------------------------------------------------- */

int fio_fiod_inputs_trans_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_VIEW view,
                              unsigned char *data, unsigned int count)
{
    return get_array(FIO_OP_TRANS_GET, h, d, (uint32_t)view, count, data, count);
}

int fio_fiod_inputs_trans_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d,
                              unsigned char *data, unsigned int count)
{
    return put_array(FIO_OP_TRANS_SET, h, d, count, data, count);
}

/* Returns the number of entries read.  `count` is clamped to what fits in a
 * slot; the remainder stays queued in the daemon for the next call. */
int fio_fiod_inputs_trans_read(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_TRANS_STATUS *status,
                               FIO_TRANS_BUFFER *buf, unsigned int count)
{
    NEED(status);
    NEED(buf);
    if (count == 0) {
        errno = EINVAL;
        return -1;
    }
    unsigned int max = FIO_SHM_DATA / sizeof *buf;
    if (count > max)
        count = max;
    struct call c = { .op = FIO_OP_TRANS_READ, .handle = h, .dev = d, .a = { count },
                      .out = buf, .out_cap = count * (uint32_t)sizeof *buf };
    int r = fio_do(&c);
    if (r >= 0)
        *status = (FIO_TRANS_STATUS)c.v[0];
    return r;
}

/* ---- watchdog ----------------------------------------------------------- */

int fio_fiod_wd_register(FIO_APP_HANDLE h, FIO_DEV_HANDLE d)
{
    return simple(FIO_OP_WD_REG, h, d, 0, 0);
}

int fio_fiod_wd_deregister(FIO_APP_HANDLE h, FIO_DEV_HANDLE d)
{
    return simple(FIO_OP_WD_DEREG, h, d, 0, 0);
}

int fio_fiod_wd_reservation_get(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, unsigned int *output)
{
    uint32_t v;
    NEED(output);
    int r = get_scalar(FIO_OP_WD_RES_GET, h, d, 0, &v);
    if (r >= 0)
        *output = v;
    return r;
}

int fio_fiod_wd_reservation_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, unsigned int output)
{
    return simple(FIO_OP_WD_RES_SET, h, d, output, 0);
}

#ifdef NEW_WATCHDOG
/* Watchdog toggle rate (needs a watchdog reservation and a health-monitor timeout). */
int fio_fiod_wd_rate_set(FIO_APP_HANDLE h, FIO_DEV_HANDLE d, FIO_HZ rate)
{
    return simple(FIO_OP_WD_RATE_SET, h, d, (uint32_t)rate, 0);
}
#endif

int fio_fiod_wd_heartbeat(FIO_APP_HANDLE h, FIO_DEV_HANDLE d)
{
    return simple(FIO_OP_WD_HB, h, d, 0, 0);
}

/* ---- health monitor ----------------------------------------------------- */

int fio_hm_register(FIO_APP_HANDLE h, unsigned int timeout)
{
    return simple(FIO_OP_HM_REG, h, 0, timeout, 0);
}

int fio_hm_deregister(FIO_APP_HANDLE h)
{
    return simple(FIO_OP_HM_DEREG, h, 0, 0, 0);
}

int fio_hm_heartbeat(FIO_APP_HANDLE h)
{
    return simple(FIO_OP_HM_HB, h, 0, 0, 0);
}

int fio_hm_fault_reset(FIO_APP_HANDLE h)
{
    return simple(FIO_OP_HM_RESET, h, 0, 0, 0);
}
