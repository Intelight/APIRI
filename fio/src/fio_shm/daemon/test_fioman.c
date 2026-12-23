/*
 * test_fioman.c - end-to-end test of the user-space fioman daemon.
 *
 * Starts ./fioman with the mock SDLC device and drives it through the shm client
 * library, so the REAL reference handlers (fioman.c / fiomsg.c / fioframe.c) run.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>

#include "fio.h"
#include "fio_shm.h"
#include "fio_shm_ext.h"
#include "fio_shm_ext.h"

static int fails, checks;
#define CHECK(cond) do { checks++; if (!(cond)) { fails++; \
    printf("  FAIL line %d: %s (errno=%d %s)\n", __LINE__, #cond, errno, strerror(errno)); } } while (0)

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static pid_t start_daemon_env(const char *logfile, const char *extra_env)
{
    pid_t p = fork();
    if (p == 0) {
        setenv("FIOMAN_SDLC", "mock", 1);
        setenv("FIOMAN_DEBUG", "1", 1);
        setenv("FIOMAN_SDLC_MOCK_SILENT", "3", 1);      /* nothing ever answers on SP3: a frame that never arrives */
        setenv("FIOMAN_GPIO", "none", 1);                 /* no real GPIO in a test environment */
        if (extra_env) {                                  /* NAME=value[;NAME=value...] */
            char *copy = strdup(extra_env), *save = NULL;
            for (char *tok = strtok_r(copy, ";", &save); tok; tok = strtok_r(NULL, ";", &save)) {
                char *eq = strchr(tok, '=');
                if (eq) { *eq = 0; setenv(tok, eq + 1, 1); }
            }
            free(copy);
        }
        int lfd = open(logfile, O_WRONLY | O_CREAT | O_APPEND, 0644);      /* daemon's stderr -> log */
        if (lfd >= 0) dup2(lfd, 2);
        /* FIOMAN_LAUNCH lets a cross-build test start the daemon through an emulator */
        const char *launch = getenv("FIOMAN_LAUNCH");
        execl("/bin/sh", "sh", "-c", launch ? launch : "exec ./fioman", (char *)NULL);
        _exit(127);
    }
    return p;
}

static pid_t start_daemon(const char *logfile) { return start_daemon_env(logfile, NULL); }

/* A 332 on SP3, which the mock leaves silent: its response frames never arrive.  (Dropping a single
 * reply on a working port is not a good model: on an in-order line it shifts every later poll.) */
static FIO_DEV_HANDLE silent_dev(FIO_APP_HANDLE h)
{
    FIO_DEV_HANDLE d = fio_fiod_register(h, FIO_PORT_SP3, FIO332);
    if (d >= 0) fio_fiod_enable(h, d);
    return d;
}

static FIO_APP_HANDLE register_retry(void)
{
    for (int i = 0; i < 300; i++) {
        FIO_APP_HANDLE h = fio_register();
        if (h >= 0) return h;
        usleep(10000);
    }
    return -1;
}

static int slots_in_use(void)
{
    int fd = shm_open(FIO_SHM_NAME, O_RDWR, 0);
    if (fd < 0) return -1;
    struct fio_shm *m = mmap(NULL, sizeof *m, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED) return -1;
    int n = 0;
    for (int i = 0; i < FIO_SHM_NSLOTS; i++)
        if (FIO_ST_STATE(atomic_load(&m->slot[i].st)) != FIO_SLOT_FREE) n++;
    munmap(m, sizeof *m);
    return n;
}

static int log_count(const char *file, const char *needle)
{
    FILE *f = fopen(file, "r");
    if (!f) return 0;
    char line[512];
    int n = 0;
    while (fgets(line, sizeof line, f))
        if (strstr(line, needle)) n++;
    fclose(f);
    return n;
}

static volatile sig_atomic_t sigio_count;
static void on_sigio(int s) { (void)s; sigio_count++; }

