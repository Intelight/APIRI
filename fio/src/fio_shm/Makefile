# Path to the APIRI headers (fio.h, fioapi.h, fiodriver.h): APIRI/fio/src/fioapi.
# With this tree placed at APIRI/fio/src/fio_shm the default is already right.
FIO_INC ?= ../fioapi

CC      ?= gcc
CFLAGS  ?= -O2 -g
# EXTRA_CFLAGS / LDFLAGS: the Buildroot recipe convention (see buildroot/package/atc-fio-shm)
CFLAGS  += -std=gnu11 -Wall -Wextra -DNEW_WATCHDOG -DTS2_PORT1_STATE $(EXTRA_CFLAGS) -I. -I$(FIO_INC)
LDLIBS  += -lrt -pthread

all: libfioapi_shm.so libfioapi_shm.a libfiosrv.a dropin test_fio_shm

fio_shm_client.o: fio_shm_client.c fio_shm.h fio_shm_ext.h
	$(CC) $(CFLAGS) -fPIC -c -o $@ $<

fio_shm_server.o: fio_shm_server.c fio_shm_server.h fio_shm.h
	$(CC) $(CFLAGS) -c -o $@ $<

libfioapi_shm.so: fio_shm_client.o
	$(CC) $(LDFLAGS) -shared -o $@ $< $(LDLIBS)

# Drop-in replacement for the kernel-driver library: fioapi/Makefile builds libfio.so.1.0 with this soname
# and these symlinks.  Applications and fio_cmp linked against -lfio need no rebuild: put this directory
# first in LD_LIBRARY_PATH, or install the three files over libfio.so*, and they talk to fioman.
dropin: dropin/libfio.so.1.0

dropin/libfio.so.1.0: fio_shm_client.o
	mkdir -p dropin
	$(CC) $(LDFLAGS) -shared -Wl,-soname,libfio.so.1.0 -o $@ $< $(LDLIBS)
	ln -sf libfio.so.1.0 dropin/libfio.so.1
	ln -sf libfio.so.1.0 dropin/libfio.so

libfioapi_shm.a: fio_shm_client.o
	$(AR) rcs $@ $<

libfiosrv.a: fio_shm_server.o
	$(AR) rcs $@ $<

test_fio_shm: test_fio_shm.c libfioapi_shm.a libfiosrv.a fio_shm.h fio_shm_server.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ test_fio_shm.c libfioapi_shm.a libfiosrv.a $(LDLIBS)

check: test_fio_shm
	./test_fio_shm

clean:
	$(RM) *.o *.a *.so test_fio_shm
	$(RM) -r dropin

.PHONY: all check clean dropin
