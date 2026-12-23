/*
 * fio_shm_server.h - daemon-side half of the shared-memory transport.
 *
 * Typical fioman main loop:
 *
 *     struct fio_shm *shm = fio_srv_open();
 *     for (;;) {
 *         struct fio_srv_req r;
 *         if (fio_srv_next(shm, &r, 10)) {
 *             struct fio_slot *s = r.slot;
 *             ... validate s->op / s->handle / s->dev / s->in_len / s->arg[] ...
 *             ... run the operation, filling s->data / s->out[] ...
 *             fio_srv_complete(&r, ret, out_len);      // now, or park r and do it later
 *         }
 *         ... complete parked requests whose data has arrived or timed out ...
 *         fio_srv_sweep(shm);                          // about once a second
 *     }
 */
#ifndef FIO_SHM_SERVER_H
#define FIO_SHM_SERVER_H

#include "fio_shm.h"

struct fio_srv_req {
    struct fio_slot *slot;
    uint32_t         word;      /* FIO_ST_MAKE(BUSY, ticket): identifies this call */
};

/* Create (or re-initialise in place) the segment and mark it ready.
 * Returns NULL with errno set on failure (EEXIST: another daemon is running). */
struct fio_shm *fio_srv_open(void);

/* Wait up to timeout_ms (-1 = forever) for a request.  1 = *req filled and the
 * slot is now BUSY (daemon-owned); 0 = timed out. */
int fio_srv_next(struct fio_shm *shm, struct fio_srv_req *req, int timeout_ms);

/* Same, with a nanosecond timeout (-1 = forever, 0 = poll). */
int fio_srv_next_ns(struct fio_shm *shm, struct fio_srv_req *req, int64_t timeout_ns);

/* Finish a call.  Set slot->data / slot->out[] first.  After this call the
 * slot belongs to the client again: do not touch it. */
void fio_srv_complete(struct fio_srv_req *req, int32_t ret, uint32_t out_len);

/* Free slots left behind by dead clients.  Call about once a second.
 * Returns the number freed. */
int fio_srv_sweep(struct fio_shm *shm);

/* True if the process still exists.  `start` is optional (0 = pid only); when given it must come from
 * fio_shm_proc_start() called by the daemon itself, not from shared memory, so pid reuse is detected. */
int fio_srv_pid_alive(pid_t pid, uint64_t start);

#endif
