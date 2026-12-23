/*
 * gpio_user.c - the GPIO side of fiodrvr.c's fio_probe(), for the user-space daemon.
 *
 * The kernel module looked up two lines through the device tree:
 *     "fiodriver"  input   LOW  => NEMA TS2-1 controller
 *     "faultmon"   output  driven by fioman_ts_fault_monitor_set() (FAULTMON_GPIO)
 * and fioman.c uses only `struct gpio_desc *faultmon_gpiod` plus gpiod_set_value*().
 * Here the lines are found by NAME across /dev/gpiochip*, or given as "chipN:offset", and driven
 * through the kernel's GPIO character-device uAPI (v1), which needs no library.
 *
 *   FIOMAN_GPIO=none|mock       none: no fault-monitor GPIO; mock: pretend to be a TS2-1 controller
 *   FIOMAN_GPIO_TYPE=<spec>     the "fiodriver" input line   (default: line named "fiodriver")
 *   FIOMAN_GPIO_FAULTMON=<spec> the "faultmon" output line   (default: line named "faultmon")
 *       <spec> is a gpio line name, or "gpiochip0:17" / "0:17" (chip:offset)
 *   FIOMAN_GPIO_TYPE_ACTIVE_LOW=1, FIOMAN_GPIO_FAULTMON_ACTIVE_LOW=1   device-tree GPIO_ACTIVE_LOW
 *   FIOMAN_GPIO_MOCK_FILE=<path>   mock only: append "faultmon=<0|1>" for every write (for tests)
 *
 * Built with -idirafter so the SYSTEM <linux/gpio.h> is found, not the kernel-compat stub.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/gpio.h>

#include "fio_gpio.h"
#include "fioman_gpio.h"

extern void kc_printk(const char *fmt, ...);

struct gpio_desc {
    int  fd;                    /* line handle, -1 for the mock */
    int  mock;
    char label[16];
};

struct gpio_desc *faultmon_gpiod;

int gpiod_cansleep(const struct gpio_desc *d) { (void)d; return 0; }

static void mock_log(const struct gpio_desc *d, int value)
{
    const char *path = getenv("FIOMAN_GPIO_MOCK_FILE");
    kc_printk("fioman gpio: %s <- %d\n", d->label, value);
    if (path) {
        FILE *f = fopen(path, "a");
        if (f) {
            fprintf(f, "%s=%d\n", d->label, value);
            fclose(f);
        }
    }
}

void gpiod_set_value(struct gpio_desc *d, int value)
{
    if (!d)
        return;
    if (d->mock) {
        mock_log(d, value ? 1 : 0);
        return;
    }
    struct gpiohandle_data data;
    memset(&data, 0, sizeof data);
    data.values[0] = value ? 1 : 0;
    if (ioctl(d->fd, GPIOHANDLE_SET_LINE_VALUES_IOCTL, &data) < 0)
        fprintf(stderr, "fioman: gpio %s: set value failed: %s\n", d->label, strerror(errno));
}

void gpiod_set_value_cansleep(struct gpio_desc *d, int value) { gpiod_set_value(d, value); }

/* ---- line lookup ------------------------------------------------------------------ */

static int open_chip(const char *chip)           /* "gpiochip0", "0" or "/dev/gpiochip0" */
{
    char path[64];
    if (chip[0] == '/')
        snprintf(path, sizeof path, "%s", chip);
    else if (!strncmp(chip, "gpiochip", 8))
        snprintf(path, sizeof path, "/dev/%s", chip);
    else
        snprintf(path, sizeof path, "/dev/gpiochip%s", chip);
    return open(path, O_RDWR | O_CLOEXEC);
}

