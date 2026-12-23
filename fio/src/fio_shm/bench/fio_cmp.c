/*
 * fio_cmp.c - time the FIO API calls that fioapi_test makes, and compare two builds.
 *
 * Only these calls are used, exactly as fioapi_test uses them:
 *   session    fio_register, fio_hm_register, fio_fiod_register, fio_fiod_outputs_reservation_set,
 *              fio_fiod_frame_schedule_set, fio_fiod_enable ... fio_fiod_disable,
 *              fio_fiod_deregister, fio_deregister
 *   per loop   fio_hm_heartbeat, fio_fiod_outputs_set, fio_fiod_frame_notify_register,
 *              fio_fiod_inputs_get                                       (= loop_test() without the sleeps)
 *
 * It is linked against -lfio, so the SAME binary measures either build; the libfio.so found at run
 * time decides which one:
 *
 *   kernel driver  (fiodriver.ko loaded)         ./fio_cmp -l kernel -o results.csv
 *   fioman         (daemon running, no module)   LD_LIBRARY_PATH=<fio_shm>/dropin ./fio_cmp -l shm -o results.csv
 *   compare (any machine, plain sh + awk)        ./fio_cmp_report.sh results.csv kernel shm
 *
 * The two cannot run at the same time: fiodriver and fioman each need the serial port to themselves,
 * so stop one before starting the other.
 *
 * Like fioapi_test it reserves the outputs and writes zeros to them: bench unit only.  -r leaves the
 * outputs alone.  Unlike fioapi_test it does not open /dev/sp5s itself (that would fight fioman for the
 * port), so the device type comes from -T.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/utsname.h>

#include <fio.h>

/* FIO_SIGIO is SIGRTMIN + 4, and the kernel's SIGRTMIN is 32: the driver delivers signal 36.  The macro
 * evaluates differently in user space (the libc's SIGRTMIN is 34 on glibc), so, like fioapi_test, use the
 * number itself. */
#define KERNEL_FIO_SIGIO 36

/* exists only in the fioman library: used to say which build we are running against */
extern int fio_fiod_frame_read_wait() __attribute__((weak));

