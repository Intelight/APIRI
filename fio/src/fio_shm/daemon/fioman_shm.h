/* fioman_shm.h - shared-memory front end for the user-space fioman daemon. */
#ifndef FIOMAN_SHM_H
#define FIOMAN_SHM_H

#include <stdint.h>
#include "fio_shm_server.h"

/* Call once after fioman_init(). */
void fioshm_init(struct fio_shm *shm);

/* Process one request picked up by fio_srv_next(); completes it now, or parks it. */
void fioshm_handle(struct fio_srv_req *sr);

/* Re-run parked blocking reads after timers/work ran; time out expired ones. */
void fioshm_service(void);

/* Absolute CLOCK_MONOTONIC ns of the earliest parked-read deadline, or -1. */
int64_t fioshm_next_deadline_ns(void);

/* Release sessions whose client process has died.  Call about once a second. */
int fioshm_sweep(void);

/* Close every session (daemon shutdown). */
void fioshm_shutdown(void);

int fioshm_session_count(void);

#endif