/* Returns an open chip fd and sets *offset, or -1. */
static int find_line(const char *spec, unsigned *offset)
{
    const char *colon = strrchr(spec, ':');
    if (colon && colon != spec) {
        char chip[48];
        snprintf(chip, sizeof chip, "%.*s", (int)(colon - spec), spec);
        *offset = (unsigned)strtoul(colon + 1, NULL, 10);
        return open_chip(chip);
    }
    for (int c = 0; c < 32; c++) {                /* search every chip for a line with this name */
        char num[8];
        snprintf(num, sizeof num, "%d", c);
        int fd = open_chip(num);
        if (fd < 0)
            continue;
        struct gpiochip_info ci;
        if (ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &ci) == 0) {
            for (unsigned i = 0; i < ci.lines; i++) {
                struct gpioline_info li;
                memset(&li, 0, sizeof li);
                li.line_offset = i;
                if (ioctl(fd, GPIO_GET_LINEINFO_IOCTL, &li) == 0 && !strcmp(li.name, spec)) {
                    *offset = i;
                    return fd;
                }
            }
        }
        close(fd);
    }
    return -1;
}

static struct gpio_desc *request_line(const char *spec, const char *label, int output, int initial,
                                      int active_low)
{
    unsigned off = 0;
    int chip = find_line(spec, &off);
    if (chip < 0)
        return NULL;
    struct gpiohandle_request rq;
    memset(&rq, 0, sizeof rq);
    rq.lineoffsets[0] = off;
    rq.lines = 1;
    rq.flags = (output ? GPIOHANDLE_REQUEST_OUTPUT : GPIOHANDLE_REQUEST_INPUT) |
               (active_low ? GPIOHANDLE_REQUEST_ACTIVE_LOW : 0);
    rq.default_values[0] = initial;
    snprintf(rq.consumer_label, sizeof rq.consumer_label, "fioman");
    int r = ioctl(chip, GPIO_GET_LINEHANDLE_IOCTL, &rq);
    int e = errno;
    close(chip);
    if (r < 0) {
        fprintf(stderr, "fioman: gpio '%s': cannot request line: %s\n", spec, strerror(e));
        return NULL;
    }
    struct gpio_desc *d = calloc(1, sizeof *d);
    if (!d) {
        close(rq.fd);
        return NULL;
    }
    d->fd = rq.fd;
    snprintf(d->label, sizeof d->label, "%s", label);
    return d;
}

static int get_value(struct gpio_desc *d)
{
    struct gpiohandle_data data;
    memset(&data, 0, sizeof data);
    if (ioctl(d->fd, GPIOHANDLE_GET_LINE_VALUES_IOCTL, &data) < 0)
        return -1;
    return data.values[0];
}

static void put_line(struct gpio_desc *d)
{
    if (d && d->fd >= 0)
        close(d->fd);
    free(d);
}

/* ---- fio_probe() ------------------------------------------------------------------ */

void fioman_gpio_init(void)
{
    const char *mode = getenv("FIOMAN_GPIO");

    if (mode && !strcmp(mode, "none"))
        return;

    if (mode && !strcmp(mode, "mock")) {              /* behave like a TS2-1 controller */
        struct gpio_desc *d = calloc(1, sizeof *d);
        if (!d)
            return;
        d->fd = -1;
        d->mock = 1;
        snprintf(d->label, sizeof d->label, "faultmon");
        faultmon_gpiod = d;
        gpiod_set_value(d, 0);                        /* the probe drives it low */
        return;
    }

    const char *tspec = getenv("FIOMAN_GPIO_TYPE");
    const char *fspec = getenv("FIOMAN_GPIO_FAULTMON");
    struct gpio_desc *type = request_line(tspec ? tspec : "fiodriver", "fiodriver", 0, 0,
                                          getenv("FIOMAN_GPIO_TYPE_ACTIVE_LOW") != NULL);
    if (!type)
        return;                                       /* no such line: not a TS2-1 board, or no GPIO */
    int v = get_value(type);
    put_line(type);
    if (v != 0)
        return;                                       /* high: not NEMA TS2-1 */

    faultmon_gpiod = request_line(fspec ? fspec : "faultmon", "faultmon", 1, 0,
                                  getenv("FIOMAN_GPIO_FAULTMON_ACTIVE_LOW") != NULL);
    if (!faultmon_gpiod)
        fprintf(stderr, "fioman: faultmon gpio request failed\n");
    else
        fprintf(stderr, "fioman: faultmon gpio enabled\n");
}

void fioman_gpio_exit(void)
{
    put_line(faultmon_gpiod);
    faultmon_gpiod = NULL;
}