static struct {
    const char *label, *csv;
    unsigned    calls, sessions, loops, hm_ms;
    FIO_DEVICE_TYPE type;
    int         readonly, quiet;
} opt = { NULL, NULL, 20000, 200, 20, 5000, FIO332, 0, 0 };

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static uint64_t cpu_ns(void)                           /* CPU the calling thread has used */
{
    struct timespec ts;
    return clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) ? 0 : (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* ---- results ----------------------------------------------------------------------------- */

struct row {
    char     name[40];
    unsigned calls, errors;
    double   mean, p50, p99, max, per_s, cpu;           /* microseconds, calls/s */
};
static struct row rows[32];
static int nrows;

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static void add_row(const char *name, uint32_t *s, unsigned n, unsigned errors, uint64_t wall_ns, uint64_t cpu_total)
{
    struct row *r = &rows[nrows++];
    memset(r, 0, sizeof *r);
    snprintf(r->name, sizeof r->name, "%s", name);
    r->calls = n;
    r->errors = errors;
    if (!n)
        return;
    qsort(s, n, sizeof *s, cmp_u32);
    double sum = 0;
    for (unsigned i = 0; i < n; i++)
        sum += s[i];
    r->mean = sum / n / 1000.0;
    r->p50 = s[(n - 1) / 2] / 1000.0;
    r->p99 = s[(unsigned)((n - 1) * 0.99)] / 1000.0;
    r->max = s[n - 1] / 1000.0;
    r->per_s = wall_ns ? n * 1e9 / (double)wall_ns : (r->mean > 0 ? 1e6 / r->mean : 0);
    r->cpu = cpu_total ? (double)cpu_total / 1000.0 / n : 0;
}

/* ---- the session, as fioapi_test builds it ------------------------------------------------- */

static FIO_APP_HANDLE h;
static FIO_DEV_HANDLE d;
static unsigned char output_map[FIO_OUTPUT_POINTS_BYTES], outputs_plus[FIO_OUTPUT_POINTS_BYTES],
                     outputs_minus[FIO_INPUT_POINTS_BYTES], inputs[FIO_INPUT_POINTS_BYTES];
static FIO_FRAME_SCHD sched[3];

static void init_buffers(void)
{
    memset(output_map, 0xff, sizeof output_map);
    FIO_BIT_CLEAR(output_map, 78);
    FIO_BIT_CLEAR(output_map, 79);
    sched[0].req_frame = 52; sched[0].frequency = FIO_HZ_10;
    sched[1].req_frame = 53; sched[1].frequency = FIO_HZ_0;
    sched[2].req_frame = 55; sched[2].frequency = FIO_HZ_10;
}

enum { S_REGISTER, S_HM_REGISTER, S_FIOD_REGISTER, S_RESERVE, S_SCHEDULE, S_ENABLE, S_DISABLE,
       S_FIOD_DEREGISTER, S_DEREGISTER, NSTEPS };
static const char *step_name[NSTEPS] = {
    "fio_register", "fio_hm_register", "fio_fiod_register", "fio_fiod_outputs_reservation_set",
    "fio_fiod_frame_schedule_set", "fio_fiod_enable", "fio_fiod_disable", "fio_fiod_deregister", "fio_deregister" };

static int step(int s)                                  /* one call of a step; the caller times it */
{
    switch (s) {
    case S_REGISTER:        h = fio_register(); return h < 0 ? -1 : 0;
    case S_HM_REGISTER:     return fio_hm_register(h, opt.hm_ms) != 0 ? -1 : 0;
    case S_FIOD_REGISTER:   d = fio_fiod_register(h, FIO_PORT_SP5, opt.type); return d < 0 ? -1 : 0;
    case S_RESERVE:         return opt.readonly ? 0 : fio_fiod_outputs_reservation_set(h, d, output_map, sizeof output_map);
    case S_SCHEDULE:        return fio_fiod_frame_schedule_set(h, d, sched, 3);
    case S_ENABLE:          return fio_fiod_enable(h, d);
    case S_DISABLE:         return fio_fiod_disable(h, d);
    case S_FIOD_DEREGISTER: return fio_fiod_deregister(h, d);
    default:                return fio_deregister(h);
    }
}

/* ---- the calls of loop_test() ------------------------------------------------------------ */

static int c_heartbeat(void) { return fio_hm_heartbeat(h); }
static int c_outputs(void)   { return fio_fiod_outputs_set(h, d, outputs_plus, outputs_minus, FIO_OUTPUT_POINTS_BYTES); }
static int c_notify(void)    { return fio_fiod_frame_notify_register(h, d, 180, FIO_NOTIFY_ONCE); }
static int c_inputs(void)    { return fio_fiod_inputs_get(h, d, FIO_INPUTS_RAW, inputs, sizeof inputs); }
static int c_cycle(void)
{
    int bad = c_heartbeat() < 0;
    if (!opt.readonly)
        bad |= c_outputs() < 0;
    bad |= c_notify() < 0;
    bad |= c_inputs() < 0;
    return bad ? -1 : 0;
}

static void bench(const char *name, int (*fn)(void), uint32_t *buf)
{
    unsigned errors = 0;
    for (int i = 0; i < 100; i++)
        fn();                                           /* warm-up */
    uint64_t w0 = now_ns(), c0 = cpu_ns();
    for (unsigned i = 0; i < opt.calls; i++) {
        uint64_t t = now_ns();
        if (fn() < 0)
            errors++;
        uint64_t dt = now_ns() - t;
        buf[i] = dt > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)dt;
    }
    add_row(name, buf, opt.calls, errors, now_ns() - w0, cpu_ns() - c0);
}

/* loop_test(): register for the frame, wait for FIO_SIGIO, read the inputs.  Each round starts right after the
 * previous notification, so it is locked to the frame and measures about one frame period (100 ms at 10 Hz):
 * compare it for correctness (does the notification arrive?), not speed. */
