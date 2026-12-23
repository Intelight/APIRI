# fioman as a user-space daemon over shared memory - Intelight/APIRI `nextfio`

Server side of the shared-memory FIO transport, derived from `Intelight/APIRI` branch `nextfio`
(`fio/src/fiodriver`).  The client side is `../fio_shm_client.c`, a drop-in implementation of `fio.h`.

**Install:** unpack as `APIRI/fio/src/fio_shm/` (next to `fiodriver/` and `fioapi/`), then

    cd fio/src/fio_shm/daemon && make check          # no variables needed

For another layout: `make FIODRIVER=<...>/fiodriver FIOAPI=<...>/fioapi SHM=<...>/fio_shm check`.
Cross build: `make CC=powerpc-linux-gnu-gcc fioman` (run the tests on the target or an emulator;
`FIOMAN_LAUNCH="exec qemu-ppc -L <sysroot> ./fioman"` tells `test_fioman` how to start the daemon).

## Approach

`fioman_ioctl()` is already a one-to-one dispatcher onto the real handlers, so nothing is rewritten:

| piece | what it is |
|---|---|
| `fioman.c`, `fiomsg.c`, `fioframe.c` | **the nextfio sources, compiled as they are** (plus two small patches) |
| `fiomsg-rx-length-check.patch` | 18 lines: fixes a heap overflow in the driver (below) |
| `fioman-userspace.patch` | 19 lines: non-blocking `frame_read` hook, notification pruning |
| `compat/` | kernel-API shim: lists, kfifo, hrtimer, `timer_setup`/`from_timer`, work, fasync, `copy_*_user`, `ktime_t` as `s64`, GPIO descriptor type |
| `fioman_shm.c` | shm front end: slot -> `FIO_IOC_*` struct -> `fioman_ioctl()` |
| `fioman_main.c` | single-threaded event loop (requests, timers, work, parked reads) |
| `gpio_user.c` | the GPIO half of the module's `fio_probe()` |
| `sdlc_user.c` | `sdlc_kernel_*` over `/dev/spNs`, or a mock FIOD for tests |

One thread means the driver's locks are no-ops and its timer callbacks can never race a request.
The patches are applied to a *copy* under `build/`; your tree is not modified.  They apply in order with
fuzz forbidden (`patch -F0`).  `fioframe.c` is built from that copy too: it allocates with
`sizeof(FIOMSG_RX_FRAME)`, and a quoted `#include` would otherwise find the *unpatched* header next to it.

## What nextfio changed, and how it is handled

| nextfio change | handled by |
|---|---|
| `fio_fiod_frame_read()` lost its `timeout` argument (never blocks) | client matches the 6-argument form; `timeout == 0` still means "-ETIMEDOUT at once" in the daemon. Extension `fio_fiod_frame_read_wait()` (`fio_shm_ext.h`) keeps timed, non-polling waits |
| new `fio_ts2_port1_state()`, `fio_fiod_wd_rate_set()` (behind `TS2_PORT1_STATE` / `NEW_WATCHDOG`) | protocol ops added (ABI 2), client + dispatcher. Like the fork's `fio.c`, the library defines both macros itself; **apps need `-DNEW_WATCHDOG -DTS2_PORT1_STATE` to see the prototypes** |
| `fioman_ts2_port1_state()` calls `sdlc_kernel_ioctl(ctx, TIOCMGET, ...)` | every ioctl except the config write is passed through to the device untouched |
| fault-monitor GPIO (`FAULTMON_GPIO`), acquired in the module's probe | `gpio_user.c` (see below) |
| `timer_setup()`/`from_timer()`, `ktime_t` is `s64`, `copy_from_user` of the ioctl argument | `compat/` (old `init_timer` API is no longer supported there) |
| new receive frames 152, 208-211 | the mock device's frame table is generated from `fioframe.h` |
| library string `"Intelight, 2.01, 2.17"` | client |

## GPIO (`gpio_user.c`)

Replaces `fio_probe()`: read the **"fiodriver"** input line; only if it is **low** (NEMA TS2-1) acquire the
**"faultmon"** output and drive it low.  `fioman.c` is unchanged and sees `faultmon_gpiod` as before.
Lines are found by name across `/dev/gpiochip*` (device-tree `gpio-line-names`), or given as `chip:offset`.
It uses the kernel GPIO character-device uAPI (v1), so there is no libgpiod dependency.

| variable | meaning |
|---|---|
| `FIOMAN_GPIO=none\|mock` | `none`: no fault-monitor GPIO.  `mock`: act as a TS2-1 board; log writes to `FIOMAN_GPIO_MOCK_FILE` |
| `FIOMAN_GPIO_TYPE`, `FIOMAN_GPIO_FAULTMON` | line name, or `gpiochip0:17` |
| `FIOMAN_GPIO_TYPE_ACTIVE_LOW`, `FIOMAN_GPIO_FAULTMON_ACTIVE_LOW` | set if the device tree says `GPIO_ACTIVE_LOW` |

