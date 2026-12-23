/*
 * fioman_main.c - the fioman daemon: one thread, one event loop.
 *
 *   shm requests ----+
 *   "kernel" timers -+--> loop --> fioman logic (unchanged driver code)
 *   deferred work ---+
 *   parked reads ----+
 *
 * Because everything runs on this one thread, the driver's locks are no-ops
 * (see compat/kcompat.h) and its timer callbacks can never race a request.
 *
 * Usage: fioman [-r PRIO]     -r: SCHED_FIFO priority + mlockall (needs privilege)
 * Env:   FIOMAN_SDLC=mock     loopback FIOD instead of the serial device
 *        FIOMAN_SDLC_DEV=fmt  serial device path format, default "/dev/sp%ds"
 *        FIOMAN_DEBUG=1       enable the driver's printk output
 *        FIOMAN_GPIO=...      fault-monitor GPIO: none | mock | (default) real lines, see gpio_user.c
 */
#define _GNU_SOURCE
#include <kcompat.h>
#include <sched.h>
#include <sys/mman.h>

#include "fioman.h"
#include "fio_shm_server.h"
#include "fioman_shm.h"
#include "fioman_gpio.h"

static volatile sig_atomic_t g_stop;
static void on_term(int sig) { (void)sig; g_stop = 1; }

#define HOUSEKEEPING_NS (1000000000LL)

int main(int argc, char **argv)
{
    int rt_prio = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-r") && i + 1 < argc) {
            rt_prio = atoi(argv[++i]);
        } else {
            fprintf(stderr, "usage: %s [-r PRIO]\n", argv[0]);
            return 2;
        }
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_term;                 /* no SA_RESTART: interrupts the wait */
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    if (rt_prio > 0) {
        struct sched_param sp = { .sched_priority = rt_prio };
        if (sched_setscheduler(0, SCHED_FIFO, &sp) < 0)
            perror("fioman: sched_setscheduler");
        if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0)
            perror("fioman: mlockall");
    }

    struct fio_shm *shm = fio_srv_open();
    if (!shm) {
        if (errno == EEXIST)
            fprintf(stderr, "fioman: another fioman is already running (%s is locked); "
                            "stop it first\n", FIO_SHM_NAME);
        else if (errno == ENOSYS || errno == EINVAL)
            fprintf(stderr, "fioman: this libc does not support process-shared semaphores "
                            "(needed for shared memory): %s\n", strerror(errno));
        else
            perror("fioman: cannot create shared memory");
        return 1;
    }

    fioman_gpio_init();                      /* fio_probe(): fault-monitor GPIO (TS2-1 controllers only) */
    fioman_init();                           /* the reference driver's init: fiomsg_init() etc. */
    fioshm_init(shm);
    fprintf(stderr, "fioman: serving %s (%d slots), sdlc=%s\n", FIO_SHM_NAME, FIO_SHM_NSLOTS,
            getenv("FIOMAN_SDLC") ? getenv("FIOMAN_SDLC") : "device");

    int64_t last_housekeeping = kc_now_ns();

    while (!g_stop) {
        int64_t now = kc_now_ns();
        int64_t wake = now + HOUSEKEEPING_NS;
        int64_t t = kc_next_timer_ns();
        if (t >= 0 && t < wake)
            wake = t;
        t = fioshm_next_deadline_ns();
        if (t >= 0 && t < wake)
            wake = t;
        if (wake < now)
            wake = now;

        struct fio_srv_req req;
        if (fio_srv_next_ns(shm, &req, wake - now)) {
            fioshm_handle(&req);
            for (int i = 0; i < 64 && fio_srv_next_ns(shm, &req, 0); i++)   /* drain a batch */
                fioshm_handle(&req);
        }

        kc_run_timers();                     /* SDLC tx/rx scheduling, health monitor */
        kc_run_work();
        fioshm_service();                    /* complete parked reads whose frame arrived */

        now = kc_now_ns();
        if (now - last_housekeeping >= HOUSEKEEPING_NS) {
            fio_srv_sweep(shm);              /* slots left by dead clients */
            fioshm_sweep();                  /* sessions of dead clients */
            last_housekeeping = now;
        }
    }

    fprintf(stderr, "fioman: shutting down\n");
    atomic_store(&shm->ready, 0);            /* clients fail fast with ENOTCONN */
    fioshm_shutdown();
    fioman_exit();
    fioman_gpio_exit();
    return 0;
}
