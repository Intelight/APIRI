/*
 * sdlc_user.c - user-space implementation of the sdlc_kernel_* API that
 *               fiomsg.c expects from the ATC serial driver.
 *
 * Two back ends, chosen at run time:
 *
 *   real  (default)  character device per port; see ASSUMPTIONS.
 *   mock  (FIOMAN_SDLC=mock)  loopback "FIOD": answers every request frame N
 *         with a correctly sized response frame N+128.  For bring-up and tests.
 *
 * Real back end - matches the userspace port of fiomsg_port_open():
 *   * ports are /dev/sp3s, /dev/sp5s, /dev/sp8s  (printf(FIOMAN_SDLC_DEV, channel), "/dev/sp%ds")
 *   * opened O_RDWR | O_NONBLOCK
 *   * configured with ioctl(fd, ATC_SPXS_WRITE_CONFIG, &config) - the command number is passed
 *     straight to ioctl(), exactly as the userspace fiomsg.c does
 *   * nextfio's fiomsg.c already requests ATC_CONTINUOUS transmit-clock mode (the original APIRI
 *     asked for ATC_GATED); FIOMAN_SDLC_CLOCK=gated|continuous overrides it if ever needed
 *   * every other ioctl (TIOCMGET, used for the TS2 port 1 disable pin) is passed through untouched
 * Still an assumption (the port_open diff does not show the read/write side): read() returns one
 * complete frame (addr,ctrl,frame_no,data...) without CRC and returns 0 / EAGAIN when idle.
 */
#define _GNU_SOURCE
#include <kcompat.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#include "fioman.h"
#include "fiomsg.h"
#include "fioframe.h"

/* atc_spxs.h defines a variable in the header, so fiomsg.o already owns it and we must not include
 * it a second time; the 4-byte config layout is mirrored in sdlc_kernel_ioctl(). */
#ifndef FIOMAN_SDLC_CFG_IOCTL
#define FIOMAN_SDLC_CFG_IOCTL 0                 /* ATC_SPXS_WRITE_CONFIG */
#endif


#define RSP_DEPTH 256

struct sdlc_ctx {
    int mock;
    int fd;
    int channel;
    /* Responses queue up in order, like frames in a real serial driver's rx fifo.  The fork's driver
     * sends the output frame (51) in bursts at a much higher rate than the poll frames, so this must
     * be deep: a shallow queue silently drops the poll responses behind the burst. */
    uint8_t (*rsp)[1024];                       /* RSP_DEPTH entries, allocated on open */
    int rsp_len[RSP_DEPTH];
    unsigned rsp_head, rsp_tail;
};

static int use_mock(void)
{
    static int m = -1;
    if (m < 0) {
        const char *e = getenv("FIOMAN_SDLC");
        m = (e && !strcmp(e, "mock")) ? 1 : 0;
    }
    return m;
}

/* Size of the response frame the driver allocated for `frame_no`, or 0. */
static int mock_rx_size(int frame_no)
{
    switch (frame_no) {
#define R(n) case FIOMAN_FRAME_NO_##n: return FIOMAN_FRAME_NO_##n##_SIZE;
#include "mock_frames.h"        /* generated from fioframe.h by the Makefile: R(128) R(129) ... */
#undef R
    }
    return 0;
}

void *sdlc_kernel_open(int channel)
{
    struct sdlc_ctx *c = calloc(1, sizeof *c);
    if (!c)
        return ERR_PTR(-ENOMEM);
    c->channel = channel;
    c->fd = -1;
    if (use_mock()) {
        c->mock = 1;
        c->rsp = calloc(RSP_DEPTH, sizeof *c->rsp);
        if (!c->rsp) {
            free(c);
            return ERR_PTR(-ENOMEM);
        }
        return c;
    }
    const char *fmt = getenv("FIOMAN_SDLC_DEV");
    char path[64];
    snprintf(path, sizeof path, fmt ? fmt : "/dev/sp%ds", channel);
    c->fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (c->fd < 0) {
        int e = errno;
        free(c);
        return ERR_PTR(-e);
    }
    return c;
}

int sdlc_kernel_close(void *context)
{
    struct sdlc_ctx *c = context;
    if (c->fd >= 0)
        close(c->fd);
    free(c->rsp);
    free(c);
    return 0;
}