## Serial ports (`sdlc_user.c`)

`/dev/sp3s|sp5s|sp8s`, `O_RDWR|O_NONBLOCK`, `ioctl(fd, ATC_SPXS_WRITE_CONFIG, &config)` (nextfio already asks
for `ATC_CONTINUOUS`; `FIOMAN_SDLC_CLOCK=gated|continuous` overrides).  `FIOMAN_SDLC_DEV` changes the path
format.  `FIOMAN_SDLC=mock` selects a loopback FIOD (knobs: `_MOCK_DROP`, `_MOCK_EXTRA`, `_MOCK_LEN`, `_MOCK_DCD`).

## Troubleshooting: `fio_register()` fails with "Protocol error" (`EPROTO`)

The client found a shared-memory header that does not match the one it was compiled with.  Since this
version the client says exactly what differs, once per process, on stderr (`FIO_SHM_QUIET=1` silences it):

    fio_shm: this program and the running fioman were built differently (daemon/client: format version 1/2,
    struct size 135296/135232, slots 32/32, slot bytes 4096/4096). Rebuild both ...

Left is the **daemon's** value, right is the **client's**.  Typical causes, most likely first:

1. **An older `fioman` is still running** (or `/dev/shm/fioapi` was left by one) while the client library is
   new, or the reverse.  Stop `fioman`, `rm -f /dev/shm/fioapi`, start the new `fioman`.  Check *both*
   binaries on the target are from the same build.
2. **Client and daemon built with different `FIO_SHM_NSLOTS` / `FIO_SHM_DATA`**, or by different toolchains
   (a different libc changes `sizeof(sem_t)`, hence the struct size).  Rebuild both together.
3. The client was built for another architecture than the daemon.

To look at the live header yourself (5 native-endian 32-bit words: magic, format version, struct size,
slots, slot bytes):

    od -A d -t u4 -N 20 /dev/shm/fioapi

Expected for this version: `1330202182  2  <struct size>  32  4096`, with struct size **135296 on x86-64** and
**135232 on 32-bit PowerPC** (glibc).  A different first word means the file is not ours at all.

A second `fioman` refuses to start while one is running ("another fioman is already running") because the
daemon holds an exclusive lock on the segment for its whole life; the lock disappears if it dies.  (An older
build would instead have reinitialised the live segment when the format versions differed.)

## Notification signal number

The driver delivers `FIO_SIGIO` as real-time signal **36**: the macro is `SIGRTMIN + 4` and the kernel's
`SIGRTMIN` is 32.  In user space the macro takes the libc's `SIGRTMIN` (34 on glibc, so 38), and an unhandled
real-time signal kills its target.  `fioapi_test` hard-codes 36 for exactly this reason, so the daemon sends the
kernel's number (`KC_KERNEL_SIGRTMIN` in `compat/kcompat.h`).  The test suite listens on a literal 36 like a real
application; an earlier version of this package sent 38 and an application written for the driver was killed by
its first notification.

## Comparing the kernel driver with fioman (`bench/`)

`fio_cmp` times the FIO API calls that `fioapi_test` makes (and only those): the session calls
(`fio_register`, `fio_hm_register`, `fio_fiod_register`, `outputs_reservation_set`, `frame_schedule_set`,
`enable` ... `disable`, `deregister`) and the calls of `loop_test()` (`hm_heartbeat`, `outputs_set`,
`frame_notify_register`, `inputs_get`), plus the notification round trip.  It is linked against `-lfio`, so
**one binary measures either build**: the `libfio.so` found at run time decides.

    make -C bench LIBDIR=<fioapi dir or ../dropin>     # any libfio.so with the API will do at link time

    # 1. kernel driver: fiodriver.ko loaded, fioman NOT running
    ./fio_cmp -l kernel -o results.csv
    # 2. fioman: module unloaded, daemon running, the drop-in library first in the path
    LD_LIBRARY_PATH=/usr/lib/fio-shm ./fio_cmp -l shm -o results.csv
    # 3. compare, on any machine (plain sh + awk, no FIO library needed)
    ./fio_cmp_report.sh results.csv kernel shm