/* ---- stress ---- */
static _Atomic int stress_errors;
static FIO_PORT g_port = FIO_PORT_SP5;
static void *stress_thread(void *arg)
{
    (void)arg;
    FIO_APP_HANDLE h = fio_register();
    FIO_DEV_HANDLE d = fio_fiod_register(h, g_port, FIO332);
    if (h < 0 || d < 0) { stress_errors++; return NULL; }
    for (int i = 0; i < 2000; i++) {
        unsigned seq;
        FIO_FIOD_STATUS st;
        unsigned char in[8];
        if (fio_fiod_inputs_get(h, d, FIO_INPUTS_RAW, in, sizeof in) != 0) stress_errors++;
        if (i % 8 == 0 && fio_fiod_status_get(h, d, &st) != 0) stress_errors++;
        if (i % 4 == 0 && fio_fiod_frame_size(h, d, 177, &seq) < 0) stress_errors++;
    }
    fio_fiod_deregister(h, d);
    fio_deregister(h);
    return NULL;
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *log = "/tmp/fioman_test.log";
    unlink(log);
    unlink("/dev/shm/fioapi");

    pid_t dpid = start_daemon(log);
    FIO_APP_HANDLE h = register_retry();
    printf("[1] session\n");
    CHECK(h >= 0);

    printf("[2] reference validation is intact (real fioman_ioctl range checks)\n");
    CHECK(strcmp(fio_apiver(h, FIO_VERSION_LIBRARY), "Intelight, 2.01, 2.17") == 0);
    CHECK(fio_fiod_register(h, (FIO_PORT)7, FIO332) == -1 && errno == EINVAL);
    CHECK(fio_fiod_register(h, FIO_PORT_SP5, (FIO_DEVICE_TYPE)99) == -1 && errno == EINVAL);
    CHECK(fio_fiod_enable(h, 12345) == -1);                         /* unknown dev handle */

    printf("[3] register + enable a 332 on SP5; mock device answers frames\n");
    FIO_DEV_HANDLE d = fio_fiod_register(h, FIO_PORT_SP5, FIO332);
    CHECK(d >= 0);
    CHECK(fio_query_fiod(h, FIO_PORT_SP5, FIO332) >= 0);
    CHECK(fio_fiod_enable(h, d) == 0);

    unsigned seq = 0, seq2 = 0;
    unsigned char buf[64];
    int rx = 0, n = -1;
    static const int cand[] = { 177, 179, 180, 181, 129, 131, 183, 188 };
    for (unsigned i = 0; i < sizeof cand / sizeof *cand && n < 0; i++) {
        uint64_t t0 = now_ms();
        n = fio_fiod_frame_read_wait(h, d, cand[i], &seq, buf, sizeof buf, 1500);
        if (n >= 0) { rx = cand[i]; printf("  frame %d read: %d bytes after %llu ms, seq %u\n",
                                           rx, n, (unsigned long long)(now_ms() - t0), seq); }
    }
    CHECK(n > 0);
    CHECK(rx != 0 && buf[0] == rx);                                  /* payload starts at frame_no */
    if (n > 1) CHECK(buf[1] == 0x43);                                /* mock pattern 0x40 + 3 */
    usleep(300000);
    CHECK(fio_fiod_frame_read_wait(h, d, rx, &seq2, buf, sizeof buf, 1500) > 0);
    CHECK(seq2 > seq);                                               /* sequence number advances */
    printf("  seq advanced %u -> %u\n", seq, seq2);

    FIO_FIOD_STATUS st;
    CHECK(fio_fiod_status_get(h, d, &st) == 0);
    CHECK(st.comm_enabled);
    printf("  status: success_rx=%u error_rx=%u\n", st.success_rx, st.error_rx);

    printf("[4] timeout of a frame that never arrives (deferred in the daemon)\n");
    {
        FIO_DEV_HANDLE ds = silent_dev(h);                       /* SP3: silent bus */
        CHECK(ds >= 0);
        uint64_t t0 = now_ms();
        int r = fio_fiod_frame_read_wait(h, ds, 177, &seq, buf, sizeof buf, 200);
        uint64_t dt = now_ms() - t0;
        printf("  rx 177 on a silent port: ret=%d errno=%d after %llu ms\n", r, errno, (unsigned long long)dt);
        CHECK(r == -1 && errno == ETIMEDOUT);
        CHECK(dt >= 190 && dt < 600);
        t0 = now_ms();                                   /* the nextfio API has no timeout: fails at once */
        r = fio_fiod_frame_read(h, ds, 177, &seq, buf, sizeof buf);
        CHECK(r == -1 && errno == ETIMEDOUT && now_ms() - t0 < 50);
        CHECK(fio_fiod_frame_read(h, d, 195, &seq, buf, sizeof buf) == -1 && errno == EINVAL);  /* not a 332 frame */
        CHECK(fio_fiod_deregister(h, ds) == 0);
    }

    printf("[5] outputs round trip through the real reservation logic\n");
    {
        unsigned char res[8], plus[8], minus[8], gp[8], gm[8];
        memset(res, 0xFF, sizeof res);
        for (int i = 0; i < 8; i++) { plus[i] = 0x11 * (i + 1); minus[i] = (unsigned char)~plus[i]; }
        int r1 = fio_fiod_outputs_reservation_set(h, d, res, sizeof res);
        int r2 = fio_fiod_outputs_set(h, d, plus, minus, sizeof plus);
        int r3 = fio_fiod_outputs_get(h, d, FIO_VIEW_APP, gp, gm, sizeof gp);
        printf("  reserve=%d set=%d get=%d\n", r1, r2, r3);
        CHECK(r1 >= 0 && r2 >= 0 && r3 >= 0);
        if (r1 >= 0 && r2 >= 0 && r3 >= 0)
            CHECK(memcmp(plus, gp, 8) == 0 && memcmp(minus, gm, 8) == 0);
    }

    printf("[6] frame notification: FIO_SIGIO from the daemon to the registering thread\n");
    {
        struct sigaction sa; memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_sigio;
        /* An application written for the kernel driver (fioapi_test does exactly this) hard-codes 36 = the
         * kernel's SIGRTMIN (32) + 4.  Do not use the FIO_SIGIO macro here: in user space it is libc's
         * SIGRTMIN + 4 (38 on glibc), which is not what such an application listens for. */
        sigaction(36, &sa, NULL);
        CHECK(fio_fiod_frame_notify_register(h, d, rx, FIO_NOTIFY_ALWAYS) == 0);
        uint64_t t0 = now_ms();
        while (sigio_count == 0 && now_ms() - t0 < 2000) usleep(5000);
        printf("  signals received: %d\n", (int)sigio_count);
        CHECK(sigio_count > 0);
        FIO_NOTIFY_INFO ni;
        memset(&ni, 0, sizeof ni);
        int q = fio_query_frame_notify_status(h, &ni);
        printf("  query_notify: ret=%d rx_frame=%u status=%d\n", q, ni.rx_frame, (int)ni.status);
        CHECK(q >= 0 && ni.rx_frame == (unsigned)rx);
        CHECK(fio_fiod_frame_notify_deregister(h, d, rx) == 0);
    }

    printf("[7] a handle is only valid in the process that registered it\n");
    {
        pid_t c = fork();
        if (c == 0) {
            int r = fio_fiod_status_get(h, d, &st);
            _exit(r == -1 && errno == EBADF ? 0 : 1);
        }
        int status; waitpid(c, &status, 0);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
        CHECK(fio_fiod_status_get((FIO_APP_HANDLE)(h ^ 0x100), d, &st) == -1 && errno == EBADF);
    }

    printf("[8] dead clients: sessions and parked reads are cleaned up\n");
    {
        int before = log_count(log, "closed");
        pid_t c = fork();
        if (c == 0) {
            FIO_APP_HANDLE hh = fio_register();
            FIO_DEV_HANDLE dd = silent_dev(hh);
            unsigned s; unsigned char b[16];
            fio_fiod_frame_read_wait(hh, dd, 177, &s, b, sizeof b, 20000);   /* never answered: parks in the daemon */
            _exit(0);
        }
        int parked = 0;                                  /* wait for it to park (slow on emulated targets) */
        for (int i = 0; i < 500 && (parked = slots_in_use()) != 1; i++) usleep(10000);
        printf("  slots in use while client is parked: %d\n", parked);
        CHECK(parked == 1);                              /* really parked, not rejected */
        kill(c, SIGKILL); waitpid(c, NULL, 0);
        sleep(3);
        int after = log_count(log, "closed");
        printf("  sessions closed by the sweep: %d, slots in use after: %d\n", after - before, slots_in_use());
        CHECK(after - before >= 1);
        CHECK(slots_in_use() == 0);
        CHECK(fio_fiod_status_get(h, d, &st) == 0);                       /* we are unaffected */
    }

    printf("[8b] client dies still holding a frame-notification registration\n");
    {
        pid_t c = fork();
        if (c == 0) {
            FIO_APP_HANDLE hh = fio_register();
            FIO_DEV_HANDLE dd = fio_fiod_register(hh, FIO_PORT_SP5, FIO332);
            fio_fiod_frame_notify_register(hh, dd, 177, FIO_NOTIFY_ALWAYS);
            fio_fiod_frame_notify_register(hh, dd, 181, FIO_NOTIFY_ALWAYS);
            sleep(60);
            _exit(0);
        }
        usleep(500000);
        kill(c, SIGKILL); waitpid(c, NULL, 0);
        sleep(3);                       /* sweep closes the session; frames keep arriving and walk the list */
        unsigned s2;
        CHECK(fio_fiod_frame_read_wait(h, d, 177, &s2, buf, sizeof buf, 1500) > 0);
        CHECK(waitpid(dpid, NULL, WNOHANG) == 0);                         /* daemon survived */
    }

    printf("[9] stress: 3 processes x 4 threads against the real handlers\n");
    {
        uint64_t t0 = now_ms();
        pid_t kids[3];
        for (int i = 0; i < 3; i++) {
            kids[i] = fork();
            if (kids[i] == 0) {
                pthread_t th[4];
                for (int k = 0; k < 4; k++) pthread_create(&th[k], NULL, stress_thread, NULL);
                for (int k = 0; k < 4; k++) pthread_join(th[k], NULL);
                _exit(stress_errors ? 1 : 0);
            }
        }
        pthread_t th[4];
        for (int k = 0; k < 4; k++) pthread_create(&th[k], NULL, stress_thread, NULL);
        for (int k = 0; k < 4; k++) pthread_join(th[k], NULL);
        CHECK(stress_errors == 0);
        for (int i = 0; i < 3; i++) {
            int status; waitpid(kids[i], &status, 0);
            CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
        }
        uint64_t dt = now_ms() - t0;
        printf("  ~%d calls in %llu ms\n", 16 * (2000 + 250 + 500), (unsigned long long)dt);
        CHECK(waitpid(dpid, NULL, WNOHANG) == 0);                          /* daemon still alive */
    }

    printf("[10] clean shutdown on SIGTERM\n");
    {
        kill(dpid, SIGTERM);
        int status = 0;
        uint64_t t0 = now_ms();
        pid_t w;
        while ((w = waitpid(dpid, &status, WNOHANG)) == 0 && now_ms() - t0 < 3000) usleep(5000);
        printf("  daemon exited with status %d after %llu ms\n",
               WIFEXITED(status) ? WEXITSTATUS(status) : -1, (unsigned long long)(now_ms() - t0));
        CHECK(w == dpid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        CHECK(fio_fiod_status_get(h, d, &st) == -1 && errno == ENOTCONN);
    }

    printf("[11] malformed device replies are rejected, never copied into a frame buffer\n");
    {
        /* the reference memcpy'd whatever length arrived into a buffer sized by the frame definition */
        static const struct { const char *env; const char *what; int expect_errors; } cases[] = {
            { "FIOMAN_SDLC_MOCK_EXTRA=40",   "every reply 40 bytes too long",  1 },
            { "FIOMAN_SDLC_MOCK_LEN=1000",   "every reply 1000 bytes",         1 },
            { "FIOMAN_SDLC_MOCK_LEN=2",      "every reply truncated to 2 bytes", 0 },
        };
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
            pid_t p = start_daemon_env(log, cases[i].env);
            FIO_APP_HANDLE hh = register_retry();
            FIO_DEV_HANDLE dd = fio_fiod_register(hh, FIO_PORT_SP5, FIO332);
            CHECK(hh >= 0 && dd >= 0 && fio_fiod_enable(hh, dd) == 0);
            FIO_FIOD_STATUS s2;
            memset(&s2, 0, sizeof s2);
            uint64_t t0 = now_ms();
            while (now_ms() - t0 < 8000) {                 /* give it time to receive several frames */
                usleep(100000);
                if (fio_fiod_status_get(hh, dd, &s2) == 0 && s2.error_rx >= 3) break;
            }
            printf("  %-34s success_rx=%u error_rx=%u\n", cases[i].what, s2.success_rx, s2.error_rx);
            CHECK(s2.success_rx == 0);                     /* nothing malformed was accepted */
            if (cases[i].expect_errors) CHECK(s2.error_rx >= 3);
            CHECK(waitpid(p, NULL, WNOHANG) == 0);         /* daemon still running */
            kill(p, SIGKILL); waitpid(p, NULL, 0);
        }
    }

    printf("[12] nextfio API: fio_fiod_frame_read() has no timeout argument and never blocks\n");
    {
        pid_t p = start_daemon(log);
        FIO_APP_HANDLE hh = register_retry();
        FIO_DEV_HANDLE dd = fio_fiod_register(hh, FIO_PORT_SP5, FIO332);
        CHECK(hh >= 0 && dd >= 0 && fio_fiod_enable(hh, dd) == 0);
        unsigned char b[64]; unsigned sq = 0;
        CHECK(fio_fiod_frame_read_wait(hh, dd, 177, &sq, b, sizeof b, 3000) > 0);   /* extension waits for it */
        uint64_t t0 = now_ms();
        int r = fio_fiod_frame_read(hh, dd, 177, &sq, b, sizeof b);                 /* ... then the API has it */
        CHECK(r > 0 && now_ms() - t0 < 100);
        FIO_DEV_HANDLE ds2 = silent_dev(hh);
        t0 = now_ms();
        r = fio_fiod_frame_read(hh, ds2, 177, &sq, b, sizeof b);                     /* never answered */
        printf("  unanswered frame: ret=%d errno=%d after %llu ms\n", r, errno, (unsigned long long)(now_ms() - t0));
        CHECK(r == -1 && errno == ETIMEDOUT && now_ms() - t0 < 100);               /* at once, not after a wait */
        kill(p, SIGKILL); waitpid(p, NULL, 0);
    }

    printf("[13] fio_ts2_port1_state(): the SDLC port's modem lines (TIOCMGET) pass through the shim\n");
    {
        static const struct { const char *env; FIO_TS2_PORT1_STATE expect; const char *what; } c[] = {
            { NULL,                      FIO_TS2_PORT1_ENABLED,  "DCD asserted" },
            { "FIOMAN_SDLC_MOCK_DCD=0",  FIO_TS2_PORT1_DISABLED, "DCD deasserted" },
        };
        for (unsigned i = 0; i < sizeof c / sizeof *c; i++) {
            pid_t p = start_daemon_env(log, c[i].env);
            FIO_APP_HANDLE hh = register_retry();
            FIO_TS2_PORT1_STATE st = (FIO_TS2_PORT1_STATE)99;
            CHECK(fio_ts2_port1_state(hh, FIO_PORT_SP5, &st) == -1);                 /* port not open yet */
            FIO_DEV_HANDLE dd = fio_fiod_register(hh, FIO_PORT_SP5, FIOTS2);
            CHECK(dd >= 0 && fio_fiod_enable(hh, dd) == 0);
            int r = -1;
            for (int k = 0; k < 50 && (r = fio_ts2_port1_state(hh, FIO_PORT_SP5, &st)) != 0; k++) usleep(50000);
            printf("  %-16s -> ret=%d state=%d\n", c[i].what, r, (int)st);
            CHECK(r == 0 && st == c[i].expect);
            kill(p, SIGKILL); waitpid(p, NULL, 0);
        }
    }

    printf("[14] fault-monitor GPIO (FAULTMON_GPIO): the pin follows fio_fiod_ts_fault_monitor_set()\n");
    {
        const char *gl = "/tmp/fio_gpio_test.log";
        unlink(gl);
        pid_t p = start_daemon_env(log, "FIOMAN_GPIO=mock;FIOMAN_GPIO_MOCK_FILE=/tmp/fio_gpio_test.log");
        FIO_APP_HANDLE hh = register_retry();
        FIO_DEV_HANDLE ts2 = fio_fiod_register(hh, FIO_PORT_SP5, FIOTS2);
        FIO_DEV_HANDLE f332 = fio_fiod_register(hh, FIO_PORT_SP8, FIO332);
        CHECK(ts2 >= 0 && f332 >= 0);
        CHECK(log_count(gl, "faultmon=0") == 1);                                     /* probe drives it low */
        CHECK(fio_fiod_ts_fault_monitor_set(hh, ts2, FIO_TS_FM_ON) == 0);
        CHECK(log_count(gl, "faultmon=1") == 1);
        CHECK(fio_fiod_ts_fault_monitor_set(hh, ts2, FIO_TS_FM_OFF) == 0);
        CHECK(log_count(gl, "faultmon=0") == 2);
        FIO_TS_FM_STATE fm = FIO_TS_FM_ON;
        CHECK(fio_fiod_ts_fault_monitor_get(hh, ts2, FIO_VIEW_APP, &fm) == 0 && fm == FIO_TS_FM_OFF);
        int before = log_count(gl, "faultmon");
        CHECK(fio_fiod_ts_fault_monitor_set(hh, f332, FIO_TS_FM_ON) == -1 && errno == EINVAL);   /* not a TS device */
        CHECK(log_count(gl, "faultmon") == before);                                  /* and the pin was left alone */
        kill(p, SIGKILL); waitpid(p, NULL, 0);

        unlink(gl);                                                                  /* no GPIO on this board */
        p = start_daemon_env(log, "FIOMAN_GPIO=none;FIOMAN_GPIO_MOCK_FILE=/tmp/fio_gpio_test.log");
        hh = register_retry();
        ts2 = fio_fiod_register(hh, FIO_PORT_SP5, FIOTS2);
        CHECK(fio_fiod_ts_fault_monitor_set(hh, ts2, FIO_TS_FM_ON) == 0);
        CHECK(log_count(gl, "faultmon") == 0);
        kill(p, SIGKILL); waitpid(p, NULL, 0);
        unlink(gl);
    }

    printf("[15] fio_fiod_wd_rate_set(): preconditions are enforced by the reference handler\n");
    {
        pid_t p = start_daemon(log);
        FIO_APP_HANDLE hh = register_retry();
        FIO_DEV_HANDLE dd = fio_fiod_register(hh, FIO_PORT_SP5, FIO332);
        CHECK(fio_fiod_wd_rate_set(hh, dd, FIO_HZ_10) == -1 && errno == EACCES);     /* no watchdog reservation */
        CHECK(fio_fiod_wd_register(hh, dd) == 0);
        CHECK(fio_fiod_wd_rate_set(hh, dd, FIO_HZ_10) == -1 && errno == EACCES);     /* no health-monitor timeout */
        CHECK(fio_hm_register(hh, 50) == 0);
        CHECK(fio_fiod_wd_rate_set(hh, dd, FIO_HZ_10) == 0);
        CHECK(fio_fiod_wd_rate_set(hh, dd, (FIO_HZ)FIO_HZ_MAX) == -1 && errno == EINVAL);
        CHECK(fio_hm_deregister(hh) == 0);
        kill(p, SIGKILL); waitpid(p, NULL, 0);
    }

    unlink("/dev/shm/fioapi");
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
