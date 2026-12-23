/*
 * kcompat.h - just enough of the Linux kernel API to build the APIRI fio driver
 *             sources (fioman.c, fiomsg.c, fioframe.c) in user space.
 *
 * Execution model: the daemon is SINGLE-THREADED.  Requests from shared memory,
 * "kernel" timers, deferred work and notifications are all run from one event
 * loop, so the kernel's locks (spinlocks, semaphores) are no-ops here.  This
 * also removes the races the reference code admits to ("NO LOCKING IS IN PLACE").
 */
#ifndef KCOMPAT_H
#define KCOMPAT_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/time.h>

/* kernel-style ioctl macros take a *type* and apply sizeof to it */
#undef _IO
#undef _IOR
#undef _IOW
#undef _IOWR
#define _IO(t, n)       _IOC(_IOC_NONE, (t), (n), 0)
#define _IOR(t, n, s)   _IOC(_IOC_READ, (t), (n), sizeof(s))
#define _IOW(t, n, s)   _IOC(_IOC_WRITE, (t), (n), sizeof(s))
#define _IOWR(t, n, s)  _IOC(_IOC_READ | _IOC_WRITE, (t), (n), sizeof(s))
struct inode { int unused; };

/* ---- basic types / attributes ------------------------------------------ */
typedef uint8_t  u8;   typedef uint16_t u16;  typedef uint32_t u32;  typedef uint64_t u64;
typedef int8_t   s8;   typedef int16_t  s16;  typedef int32_t  s32;  typedef int64_t  s64;
#define __user
#define __init
#define __exit
#define likely(x)   __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#ifndef container_of
#define container_of(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
#endif
#define max(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a > _b ? _a : _b; })
#define min(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a < _b ? _a : _b; })

#define ERESTARTSYS 512
#define GFP_KERNEL  0
#define GFP_ATOMIC  0

