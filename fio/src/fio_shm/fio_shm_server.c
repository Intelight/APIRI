#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>

#include "fio_shm_server.h"

int fio_srv_pid_alive(pid_t pid, uint64_t start)
{
    if (pid <= 0)
        return 0;
    if (kill(pid, 0) < 0 && errno == ESRCH)
        return 0;
    if (start) {
        /* `start` must have been read by the DAEMON (fio_shm_proc_start) when the client registered,
         * never taken from shared memory: a process reading its own /proc/<pid>/stat can disagree
         * with another process reading it (qemu-user synthesises the self view, and a forked child
         * there reports its parent's start time).  Same reader on both sides makes that irrelevant. */
        uint64_t now = fio_shm_proc_start(pid);
        if (now && now != start)
            return 0;                   /* pid was reused by another process */
    }
    return 1;
}

struct fio_shm *fio_srv_open(void)
{
    int fd = shm_open(FIO_SHM_NAME, O_CREAT | O_RDWR, 0660);
    if (fd < 0)
        return NULL;
    /* One daemon per segment, whatever version it is.  The lock lives as long as this fd stays
     * open (the daemon's lifetime) and vanishes when the process dies.  Without it, a new fioman
     * whose format version differs from a LIVE one would take the "reinitialise" path below and
     * wipe the segment under the running daemon. */
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        int e = (errno == EWOULDBLOCK) ? EEXIST : errno;
        close(fd);
        errno = e;
        return NULL;
    }
    fchmod(fd, 0660);                   /* independent of umask; chown the group as needed */

    struct stat st;
    if (fstat(fd, &st) < 0 ||
        ((size_t)st.st_size != sizeof(struct fio_shm) &&
         ftruncate(fd, sizeof(struct fio_shm)) < 0)) {
        int e = errno;
        close(fd);
        errno = e;
        return NULL;
    }
    void *m = mmap(NULL, sizeof(struct fio_shm), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    int e = errno;
    if (m == MAP_FAILED) {
        close(fd);
        errno = e;
        return NULL;
    }                                   /* fd deliberately stays open: it holds the lock */
    struct fio_shm *shm = m;

    int reuse = atomic_load(&shm->magic) == FIO_SHM_MAGIC && shm->abi == FIO_SHM_ABI &&
                shm->struct_size == sizeof *shm && shm->nslots == FIO_SHM_NSLOTS &&
                shm->data_size == FIO_SHM_DATA;

    if (reuse) {
        pid_t old = atomic_load(&shm->daemon_pid);
        if (old > 0 && old != getpid() && fio_srv_pid_alive(old, 0)) {
            munmap(m, sizeof *shm);
            errno = EEXIST;
            return NULL;
        }
        /* Restart in place so clients that already mapped the segment keep working. */
        atomic_store(&shm->ready, 0);
        atomic_fetch_add(&shm->daemon_gen, 1);
        while (sem_trywait(&shm->req_sem) == 0)
            ;
        for (int i = 0; i < FIO_SHM_NSLOTS; i++) {
            while (sem_trywait(&shm->slot[i].done) == 0)
                ;
            /* bump the ticket so any call still in flight from the old daemon can never match */
            uint32_t old = atomic_load(&shm->slot[i].st);
            atomic_store(&shm->slot[i].st, FIO_ST_MAKE(FIO_SLOT_FREE, FIO_ST_TICKET(old) + 1));
        }
    } else {
        memset(shm, 0, sizeof *shm);
        /* The transport needs process-shared semaphores.  Some libcs (uClibc without NPTL, for one) fail
         * this call: say so now, rather than run with semaphores that never wake anybody. */
        int sem_ok = sem_init(&shm->req_sem, 1, 0) == 0;
        for (int i = 0; sem_ok && i < FIO_SHM_NSLOTS; i++)
            sem_ok = sem_init(&shm->slot[i].done, 1, 0) == 0;
        if (!sem_ok) {
            int e = errno ? errno : ENOSYS;
            munmap(m, sizeof *shm);
            close(fd);
            errno = e;
            return NULL;
        }
        shm->abi         = FIO_SHM_ABI;
        shm->struct_size = sizeof *shm;
        shm->nslots      = FIO_SHM_NSLOTS;
        shm->data_size   = FIO_SHM_DATA;
        atomic_store(&shm->daemon_gen, 1);
        atomic_store(&shm->magic, FIO_SHM_MAGIC);       /* clients attach only after this */
    }

    atomic_store(&shm->daemon_pid, getpid());
    atomic_store(&shm->daemon_sleeping, 0);
    atomic_store_explicit(&shm->ready, 1, memory_order_release);
    return shm;
}

