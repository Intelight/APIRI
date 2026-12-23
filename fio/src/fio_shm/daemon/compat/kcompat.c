#define _GNU_SOURCE
#include <kcompat.h>
#include <stdarg.h>
#include <sys/syscall.h>

struct task_struct kc_current;
static int g_debug = -1;

void kc_printk(const char *fmt, ...)
{
    if (g_debug < 0)
        g_debug = getenv("FIOMAN_DEBUG") ? 1 : 0;
    if (!g_debug)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

/* ---- kfifo --------------------------------------------------------------- */
int kfifo_alloc(struct kfifo *f, unsigned int size, int gfp)
{
    unsigned int p = 1;
    (void)gfp;
    while (p < size)
        p <<= 1;
    f->buf = malloc(p);
    f->size = f->buf ? p : 0;
    f->in = f->out = 0;
    return f->buf ? 0 : -ENOMEM;
}
void kfifo_free(struct kfifo *f) { free(f->buf); f->buf = NULL; f->size = 0; }

unsigned int kfifo_in(struct kfifo *f, const void *buf, unsigned int len)
{
    unsigned int l = kfifo_avail(f);
    if (len > l) len = l;
    if (!f->size) return 0;
    unsigned int off = f->in & (f->size - 1), first = f->size - off;
    if (first > len) first = len;
    memcpy(f->buf + off, buf, first);
    memcpy(f->buf, (const char *)buf + first, len - first);
    f->in += len;
    return len;
}
unsigned int kfifo_out(struct kfifo *f, void *buf, unsigned int len)
{
    unsigned int l = kfifo_len(f);
    if (len > l) len = l;
    if (!f->size) return 0;
    unsigned int off = f->out & (f->size - 1), first = f->size - off;
    if (first > len) first = len;
    memcpy(buf, f->buf + off, first);
    memcpy((char *)buf + first, f->buf, len - first);
    f->out += len;
    return len;
}

/* ---- time ---------------------------------------------------------------- */
int64_t kc_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}
unsigned long kc_jiffies(void) { return (unsigned long)(kc_now_ns() / 1000000); }

/* ---- timer engine: a list kept sorted by expiry -------------------------- */
static struct list_head g_timers = LIST_HEAD_INIT(g_timers);

static void node_remove(struct kc_timer_node *n)
{
    if (n->active) {
        list_del_init(&n->link);
        n->active = 0;
    }
}
static void node_add(struct kc_timer_node *n, int64_t expires_ns)
{
    node_remove(n);
    n->expires_ns = expires_ns;
    n->active = 1;
    struct list_head *p;
    list_for_each(p, &g_timers) {
        struct kc_timer_node *o = list_entry(p, struct kc_timer_node, link);
        if (o->expires_ns > expires_ns) {
            list_add_tail(&n->link, p);
            return;
        }
    }
    list_add_tail(&n->link, &g_timers);
}

int kc_run_timers(void)
{
    int fired = 0;
    for (int guard = 0; guard < 1000 && !list_empty(&g_timers); guard++) {
        struct kc_timer_node *n = list_entry(g_timers.next, struct kc_timer_node, link);
        if (n->expires_ns > kc_now_ns())
            break;
        node_remove(n);             /* the callback may re-arm it */
        n->fire(n);
        fired++;
    }
    return fired;
}
int64_t kc_next_timer_ns(void)
{
    if (list_empty(&g_timers))
        return -1;
    return list_entry(g_timers.next, struct kc_timer_node, link)->expires_ns;
}

static void hr_fire(struct kc_timer_node *n)
{
    struct hrtimer *t = container_of(n, struct hrtimer, n);
    if (t->function)
        t->function(t);
}
void hrtimer_init(struct hrtimer *t, int clock, enum hrtimer_mode mode)
{
    (void)clock; (void)mode;
    memset(t, 0, sizeof *t);
    INIT_LIST_HEAD(&t->n.link);
    t->n.fire = hr_fire;
}
int hrtimer_start_range_ns(struct hrtimer *t, ktime_t when, unsigned long slack, enum hrtimer_mode mode)
{
    (void)slack; (void)mode;
    node_add(&t->n, when);
    return 0;
}
int hrtimer_cancel(struct hrtimer *t)
{
    int was = t->n.active;
    node_remove(&t->n);
    return was;
}