int sdlc_kernel_ioctl(void *context, int command, unsigned long parameters)
{
    struct sdlc_ctx *c = context;

    if (c->mock) {
        if (command == TIOCMGET) {              /* TS2 port 1 disable pin = DCD (fioman_ts2_port1_state) */
            const char *e = getenv("FIOMAN_SDLC_MOCK_DCD");
            *(int *)parameters = (e && atoi(e) == 0) ? 0 : TIOCM_CAR;
        }
        return 0;
    }

    if (command == FIOMAN_SDLC_CFG_IOCTL) {
        /* mirrors atc_spxs_config_t: protocol, baud, transmit_clock_source, transmit_clock_mode.
         * nextfio's fiomsg.c already asks for ATC_CONTINUOUS; FIOMAN_SDLC_CLOCK=gated|continuous
         * forces the last byte if a platform needs the other one. */
        unsigned char cfg[4];
        memcpy(cfg, (const void *)parameters, sizeof cfg);
        const char *mode = getenv("FIOMAN_SDLC_CLOCK");
        if (mode && !strcmp(mode, "gated"))
            cfg[3] = 0;
        else if (mode && !strcmp(mode, "continuous"))
            cfg[3] = 1;
        return ioctl(c->fd, command, cfg) < 0 ? -errno : 0;
    }

    /* anything else (TIOCMGET, ...) goes to the device untouched, result and all */
    return ioctl(c->fd, command, (void *)parameters) < 0 ? -errno : 0;
}

size_t sdlc_kernel_write(void *context, const void *buf, size_t count)
{
    struct sdlc_ctx *c = context;
    if (!c->mock) {
        ssize_t n = write(c->fd, buf, count);
        return (size_t)(n < 0 ? -errno : n);
    }
    /* mock FIOD: request frame N -> response frame N+128 of the defined size */
    const uint8_t *req = buf;
    if (count >= 3) {
        static int drop = -2, extra = -1, forced = -1, silent = -1;
        if (drop == -2) {                       /* robustness knobs, read once */
            const char *e;
            silent = (e = getenv("FIOMAN_SDLC_MOCK_SILENT")) ? atoi(e) : -1; /* nothing answers on this channel (3, 5, 8) */
            drop   = (e = getenv("FIOMAN_SDLC_MOCK_DROP")) ? atoi(e) : -1;   /* never answer this rx frame (NB: on an in-order line
                                                                                one missing reply shifts every later poll) */
            extra  = (e = getenv("FIOMAN_SDLC_MOCK_EXTRA")) ? atoi(e) : 0;   /* reply n bytes too long */
            forced = (e = getenv("FIOMAN_SDLC_MOCK_LEN")) ? atoi(e) : -1;    /* reply exactly n bytes */
        }
        int rn = req[2] + 128;
        int defined = mock_rx_size(rn);
        int sz = forced >= 0 ? forced : defined + extra;
        kc_printk("sdlc mock: tx len=%zu addr=%u frame=%u -> response %d (%d bytes)\n",
                  count, req[0], req[2], rn, sz);
        if (defined >= 3 && rn != drop && c->channel != silent && sz > 0 && sz <= (int)sizeof c->rsp[0] &&
            c->rsp_tail - c->rsp_head < RSP_DEPTH) {
            unsigned slot = c->rsp_tail % RSP_DEPTH;
            uint8_t *r = c->rsp[slot];
            memset(r, 0, sz);
            for (int i = 0; i < sz; i++)        /* addr, control, frame_no, then a recognisable payload */
                r[i] = i == 0 ? req[0] : i == 1 ? 0x13 : i == 2 ? (uint8_t)rn : (uint8_t)(0x40 + i);
            c->rsp_len[slot] = sz;
            c->rsp_tail++;
        }
    }
    return count;
}

int sdlc_kernel_read(void *context, void *buf, size_t count)
{
    struct sdlc_ctx *c = context;
    if (!c->mock) {
        ssize_t n = read(c->fd, buf, count);
        return n < 0 ? 0 : (int)n;              /* EAGAIN etc: nothing to read */
    }
    if (c->rsp_head == c->rsp_tail) {
        kc_printk("sdlc mock: read -> empty\n");
        return 0;
    }
    unsigned i = c->rsp_head % RSP_DEPTH;
    int n = c->rsp_len[i];
    kc_printk("sdlc mock: read -> frame %u, %u queued\n", c->rsp[i][2], c->rsp_tail - c->rsp_head);
    if ((size_t)n > count)
        n = (int)count;
    memcpy(buf, c->rsp[i], n);
    c->rsp_head++;
    return n;
}