static int take_one(struct fio_shm *shm, struct fio_srv_req *req)
{
    static uint32_t cursor;             /* rotate the start point for fairness */

    for (uint32_t k = 0; k < FIO_SHM_NSLOTS; k++) {
        uint32_t i = (cursor + k) % FIO_SHM_NSLOTS;
        struct fio_slot *sl = &shm->slot[i];
        uint32_t w = atomic_load_explicit(&sl->st, memory_order_acquire);
        if (FIO_ST_STATE(w) != FIO_SLOT_REQ)
            continue;
        uint32_t busy = FIO_ST_MAKE(FIO_SLOT_BUSY, FIO_ST_TICKET(w));
        if (atomic_compare_exchange_strong_explicit(&sl->st, &w, busy,
                memory_order_acquire, memory_order_relaxed)) {
            cursor    = i + 1;
            req->slot = sl;
            req->word = busy;
            return 1;
        }
    }
    return 0;
}

int fio_srv_next_ns(struct fio_shm *shm, struct fio_srv_req *req, int64_t timeout_ns)
{
    struct timespec ts;
    if (timeout_ns >= 0) {
        clock_gettime(CLOCK_REALTIME, &ts);
        int64_t ns = ts.tv_nsec + timeout_ns % 1000000000LL;
        ts.tv_sec += timeout_ns / 1000000000LL + ns / 1000000000LL;
        ts.tv_nsec = ns % 1000000000LL;
    }

    if (take_one(shm, req))
        return 1;
    if (timeout_ns == 0)
        return 0;

    for (;;) {
        /* Announce we are about to sleep, then look once more.  A client that
         * published after our scan will see the flag and post req_sem; one that
         * published before will be seen by the rescan. (both seq_cst) */
        atomic_store_explicit(&shm->daemon_sleeping, 1, memory_order_seq_cst);
        if (take_one(shm, req)) {
            atomic_store_explicit(&shm->daemon_sleeping, 0, memory_order_seq_cst);
            return 1;
        }

        int r = (timeout_ns >= 0) ? sem_timedwait(&shm->req_sem, &ts)
                                  : sem_wait(&shm->req_sem);
        int err = errno;
        atomic_store_explicit(&shm->daemon_sleeping, 0, memory_order_seq_cst);

        if (take_one(shm, req))
            return 1;
        if (r < 0 && (err == ETIMEDOUT || err == EINTR))
            return 0;                           /* EINTR: let the caller run signal-driven work */
        /* woken by a stale/coalesced post: scan again */
    }
}

int fio_srv_next(struct fio_shm *shm, struct fio_srv_req *req, int timeout_ms)
{
    return fio_srv_next_ns(shm, req, timeout_ms < 0 ? -1 : (int64_t)timeout_ms * 1000000LL);
}

void fio_srv_complete(struct fio_srv_req *req, int32_t ret, uint32_t out_len)
{
    struct fio_slot *sl = req->slot;
    uint32_t busy = req->word;
    uint32_t t = FIO_ST_TICKET(busy);

    if (out_len > FIO_SHM_DATA)
        out_len = FIO_SHM_DATA;
    sl->ret     = ret;
    sl->out_len = out_len;

    if (atomic_compare_exchange_strong_explicit(&sl->st, &busy, FIO_ST_MAKE(FIO_SLOT_DONE, t),
            memory_order_seq_cst, memory_order_relaxed)) {
        sem_post(&sl->done);
        return;
    }
    /* The client gave up (timeout / daemon looked dead): nobody will read the
     * result, so the slot is ours to free.  If the slot was reset by a restart
     * this CAS simply fails. */
    uint32_t ab = FIO_ST_MAKE(FIO_SLOT_ABANDONED, t);
    atomic_compare_exchange_strong_explicit(&sl->st, &ab, FIO_ST_MAKE(FIO_SLOT_FREE, t),
                                            memory_order_release, memory_order_relaxed);
}

int fio_srv_sweep(struct fio_shm *shm)
{
    static uint32_t seen[FIO_SHM_NSLOTS];       /* word observed at the previous sweep */
    int freed = 0;

    for (int i = 0; i < FIO_SHM_NSLOTS; i++) {
        struct fio_slot *sl = &shm->slot[i];
        uint32_t w = atomic_load_explicit(&sl->st, memory_order_acquire);
        uint32_t s = FIO_ST_STATE(w);

        /* Only states a live client leaves almost immediately.  Require the same
         * word at two consecutive sweeps so a slot that was just claimed (and
         * still carries the previous user's pid) is never taken. */
        if ((s != FIO_SLOT_CLAIMED && s != FIO_SLOT_DONE) || seen[i] != w) {
            seen[i] = (s == FIO_SLOT_CLAIMED || s == FIO_SLOT_DONE) ? w : 0;
            continue;
        }
        /* pid only: a wrong "dead" verdict would free a slot a live client is about to read,
         * which is far worse than the (very rare, pid-reuse) leak of a slot */
        if (!fio_srv_pid_alive(sl->client_pid, 0) &&
            atomic_compare_exchange_strong_explicit(&sl->st, &w, FIO_ST_MAKE(FIO_SLOT_FREE, FIO_ST_TICKET(w)),
                memory_order_acq_rel, memory_order_relaxed)) {
            seen[i] = 0;
            freed++;
        }
    }
    return freed;
}