static void tl_fire(struct kc_timer_node *n)
{
    struct timer_list *t = container_of(n, struct timer_list, n);
    if (t->function)
        t->function(t);
}
void kc_timer_setup(struct timer_list *t, void (*fn)(struct timer_list *))
{
    memset(t, 0, sizeof *t);
    INIT_LIST_HEAD(&t->n.link);
    t->n.fire = tl_fire;
    t->function = fn;
}
static int64_t jiffies_to_abs_ns(unsigned long j)
{
    int64_t now_j = (int64_t)kc_jiffies();
    return kc_now_ns() + ((int64_t)j - now_j) * 1000000LL;
}
void add_timer(struct timer_list *t) { node_add(&t->n, jiffies_to_abs_ns(t->expires)); }
int mod_timer(struct timer_list *t, unsigned long expires)
{
    int was = t->n.active;
    t->expires = expires;
    node_add(&t->n, jiffies_to_abs_ns(expires));
    return was;
}
int del_timer(struct timer_list *t)
{
    int was = t->n.active;
    node_remove(&t->n);
    return was;
}

static void fa_collect(void);
/* ---- deferred work / wake flag ------------------------------------------- */
static struct list_head g_work = LIST_HEAD_INIT(g_work);
static int g_wake;

int schedule_work(struct work_struct *w)
{
    if (w->queued)
        return 0;
    w->queued = 1;
    list_add_tail(&w->link, &g_work);
    return 1;
}
int kc_run_work(void)
{
    int n = 0;
    while (!list_empty(&g_work)) {
        struct work_struct *w = list_entry(g_work.next, struct work_struct, link);
        list_del_init(&w->link);
        w->queued = 0;
        if (w->func)
            w->func(w);
        n++;
    }
    fa_collect();
    return n;
}
void kc_wake(void) { g_wake = 1; }
int kc_take_wake(void) { int w = g_wake; g_wake = 0; return w; }

/* ---- sessions as struct file, notifications as fasync -------------------- */
void kc_set_current(int tgid, int tid) { kc_current.tgid = tgid; kc_current.pid = tid; }

void kc_file_init(struct file *f)
{
    unsigned int gen = f->gen;           /* keep the generation: old fasync nodes stay dead */
    memset(f, 0, sizeof *f);
    f->gen = gen;
}
void kc_file_invalidate(struct file *f) { f->gen++; f->f_owner.pid = f->f_owner.tgid = 0; }

void f_setown(struct file *filp, int pid, int force)
{
    (void)force;
    filp->f_owner.pid  = pid;             /* the registering thread, as in the kernel */
    filp->f_owner.tgid = kc_current.tgid;
}

/* Removed nodes are freed later, like the kernel's RCU-deferred free: callers
 * such as fiomsg_rx_notify() read ->fa_next of a node they just removed. */
static struct fasync_struct *g_fa_grave;
static void fa_bury(struct fasync_struct *e) { e->grave = g_fa_grave; g_fa_grave = e; }
static void fa_collect(void)
{
    while (g_fa_grave) {
        struct fasync_struct *e = g_fa_grave;
        g_fa_grave = e->grave;
        free(e);
    }
}

int fasync_helper(int fd, struct file *filp, int on, struct fasync_struct **fp)
{
    (void)fd;
    struct fasync_struct **pp;
    for (pp = fp; *pp; pp = &(*pp)->fa_next) {
        struct fasync_struct *e = *pp;
        if (e->fa_file == filp && e->fa_gen == filp->gen) {
            if (!on) {
                *pp = e->fa_next;
                fa_bury(e);
            }
            return 1;
        }
    }
    if (!on)
        return 0;
    struct fasync_struct *n = calloc(1, sizeof *n);
    if (!n)
        return -ENOMEM;
    n->fa_file = filp;
    n->fa_gen = filp->gen;
    n->fa_next = *fp;
    *fp = n;
    return 1;
}

void kill_fasync(struct fasync_struct **fp, int sig, int band)
{
    (void)band;
    for (struct fasync_struct *e = *fp; e; e = e->fa_next) {
        if (e->fa_gen != e->fa_file->gen || e->fa_file->f_owner.tgid <= 0)
            continue;                     /* session has gone away */
        int s = e->fa_file->f_owner.signum ? e->fa_file->f_owner.signum : sig;
        /* The driver stores FIO_SIGIO as SIGRTMIN + 4 and, in the kernel, SIGRTMIN is 32: applications
         * written for it (fioapi_test hard-codes 36) receive signal 36.  In user space SIGRTMIN is the
         * libc's (34 on glibc, so the macro is 38), and an unhandled real-time signal kills its target.
         * Send the number the application expects: the same offset from the KERNEL's SIGRTMIN. */
        if (s >= SIGRTMIN && s <= SIGRTMAX)
            s = KC_KERNEL_SIGRTMIN + (s - SIGRTMIN);
        syscall(SYS_tgkill, e->fa_file->f_owner.tgid, e->fa_file->f_owner.pid, s);
    }
}

void kc_fasync_prune(struct fasync_struct **fp)
{
    struct fasync_struct **pp = fp;
    while (*pp) {
        struct fasync_struct *e = *pp;
        if (e->fa_gen != e->fa_file->gen) {
            *pp = e->fa_next;
            fa_bury(e);
        } else {
            pp = &e->fa_next;
        }
    }
}