static void notify_latency(uint32_t *buf)
{
    sigset_t set;                                        /* blocked since the start of main() */
    sigemptyset(&set);
    sigaddset(&set, KERNEL_FIO_SIGIO);
    unsigned n = 0, errors = 0;
    for (unsigned i = 0; i < opt.loops; i++) {
        struct timespec zero = { 0, 0 }, limit = { 1, 0 };
        siginfo_t info;
        while (sigtimedwait(&set, &info, &zero) > 0)
            ;                                           /* drop signals left over from earlier registrations */
        fio_hm_heartbeat(h);
        if (!opt.readonly)
            c_outputs();
        uint64_t t = now_ns();
        if (c_notify() < 0) {
            errors++;
            continue;
        }
        if (sigtimedwait(&set, &info, &limit) == KERNEL_FIO_SIGIO) {
            uint64_t dt = now_ns() - t;
            buf[n++] = dt > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)dt;
            c_inputs();
        } else {
            errors++;                                   /* no notification within a second */
        }
    }
    add_row("notify_latency", buf, n, errors, 0, 0);
}

#define CSV_HEAD "label,test,n,calls_per_s,mean_us,p50_us,p99_us,max_us,cpu_us,errors"

static void usage(const char *p)
{
    fprintf(stderr,
"usage: %s [options]\n"
"  -l LABEL   name for this run (default: kernel or shm, detected)\n"
"  -o FILE    append the results to FILE (CSV)\n"
"  -n N       calls per timed loop (default %u)\n"
"  -s N       repetitions of the session sequence (default %u)\n"
"  -k N       notification round trips (default %u)\n"
"  -T TYPE    device type: 332 or ts1 (default 332)\n"
"  -H MS      health monitor timeout (default %u; fioapi_test uses 100, too short for a benchmark)\n"
"  -r         read-only: do not reserve or write the outputs\n"
"  -q         results only\n\ncompare two runs with fio_cmp_report.sh results.csv labelA labelB\n", p, opt.calls, opt.sessions, opt.loops, opt.hm_ms);
}

