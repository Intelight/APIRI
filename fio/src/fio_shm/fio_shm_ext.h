/* fio_shm_ext.h - functions this library offers beyond the FIO API in fio.h. */
#ifndef FIO_SHM_EXT_H
#define FIO_SHM_EXT_H

#include "fioapi.h"

/* Like fio_fiod_frame_read(), but waits up to timeout_ms for the response frame instead of failing
 * with ETIMEDOUT at once (the nextfio fio_fiod_frame_read() has no timeout argument).  The daemon
 * parks the request, so other clients are not held up and nothing polls. */
extern int fio_fiod_frame_read_wait(FIO_APP_HANDLE fh, FIO_DEV_HANDLE dh, unsigned int rx_frame,
                                    unsigned int *seq_number, unsigned char *buf,
                                    unsigned int count, unsigned int timeout_ms);

#endif
