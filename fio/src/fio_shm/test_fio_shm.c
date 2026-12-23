/*
 * test_fio_shm.c - exercises libfioapi_shm against a mock fioman.
 *
 * The mock implements just enough operations to check marshalling, deferred
 * completion (frame_read), concurrency, daemon death and in-place restart.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>

#include "fio.h"
#include "fio_shm_ext.h"
#include "fio_shm_server.h"

/* ------------------------------ mock daemon ------------------------------ */

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

struct pending { int used; struct fio_srv_req r; uint64_t due, expire; };

static void mock_daemon(void)
{
    struct fio_shm *shm = fio_srv_open();
    if (!shm) { perror("fio_srv_open"); _exit(2); }

    static struct pending pend[16];
    static uint8_t stored_plus[32], stored_minus[32];
    uint32_t next_session = 1;
    uint64_t last_sweep = now_ms();

    for (;;) {
        struct fio_srv_req r;
        if (fio_srv_next(shm, &r, 5)) {
            struct fio_slot *s = r.slot;
            int32_t ret = -ENOSYS;
            uint32_t out_len = 0;

            switch (s->op) {
            case FIO_OP_REGISTER:
                ret = FIO_HANDLE_MAKE(atomic_load(&shm->daemon_gen), next_session++ & 0xFF);
                break;
            case FIO_OP_DEREGISTER: case FIO_OP_FIOD_DEREGISTER: case FIO_OP_FIOD_ENABLE:
                ret = 0;
                break;
            case FIO_OP_FIOD_REGISTER:
                ret = 100 + (int)s->arg[0] * 50 + (int)s->arg[1];
                break;
            case FIO_OP_FRAME_SIZE:
                s->out[0] = s->arg[0] + 7;
                ret = (int)s->arg[0] * 2;
                break;
            case FIO_OP_OUTPUTS_SET: {
                uint32_t n = s->arg[0];
                if (n > 32 || s->in_len != 2 * n) { ret = -EINVAL; break; }
                memcpy(stored_plus, s->data, n);
                memcpy(stored_minus, s->data + n, n);
                ret = 0;
                break;
            }
            case FIO_OP_OUTPUTS_GET: {
                uint32_t n = s->arg[1];
                if (n > 32 || s->out_cap < 2 * n) { ret = -EINVAL; break; }
                for (uint32_t i = 0; i < n; i++) {
                    if (s->arg[0] == FIO_VIEW_SYSTEM) {      /* echo what was stored */
                        s->data[i] = stored_plus[i];
                        s->data[n + i] = stored_minus[i];
                    } else {                                  /* pure pattern */
                        s->data[i] = (uint8_t)(s->dev + i);
                        s->data[n + i] = (uint8_t)~(s->dev + i);
                    }
                }
                out_len = 2 * n;
                ret = 0;
                break;
            }
            case FIO_OP_STATUS_GET: {
                FIO_FIOD_STATUS st;
                memset(&st, 0, sizeof st);
                st.comm_enabled = true;
                st.success_rx = (unsigned)s->dev;
                st.frame_info[127].last_seq = 99;
                memcpy(s->data, &st, sizeof st);
                out_len = sizeof st;
                ret = 0;
                break;
            }
            case FIO_OP_TRANS_READ: {
                uint32_t n = s->arg[0] < 3 ? s->arg[0] : 3;
                FIO_TRANS_BUFFER tb[3];
                memset(tb, 0, sizeof tb);
                for (uint32_t i = 0; i < n; i++) {
                    tb[i].input_point = i + 1;
                    tb[i].state = 1;
                    tb[i].timestamp = 1000 + i;
                }
                memcpy(s->data, tb, n * sizeof tb[0]);
                out_len = n * sizeof tb[0];
                s->out[0] = FIO_TRANS_APP_OVERRUN;
                ret = (int)n;
                break;
            }
            case FIO_OP_SET_TIME_OFFSET:
                ret = (int32_t)s->arg[0] == -18000 ? 0 : -EINVAL;
                break;
            case FIO_OP_APIVER:
                strcpy((char *)s->data, "mock fioman 0.1");
                out_len = 16;
                ret = 0;
                break;
            case FIO_OP_TS2_PORT1_STATE:
                s->out[0] = FIO_TS2_PORT1_ENABLED;
                ret = 0;
                break;
            case FIO_OP_WD_RATE_SET:
                ret = s->arg[0] < FIO_HZ_MAX ? 0 : -EINVAL;
                break;
            case FIO_OP_FRAME_READ: {            /* deferred completion */
                if (s->timeout_ms == 0) {         /* nextfio's fio_fiod_frame_read(): no waiting */
                    ret = -ETIMEDOUT;
                    break;
                }
                int placed = 0;
                for (int i = 0; i < 16 && !placed; i++) {
                    if (pend[i].used) continue;
                    pend[i].used = 1;
                    pend[i].r = r;
                    pend[i].due = now_ms() + (s->arg[0] == 5 ? 50 : 3600 * 1000);
                    pend[i].expire = now_ms() + s->timeout_ms;
                    placed = 1;
                }
                if (placed) continue;            /* do NOT complete now */
                ret = -EBUSY;
                break;
            }
            default:
                break;
            }
            fio_srv_complete(&r, ret, out_len);
        }

        uint64_t t = now_ms();
        for (int i = 0; i < 16; i++) {
            if (!pend[i].used) continue;
            struct fio_slot *s = pend[i].r.slot;
            if (t >= pend[i].due) {
                uint32_t n = s->arg[1] < 8 ? s->arg[1] : 8;
                for (uint32_t k = 0; k < n; k++) s->data[k] = 0xA0 + k;
                s->out[0] = 1234;
                fio_srv_complete(&pend[i].r, (int)n, n);
                pend[i].used = 0;
            } else if (t >= pend[i].expire) {
                fio_srv_complete(&pend[i].r, -ETIMEDOUT, 0);
                pend[i].used = 0;
            }
        }
        if (t - last_sweep >= 1000) { fio_srv_sweep(shm); last_sweep = t; }
    }
}