/* ---- printk: silent unless FIOMAN_DEBUG is set --------------------------- */
#define KERN_EMERG   ""
#define KERN_ALERT   ""
#define KERN_CRIT    ""
#define KERN_ERR     ""
#define KERN_WARNING ""
#define KERN_NOTICE  ""
#define KERN_INFO    ""
#define KERN_DEBUG   ""
void kc_printk(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define printk(...)   kc_printk(__VA_ARGS__)
#define pr_debug(...) do { if (0) kc_printk(__VA_ARGS__); } while (0)
#define pr_info(...)  kc_printk(__VA_ARGS__)
#define pr_err(...)   kc_printk(__VA_ARGS__)

/* ---- memory -------------------------------------------------------------- */
#define kmalloc(sz, fl)  malloc(sz)
#define kzalloc(sz, fl)  calloc(1, (sz))
#define kfree(p)         free(p)

#define MAX_ERRNO 4095
static inline void *ERR_PTR(long e)      { return (void *)e; }
static inline long  PTR_ERR(const void *p) { return (long)p; }
static inline int   IS_ERR(const void *p) { return (unsigned long)p >= (unsigned long)-MAX_ERRNO; }
static inline int   IS_ERR_OR_NULL(const void *p) { return !p || IS_ERR(p); }

/* ---- user memory: the "user" pointers are slot->data, plain memory here -- */
#define copy_to_user(to, from, n)   ({ memcpy((to), (from), (n)); 0UL; })
#define copy_from_user(to, from, n) ({ memcpy((to), (from), (n)); 0UL; })
#define __copy_to_user(to, from, n)   copy_to_user((to), (from), (n))
#define __copy_from_user(to, from, n) copy_from_user((to), (from), (n))
#define __put_user(x, ptr)          put_user((x), (ptr))
#define __get_user(x, ptr)          get_user((x), (ptr))
#define put_user(x, ptr)            ({ *(ptr) = (x); 0; })
#define get_user(x, ptr)            ({ (x) = *(ptr); 0; })

/* ---- locking: single-threaded daemon, so no-ops -------------------------- */
typedef struct { int unused; } spinlock_t;
#define spin_lock_init(l)             do { (void)(l); } while (0)
#define spin_lock(l)                  do { (void)(l); } while (0)
#define spin_unlock(l)                do { (void)(l); } while (0)
#define spin_lock_irqsave(l, f)       do { (void)(l); (f) = 0; } while (0)
#define spin_unlock_irqrestore(l, f)  do { (void)(l); (void)(f); } while (0)
struct semaphore { int count; };
#define sema_init(s, v)    do { (s)->count = (v); } while (0)
#define down(s)            do { (void)(s); } while (0)
#define up(s)              do { (void)(s); } while (0)
#define down_interruptible(s) ({ (void)(s); 0; })

/* ---- list.h -------------------------------------------------------------- */
struct list_head { struct list_head *next, *prev; };
#define LIST_HEAD_INIT(n) { &(n), &(n) }
#define LIST_HEAD(n) struct list_head n = LIST_HEAD_INIT(n)
static inline void INIT_LIST_HEAD(struct list_head *l) { l->next = l; l->prev = l; }
static inline void __list_add(struct list_head *n, struct list_head *p, struct list_head *x)
{ x->prev = n; n->next = x; n->prev = p; p->next = n; }
static inline void list_add(struct list_head *n, struct list_head *h)      { __list_add(n, h, h->next); }
static inline void list_add_tail(struct list_head *n, struct list_head *h) { __list_add(n, h->prev, h); }
static inline void __list_del(struct list_head *p, struct list_head *x)    { x->prev = p; p->next = x; }
static inline void list_del(struct list_head *e)      { __list_del(e->prev, e->next); e->next = e->prev = NULL; }
static inline void list_del_init(struct list_head *e) { __list_del(e->prev, e->next); INIT_LIST_HEAD(e); }
static inline int  list_empty(const struct list_head *h) { return h->next == h; }
#define list_entry(ptr, type, member) container_of(ptr, type, member)
#define list_for_each(pos, head) for (pos = (head)->next; pos != (head); pos = pos->next)
#define list_for_each_safe(pos, n, head) \
    for (pos = (head)->next, n = pos->next; pos != (head); pos = n, n = pos->next)

/* ---- kfifo (FIOMAN_FIFO_* in fioman.h uses the >= 2.6.33 flavour) -------- */
struct kfifo { unsigned char *buf; unsigned int size, in, out; };
int  kfifo_alloc(struct kfifo *f, unsigned int size, int gfp);
void kfifo_free(struct kfifo *f);
unsigned int kfifo_in(struct kfifo *f, const void *buf, unsigned int len);
unsigned int kfifo_out(struct kfifo *f, void *buf, unsigned int len);
static inline unsigned int kfifo_len(struct kfifo *f)   { return f->in - f->out; }
static inline unsigned int kfifo_avail(struct kfifo *f) { return f->size - (f->in - f->out); }

/* ---- time ---------------------------------------------------------------- */
#define HZ 1000
#define NSEC_PER_SEC  1000000000LL
#define NSEC_PER_MSEC 1000000LL
#define NSEC_PER_USEC 1000LL
#define MSEC_PER_SEC  1000L
typedef s64 ktime_t;                                    /* a plain integer since Linux 3.15 */
int64_t kc_now_ns(void);                                /* CLOCK_MONOTONIC */
static inline ktime_t ktime_get(void)                   { return kc_now_ns(); }
static inline ktime_t ktime_add_ns(ktime_t a, u64 ns)   { return a + (s64)ns; }
static inline ktime_t ktime_add_us(ktime_t a, u64 us)   { return a + (s64)us * 1000; }
static inline ktime_t ktime_add_ms(ktime_t a, u64 ms)   { return a + (s64)ms * 1000000; }
static inline ktime_t ktime_sub(ktime_t a, ktime_t b)   { return a - b; }
static inline int     ktime_equal(ktime_t a, ktime_t b) { return a == b; }
static inline s64     ktime_to_ns(ktime_t a)            { return a; }
static inline s64     ktime_to_ms(ktime_t a)            { return a / 1000000; }
static inline ktime_t ms_to_ktime(u64 ms)               { return (s64)ms * 1000000; }

unsigned long kc_jiffies(void);                         /* HZ = 1000 */
#define jiffies kc_jiffies()
#define msecs_to_jiffies(m) ((unsigned long)(m))
#define do_gettimeofday(tv) gettimeofday((tv), NULL)
static inline void time_to_tm(time_t t, int offset, struct tm *r) { time_t x = t + offset; gmtime_r(&x, r); }

/* returned by the (patched) blocking read when no response frame is ready yet */
#define FIOMAN_WOULD_BLOCK (-1000)

/* ---- timers: one engine, run from the daemon's event loop ---------------- */
struct kc_timer_node {
    struct list_head link;
    int64_t expires_ns;
    int active;
    void (*fire)(struct kc_timer_node *);
};
enum hrtimer_restart { HRTIMER_NORESTART = 0, HRTIMER_RESTART };
enum hrtimer_mode { HRTIMER_MODE_ABS = 0, HRTIMER_MODE_REL };
struct hrtimer {
    struct kc_timer_node n;
    enum hrtimer_restart (*function)(struct hrtimer *);
};
void hrtimer_init(struct hrtimer *t, int clock, enum hrtimer_mode mode);
int  hrtimer_start_range_ns(struct hrtimer *t, ktime_t when, unsigned long slack, enum hrtimer_mode mode);
int  hrtimer_cancel(struct hrtimer *t);

struct timer_list {
    struct kc_timer_node n;
    unsigned long expires;
    void (*function)(struct timer_list *);
};
void kc_timer_setup(struct timer_list *t, void (*fn)(struct timer_list *));
#define timer_setup(t, fn, flags)  kc_timer_setup((t), (fn))
#define from_timer(var, callback_timer, field) \
    container_of(callback_timer, __typeof__(*(var)), field)
void add_timer(struct timer_list *t);
int  mod_timer(struct timer_list *t, unsigned long expires);
int  del_timer(struct timer_list *t);
#define del_timer_sync(t) del_timer(t)
static inline int timer_pending(const struct timer_list *t) { return t->n.active; }

/* deferred work */
struct work_struct { struct list_head link; void (*func)(struct work_struct *); int queued; };
#define INIT_WORK(w, f) do { INIT_LIST_HEAD(&(w)->link); (w)->func = (f); (w)->queued = 0; } while (0)
int schedule_work(struct work_struct *w);

/* wait queues: nothing sleeps; waking just tells the loop to re-run parked reads */
typedef struct { int unused; } wait_queue_head_t;
#define init_waitqueue_head(q)    do { (void)(q); } while (0)
void kc_wake(void);
#define wake_up_interruptible(q)  do { (void)(q); kc_wake(); } while (0)

/* ---- struct file / fasync: a "file" is one client session ---------------- */
struct task_struct { int pid; int tgid; };
extern struct task_struct kc_current;
#define current (&kc_current)

struct file {
    void *private_data;
    struct { int pid; int tgid; int signum; } f_owner;
    unsigned int gen;                 /* bumped when the session ends */
};
/* SIGRTMIN of the Linux kernel itself (libcs reserve some real-time signals and move theirs up) */
#define KC_KERNEL_SIGRTMIN 32
struct fasync_struct { struct fasync_struct *fa_next; struct file *fa_file; unsigned int fa_gen; struct fasync_struct *grave; };
void f_setown(struct file *filp, int pid, int force);
int  fasync_helper(int fd, struct file *filp, int on, struct fasync_struct **fp);
void kill_fasync(struct fasync_struct **fp, int sig, int band);
/* userspace-only: drop entries whose session has ended (see fioman-userspace.patch) */
void kc_fasync_prune(struct fasync_struct **fp);

/* ---- GPIO: the kernel's descriptor API, backed by the gpio character device (gpio_user.c) ---- */
struct gpio_desc;
int  gpiod_cansleep(const struct gpio_desc *d);
void gpiod_set_value(struct gpio_desc *d, int value);
void gpiod_set_value_cansleep(struct gpio_desc *d, int value);

/* ---- event-loop hooks (kcompat.c) ---------------------------------------- */
int      kc_run_timers(void);            /* fire due timers, returns count */
int64_t  kc_next_timer_ns(void);         /* absolute CLOCK_MONOTONIC ns, or -1 */
int      kc_run_work(void);
int      kc_take_wake(void);             /* returns and clears the wake flag */
void     kc_set_current(int tgid, int tid);
void     kc_file_init(struct file *f);
void     kc_file_invalidate(struct file *f);   /* session gone: stop signalling it */

#endif /* KCOMPAT_H */