int main(int argc, char **argv)
{
    int c;

    while ((c = getopt(argc, argv, "l:o:n:s:k:T:H:rqh")) != -1) {
        switch (c) {
        case 'l': opt.label = optarg; break;
        case 'o': opt.csv = optarg; break;
        case 'n': opt.calls = (unsigned)atoi(optarg); break;
        case 's': opt.sessions = (unsigned)atoi(optarg); break;
        case 'k': opt.loops = (unsigned)atoi(optarg); break;
        case 'T': opt.type = !strcmp(optarg, "ts1") ? FIOTS1 : FIO332; break;
        case 'H': opt.hm_ms = (unsigned)atoi(optarg); break;
        case 'r': opt.readonly = 1; break;
        case 'q': opt.quiet = 1; break;
        default:  usage(argv[0]); return c == 'h' ? 0 : 2;
        }
    }
    if (opt.calls < 100 || opt.calls > (1u << 22) || opt.sessions < 10 || opt.sessions > 100000 || opt.loops < 1) {
        usage(argv[0]);
        return 2;
    }
    init_buffers();

    /* frame_notify_register arms FIO_SIGIO, and an unhandled real-time signal kills the process: fioapi_test
     * installs a handler before anything else.  Block it for the whole run instead and collect it with
     * sigtimedwait() in notify_latency(), so there is no handler to race. */
    sigset_t sigio;
    sigemptyset(&sigio);
    sigaddset(&sigio, KERNEL_FIO_SIGIO);
    sigprocmask(SIG_BLOCK, &sigio, NULL);

    const char *backend = fio_fiod_frame_read_wait ? "shm" : "kernel";
    const char *label = opt.label ? opt.label : backend;
    uint32_t *buf = malloc((size_t)(opt.calls > opt.sessions ? opt.calls : opt.sessions) * sizeof *buf);
    if (!buf)
        return 2;

    /* ---- the loop calls, in one session ---- */
    for (int s = S_REGISTER; s <= S_ENABLE; s++) {
        if (step(s) < 0) {
            fprintf(stderr, "fio_cmp: %s failed: %s\n", step_name[s], strerror(errno));
            if (s == S_REGISTER)
                fprintf(stderr, "  (no FIO backend: is fiodriver loaded, or fioman running?)\n");
            else
                fio_deregister(h);
            return 2;
        }
    }
    usleep(300000);                                     /* let the first frames flow */
    bench("fio_hm_heartbeat", c_heartbeat, buf);
    if (!opt.readonly)
        bench("fio_fiod_outputs_set", c_outputs, buf);
    bench("fio_fiod_frame_notify_register", c_notify, buf);
    bench("fio_fiod_inputs_get", c_inputs, buf);
    bench("loop cycle (the calls above)", c_cycle, buf);
    notify_latency(buf);
    step(S_DISABLE); step(S_FIOD_DEREGISTER); step(S_DEREGISTER);

    /* ---- the session calls, timed one by one over many repetitions.  Runs last, with no other session
     * open: a second session cannot reserve the outputs while the first holds them (fioapi_test never has two). ---- */
    static uint32_t *st[NSTEPS];
    unsigned stn = 0, sterr[NSTEPS] = { 0 };
    for (int s = 0; s < NSTEPS; s++)
        st[s] = malloc((size_t)opt.sessions * sizeof **st);
    for (unsigned rep = 0; rep < opt.sessions; rep++) {
        int broke = 0;
        for (int s = 0; s < NSTEPS; s++) {
            uint64_t t = now_ns();
            int r = step(s);
            uint64_t dt = now_ns() - t;
            st[s][stn] = dt > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)dt;
            if (r < 0) {
                sterr[s]++;
                if (s == S_REGISTER) { broke = 1; break; }
            }
        }
        if (broke)
            break;
        stn++;
    }
    for (int s = 0; s < NSTEPS; s++)
        if (!(s == S_RESERVE && opt.readonly))          /* not called with -r: a row would be meaningless */
            add_row(step_name[s], st[s], stn, sterr[s], 0, 0);

    /* ---- report ---- */
    struct utsname un;
    uname(&un);
    char libver[96] = "?";
    if (step(S_REGISTER) == 0) {
        const char *v = fio_apiver(h, FIO_VERSION_LIBRARY);
        if (v)
            snprintf(libver, sizeof libver, "%s", v);
        fio_deregister(h);
    }
    if (!opt.quiet)
        printf("fio_cmp  label=%s  backend=%s  library=\"%s\"  %s  %s\n  %u calls per loop, %u session repetitions, %u notifications\n\n",
               label, backend, libver, un.machine, opt.readonly ? "read-only (-r)" : "writes outputs like fioapi_test",
               opt.calls, stn, opt.loops);
    printf("%-34s %8s | %9s %9s %9s %10s | %10s %8s %s\n", "test", "calls", "mean us", "p50 us", "p99 us", "max us",
           "calls/s", "cpu us", "errors");
    FILE *csv = NULL;
    if (opt.csv) {
        int fresh = access(opt.csv, F_OK) != 0;
        csv = fopen(opt.csv, "a");
        if (csv && fresh)
            fprintf(csv, CSV_HEAD "\n");
    }
    for (int i = 0; i < nrows; i++) {
        struct row *r = &rows[i];
        printf("%-34s %8u | %9.2f %9.2f %9.2f %10.2f | %10.0f %8.2f %s%u\n", r->name, r->calls, r->mean, r->p50, r->p99,
               r->max, r->per_s, r->cpu, r->errors ? "!" : "", r->errors);
        if (csv)
            fprintf(csv, "%s,%s,%u,%.0f,%.3f,%.3f,%.3f,%.3f,%.3f,%u\n", label, r->name, r->calls, r->per_s, r->mean, r->p50,
                    r->p99, r->max, r->cpu, r->errors);
    }
    if (csv) {
        fclose(csv);
        printf("\nappended to %s\n", opt.csv);
    }
    return 0;
}