The two builds cannot run at the same time: the module and the daemon each need the serial port to themselves.
`make dropin` (in this directory's parent) builds `dropin/libfio.so.1.0`, with the soname and symlinks of the
kernel package's library, so existing applications and `fio_cmp` need no rebuild.

* **It writes outputs**, like `fioapi_test`: it reserves them and writes zeros.  Bench unit only; `-r` skips that.
* It registers the health monitor with 5000 instead of `fioapi_test`'s 100, because a benchmark pauses between
  phases for longer than that; `-H` changes it.
* In the report, **speedup above 1.00 always means the second build is better**.  `cpu us` is the CPU the
  application itself spent: with the kernel driver the handler runs in the caller (counted), with fioman in the
  daemon (not counted), so compare wall-clock latency first.
* `notify_latency` is phase-locked to the frame (one 10 Hz period, ~100 ms): it checks that notifications arrive.
* Each call is timed individually, so every figure includes about 30 ns of clock overhead.

## Buildroot (`../buildroot/package/atc-fio-shm`)

`Config.in`, `atc-fio-shm.mk` and `S50fioman`, in the style of `atc-fio-apiri.mk` (`CC`, `LD` and `EXTRA_CFLAGS` are
passed to make, the same four feature flags).  Copy the directory to `package/` and `source` its `Config.in`.

* The sources are `fio/src/fio_shm` in the same Intelight/APIRI repository: set the package's revision
  (`BR2_PACKAGE_ATC_FIO_SHM_VERSION`, default `nextfio`) to one that contains it.
* It installs `/usr/sbin/fioman`, the drop-in library, `fio_cmp` and `fio_cmp_report.sh` (option), and
  `/etc/init.d/S50fioman`.
* By default the drop-in library goes to `/usr/lib/fio-shm`, so **both builds can live on one image** for the
  comparison above (`LD_LIBRARY_PATH=/usr/lib/fio-shm`).  `BR2_PACKAGE_ATC_FIO_SHM_REPLACE_LIBFIO` installs it over
  `libfio.so*` instead, after `atc-fio-apiri` if that is selected.
* Not selectable with uClibc: your recipe maps uClibc to the `oldfio` revision, whose API and driver this port does
  not cover.  It needs NPTL (process-shared semaphores, thread-local storage) and gcc >= 4.9 (C11 atomics).
  `fioman` reports an unsupported libc at start-up instead of failing later.
* `S50fioman` reads `/etc/default/fioman` (`FIOMAN_ARGS="-r 50"`, `export FIOMAN_SDLC_DEV=...`, GPIO names) and
  refuses to start while `fiodriver.ko` is loaded.
* Tested by running the recipe's own build and install commands under a small imitation of the Buildroot package
  infrastructure with the PowerPC cross-compiler (all three option combinations), and by running the installed
  PowerPC `fioman` and `fio_cmp` under qemu.  **Buildroot itself was not run**: check `Config.in`'s symbol names
  and `BR2_PACKAGE_ATC_FIO_APIRI` against your tree.

## Other knobs

`./fioman -r PRIO` = SCHED_FIFO + `mlockall`.  `FIOMAN_DEBUG=1` enables the driver's `printk` output.

## Verified (81 checks in `test_fioman`, 52 in the transport suite)

x86-64, x86-64 under ASan+UBSan, and **emulated PowerPC32** (big-endian, `qemu-ppc`), including under CPU
load; the package builds with no path overrides inside a fresh checkout of the fork.  The fork's own
`fiotest/fioapi_test.c` compiles and links unchanged against the client library.
Covered: the real handlers behind shm, deferred reads, notification signals (on the kernel's number 36), dead-client cleanup, malformed
device replies, DCD -> `fio_ts2_port1_state`, fault-monitor GPIO follows `fio_fiod_ts_fault_monitor_set`,
`fio_fiod_wd_rate_set` preconditions.

## Must still be checked on hardware

* Only a **mock** serial device and a **mock** GPIO were run.  Unverified: `read()` returning exactly one
  frame per call, the `/dev/spNs` behaviour of `TIOCMGET`, GPIO line names / polarity from your device tree
  (the module read `fiodriver-gpios` / `faultmon-gpios`), and SDLC timing (kernel hrtimers are replaced by a
  user-space timer list).  Use `-r` on the target.
* Anything that opens `/dev/sp5s` itself will contend with the daemon: `fiotest/fioapi_test.c` does so to probe
  the module type before `fio_register()`.
* GPIO uAPI v1 is deprecated but present (`CONFIG_GPIO_CDEV_V1`); a kernel built without it needs a v2 backend.
* The pid in a request is claimed by the client; shared-memory permissions (0660) are the access control.
* Limits: 64 sessions, 32 calls in flight; the daemon is single-threaded, so a slow handler delays timers.

## Defects in the nextfio driver (both reproduced with ASan; both fixed here)

* **Heap overflow in `fiomsg_rx_update_frame`**: the received length is copied into a buffer sized by the frame
  definition, and `len` is overwritten by every frame so the capacity is lost.  `fiomsg-rx-length-check.patch`
  latches the allocation size in a new `cap` field; longer frames, and frames shorter than the 3-byte header
  (which made `len - 2` wrap), are counted as receive errors.  Valid for the kernel build too.
* **Dangling notification entries**: a closed session's entries stay in a frame's fasync list and
  `fiomsg_rx_notify` dereferences its freed private data.  The prune in `fioman-userspace.patch` fixes it here.