static pid_t start_daemon(void)
{
    pid_t p = fork();
    if (p == 0) { mock_daemon(); _exit(0); }
    return p;
}

/* -------------------------------- helpers -------------------------------- */

static int fails, checks;
#define CHECK(cond) do { checks++; if (!(cond)) { fails++; \
    printf("  FAIL line %d: %s (errno=%d %s)\n", __LINE__, #cond, errno, strerror(errno)); } } while (0)

static FIO_APP_HANDLE register_retry(void)
{
    for (int i = 0; i < 200; i++) {
        FIO_APP_HANDLE h = fio_register();
        if (h >= 0) return h;
        usleep(10000);
    }
    return -1;
}

#include <fcntl.h>
#include <sys/mman.h>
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

static volatile sig_atomic_t sigs_seen;
static void on_sigio(int sig) { (void)sig; sigs_seen++; }
static void *signal_pump(void *arg)
{
    pthread_t target = *(pthread_t *)arg;
    for (int i = 0; i < 40; i++) { pthread_kill(target, SIGRTMIN + 4); usleep(2000); }
    return NULL;
}

/* ---------------------------- stress / bench ----------------------------- */

static _Atomic int stress_errors;
static int stress_iters = 5000;

static void *stress_thread(void *arg)
{
    (void)arg;
    FIO_APP_HANDLE h = fio_register();
    FIO_DEV_HANDLE d = fio_fiod_register(h, FIO_PORT_SP5, FIO332);
    if (h < 0 || d != 100 + 50 + 1) { stress_errors++; return NULL; }

    for (int i = 0; i < stress_iters; i++) {
        unsigned seq = 0;
        unsigned f = (unsigned)i % 100;
        if (fio_fiod_frame_size(h, d, f, &seq) != (int)(f * 2) || seq != f + 7)
            stress_errors++;
        if (i % 4 == 0) {
            unsigned char plus[13], minus[13];
            if (fio_fiod_outputs_get(h, d, FIO_VIEW_APP, plus, minus, 13) != 0) {
                stress_errors++;
            } else {
                for (int k = 0; k < 13; k++)
                    if (plus[k] != (uint8_t)(d + k) || minus[k] != (uint8_t)~(d + k))
                        stress_errors++;
            }
        }
    }
    fio_deregister(h);
    return NULL;
}

static int run_stress(int nthreads)
{
    pthread_t th[16];
    for (int i = 0; i < nthreads; i++) pthread_create(&th[i], NULL, stress_thread, NULL);
    for (int i = 0; i < nthreads; i++) pthread_join(th[i], NULL);
    return stress_errors;
}

static void bench_child(const char *label)
{
    FIO_APP_HANDLE h = fio_register();
    FIO_DEV_HANDLE d = fio_fiod_register(h, FIO_PORT_SP3, FIO332);
    unsigned seq;
    for (int i = 0; i < 2000; i++) fio_fiod_frame_size(h, d, 1, &seq);   /* warm up */
    const int N = 100000;
    uint64_t t0 = now_ms();
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (int i = 0; i < N; i++) fio_fiod_frame_size(h, d, 1, &seq);
    clock_gettime(CLOCK_MONOTONIC, &b);
    (void)t0;
    double us = ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / 1e3 / N;
    printf("  %-28s %7.2f us/call round trip  (%d calls)\n", label, us, N);
}

/* --------------------------------- tests --------------------------------- */

static void *blocked_reader(void *arg)
{
    FIO_APP_HANDLE h = *(FIO_APP_HANDLE *)arg;
    unsigned char buf[16];
    unsigned seq;
    errno = 0;
    int r = fio_fiod_frame_read_wait(h, 101, 6, &seq, buf, sizeof buf, 30000);
    return (void *)(intptr_t)(r < 0 ? errno : 0);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);          /* children inherit stdout: avoid duplicated output */
    signal(SIGPIPE, SIG_IGN);
    unlink("/dev/shm/fioapi");

    int e = (fio_register() < 0) ? errno : 0;
    printf("[1] no daemon running\n");
    CHECK(e == ENOTCONN);

    pid_t dpid = start_daemon();

    printf("[1b] client/daemon built differently: EPROTO, and the message says what differs\n");
    {
        struct fio_shm *m = NULL;                     /* wait until the daemon has published the segment */
        for (int i = 0; i < 500 && !m; i++) {
            int fd = shm_open(FIO_SHM_NAME, O_RDWR, 0);
            if (fd >= 0) {
                struct fio_shm *mm = mmap(NULL, sizeof *mm, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
                close(fd);
                if (mm != MAP_FAILED && atomic_load(&mm->ready)) m = mm;
                else if (mm != MAP_FAILED) munmap(mm, sizeof *mm);
            }
            if (!m) usleep(10000);
        }
        CHECK(m != NULL);
        if (m) {
            m->abi = FIO_SHM_ABI + 5;                 /* pretend fioman is from another build */
            int saved = dup(2), p[2];
            CHECK(pipe(p) == 0);
            dup2(p[1], 2);
            errno = 0;
            int r = fio_register();
            int err = errno;
            fflush(stderr);
            dup2(saved, 2); close(saved); close(p[1]);
            char msg[512] = "";
            ssize_t n = read(p[0], msg, sizeof msg - 1);
            if (n > 0) msg[n] = 0;
            close(p[0]);
            CHECK(r == -1 && err == EPROTO);
            printf("  -> %s", n > 0 ? msg : "(no message)\n");
            char want[32];
            snprintf(want, sizeof want, "version %u/%u", (unsigned)FIO_SHM_ABI + 5, (unsigned)FIO_SHM_ABI);
            CHECK(strstr(msg, want) != NULL);          /* names the field and both values */
            CHECK(strstr(msg, "Rebuild") != NULL);

            /* a second fioman must refuse to start over a LIVE one - even though this header looks
             * foreign, which used to make it wipe the segment under the running daemon */
            pid_t second = fork();
            if (second == 0) {
                struct fio_shm *s2 = fio_srv_open();
                _exit(s2 ? 0 : (errno == EEXIST ? 3 : 4));
            }
            int st = 0;
            waitpid(second, &st, 0);
            CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 3);   /* refused with EEXIST */
            CHECK(atomic_load(&m->magic) == FIO_SHM_MAGIC && m->nslots == FIO_SHM_NSLOTS);  /* not wiped */

            m->abi = FIO_SHM_ABI;                     /* restore: the real daemon was never disturbed */
            munmap(m, sizeof *m);
        }
    }

    FIO_APP_HANDLE h = register_retry();
    printf("[2] basic calls\n");
    CHECK(h >= 0);
    FIO_DEV_HANDLE d = fio_fiod_register(h, FIO_PORT_SP3, FIO332);
    CHECK(d == 101);
    CHECK(fio_fiod_enable(h, d) == 0);
    CHECK(strcmp(fio_apiver(h, FIO_VERSION_LKM) ?: "", "mock fioman 0.1") == 0);
    int tz = -18000;
    CHECK(fio_set_local_time_offset(h, &tz) == 0);
    CHECK(fio_hm_heartbeat(h) == -1 && errno == ENOSYS);        /* unimplemented op -> -ENOSYS */

    printf("[3] two-buffer marshalling (outputs set/get roundtrip)\n");
    unsigned char plus[16], minus[16], rp[16], rm[16];
    for (int i = 0; i < 16; i++) { plus[i] = i * 3; minus[i] = 255 - i; }
    CHECK(fio_fiod_outputs_set(h, d, plus, minus, 13) == 0);
    memset(rp, 0, sizeof rp); memset(rm, 0, sizeof rm);
    CHECK(fio_fiod_outputs_get(h, d, FIO_VIEW_SYSTEM, rp, rm, 13) == 0);
    CHECK(memcmp(plus, rp, 13) == 0 && memcmp(minus, rm, 13) == 0);
    CHECK(rp[13] == 0 && rm[13] == 0);                           /* nothing written past num */

    printf("[4] struct results\n");
    FIO_FIOD_STATUS st;
    memset(&st, 0xEE, sizeof st);
    CHECK(fio_fiod_status_get(h, d, &st) == 0);
    CHECK(st.comm_enabled && st.success_rx == 101 && st.frame_info[127].last_seq == 99);
    FIO_TRANS_STATUS ts; FIO_TRANS_BUFFER tb[8];
    int n = fio_fiod_inputs_trans_read(h, d, &ts, tb, 8);
    CHECK(n == 3 && ts == FIO_TRANS_APP_OVERRUN && tb[2].input_point == 3 && tb[2].timestamp == 1002);

    printf("[5] argument checking\n");
    CHECK(fio_fiod_outputs_get(h, d, FIO_VIEW_APP, NULL, rm, 4) == -1 && errno == EFAULT);
    CHECK(fio_fiod_inputs_get(h, d, FIO_INPUTS_RAW, rp, 100000) == -1 && errno == EMSGSIZE);

    printf("[6] deferred completion: frame_read parks in the daemon\n");
    unsigned char fb[16]; unsigned seq = 0;
    uint64_t t0 = now_ms();
    n = fio_fiod_frame_read_wait(h, d, 5, &seq, fb, sizeof fb, 1000);
    uint64_t dt = now_ms() - t0;
    CHECK(n == 8 && seq == 1234 && fb[0] == 0xA0 && fb[7] == 0xA7);
    CHECK(dt >= 45 && dt < 400);
    printf("  frame_read returned after %llu ms\n", (unsigned long long)dt);
    t0 = now_ms();
    n = fio_fiod_frame_read_wait(h, d, 6, &seq, fb, sizeof fb, 150);   /* never arrives */
    dt = now_ms() - t0;
    CHECK(n == -1 && errno == ETIMEDOUT && dt >= 140 && dt < 600);
    printf("  frame_read timeout after %llu ms\n", (unsigned long long)dt);

    /* a parked read must not block other clients */
    pthread_t rt;
    pthread_create(&rt, NULL, blocked_reader, &h);        /* parks for up to 30 s */
    usleep(50000);
    t0 = now_ms();
    CHECK(fio_fiod_frame_size(h, d, 4, &seq) == 8);
    CHECK(now_ms() - t0 < 100);
    printf("  other call served in %llu ms while a read was parked\n",
           (unsigned long long)(now_ms() - t0));

    printf("[6b] FIO_SIGIO arriving while blocked in a call (EINTR handling)\n");
    {
        struct sigaction sa; memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_sigio; sigaction(SIGRTMIN + 4, &sa, NULL);   /* no SA_RESTART on purpose */
        pthread_t me = pthread_self(), pump;
        pthread_create(&pump, NULL, signal_pump, &me);
        n = fio_fiod_frame_read_wait(h, d, 5, &seq, fb, sizeof fb, 1000);
        pthread_join(pump, NULL);
        CHECK(n == 8 && seq == 1234);
        CHECK(sigs_seen > 0);
        printf("  call succeeded despite %d signals\n", (int)sigs_seen);
    }

    printf("[7] daemon killed while a call is parked\n");
    kill(dpid, SIGKILL);
    waitpid(dpid, NULL, 0);
    t0 = now_ms();
    void *rv;
    pthread_join(rt, &rv);
    dt = now_ms() - t0;
    CHECK((intptr_t)rv == ENOTCONN);
    CHECK(dt < 1000);
    printf("  blocked caller released with ENOTCONN after %llu ms (call timeout was 30 s)\n",
           (unsigned long long)dt);
    CHECK(fio_fiod_frame_size(h, d, 1, &seq) == -1 && errno == ENOTCONN);

    printf("[7b] daemon killed and restarted while a call is parked\n");
    {
        dpid = start_daemon();
        FIO_APP_HANDLE hh = register_retry();
        pthread_t rt2;
        pthread_create(&rt2, NULL, blocked_reader, &hh);
        usleep(30000);
        kill(dpid, SIGKILL); waitpid(dpid, NULL, 0);
        dpid = start_daemon();                       /* new generation, same segment */
        void *rv2; pthread_join(rt2, &rv2);
        printf("  blocked caller got errno %d (%s)\n", (int)(intptr_t)rv2, strerror((int)(intptr_t)rv2));
        CHECK((intptr_t)rv2 == ECONNRESET || (intptr_t)rv2 == ENOTCONN);
        CHECK(register_retry() >= 0);                /* and the same process keeps working */
        kill(dpid, SIGKILL); waitpid(dpid, NULL, 0);
    }

    printf("[8] daemon restart in place; same client process recovers\n");
    dpid = start_daemon();
    FIO_APP_HANDLE h2 = register_retry();
    CHECK(h2 >= 0);
    CHECK(FIO_HANDLE_GEN(h2) != FIO_HANDLE_GEN(h));      /* handles from the old daemon are distinguishable */
    FIO_DEV_HANDLE d2 = fio_fiod_register(h2, FIO_PORT_SP5, FIO332);
    CHECK(d2 == 151);

    printf("[9] stress: 4 processes x 4 threads x %d iterations (+ parent threads)\n", stress_iters);
    t0 = now_ms();
    pid_t kids[4];
    for (int i = 0; i < 4; i++) {
        kids[i] = fork();
        if (kids[i] == 0) _exit(run_stress(4) ? 1 : 0);
    }
    int perr = run_stress(4);
    CHECK(perr == 0);
    for (int i = 0; i < 4; i++) {
        int status = 0;
        waitpid(kids[i], &status, 0);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    dt = now_ms() - t0;
    double calls = 5.0 * 4 * stress_iters * 1.25;
    printf("  %.0f calls in %llu ms (%.0f calls/s aggregate)\n", calls,
           (unsigned long long)dt, calls * 1000.0 / dt);

    printf("[10] dead client: its slot is reclaimed\n");
    CHECK(slots_in_use() == 0);
    pid_t c = fork();
    if (c == 0) {                                    /* die while a call is parked */
        unsigned char b[8]; unsigned s2;
        fio_fiod_frame_read_wait(fio_register(), 101, 6, &s2, b, sizeof b, 1500);
        _exit(0);
    }
    usleep(300000);
    printf("  slots in use while client is parked: %d\n", slots_in_use());
    kill(c, SIGKILL); waitpid(c, NULL, 0);
    CHECK(fio_fiod_frame_size(h2, d2, 2, &seq) == 4);       /* others unaffected */
    sleep(5);       /* read expires at 1.5 s -> DONE for a dead client; sweep frees it */
    int left = slots_in_use();
    printf("  slots in use after sweep: %d\n", left);
    CHECK(left == 0);

    printf("[10b] nextfio API: frame_read without a timeout, new functions\n");
    {
        unsigned char b2[16]; unsigned q2 = 0;
        uint64_t t1 = now_ms();
        int r = fio_fiod_frame_read(h2, d2, 5, &q2, b2, sizeof b2);   /* 6 arguments: no timeout */
        CHECK(r == -1 && errno == ETIMEDOUT && now_ms() - t1 < 50);   /* fails at once, never parks */
        FIO_TS2_PORT1_STATE ps = FIO_TS2_PORT1_DISABLED;
        CHECK(fio_ts2_port1_state(h2, FIO_PORT_SP3, &ps) == 0 && ps == FIO_TS2_PORT1_ENABLED);
        CHECK(fio_ts2_port1_state(h2, FIO_PORT_SP3, NULL) == -1 && errno == EFAULT);
        CHECK(fio_fiod_wd_rate_set(h2, d2, FIO_HZ_10) == 0);
        CHECK(fio_fiod_wd_rate_set(h2, d2, FIO_HZ_MAX) == -1 && errno == EINVAL);
        const char *v = fio_apiver(h2, FIO_VERSION_LIBRARY);
        CHECK(v && strncmp(v, "Intelight", 9) == 0);
    }

    printf("[11] latency\n");
    pid_t b1 = fork();
    if (b1 == 0) { bench_child("sleep/wake (default)"); fflush(stdout); _exit(0); }
    waitpid(b1, NULL, 0);
    pid_t b2 = fork();
    if (b2 == 0) { setenv("FIO_SHM_SPIN_US", "50", 1); bench_child("spin 50us before sleeping"); fflush(stdout); _exit(0); }
    waitpid(b2, NULL, 0);

    kill(dpid, SIGKILL);
    waitpid(dpid, NULL, 0);
    unlink("/dev/shm/fioapi");
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
