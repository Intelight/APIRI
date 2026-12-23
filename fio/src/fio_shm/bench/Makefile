# fio_cmp - times the FIO API calls fioapi_test makes, to compare the kernel driver with fioman.
#
# It links -lfio, so ONE binary measures either build: the libfio.so found at run time decides.
# Conventions follow the Buildroot recipe (atc-fio-apiri.mk): CC and EXTRA_CFLAGS are passed in.
#
#   make                          links the libfio.so that fioapi/Makefile built
#   make LIBDIR=../dropin         links the fioman drop-in instead (both export the same API)
#   make FIOAPI=...               where fio.h / fioapi.h are (default: this directory in APIRI/fio/src/fio_shm/bench)
FIOAPI ?= ../../fioapi
LIBDIR ?= $(FIOAPI)

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -Wall $(EXTRA_CFLAGS) -I$(FIOAPI)
LDLIBS  += -lrt

all: fio_cmp

fio_cmp: fio_cmp.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< -L$(LIBDIR) -lfio $(LDLIBS)

clean:
	$(RM) fio_cmp

.PHONY: all clean
