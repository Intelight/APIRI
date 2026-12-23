# User-space fioman daemon built from the UNMODIFIED Intelight/APIRI (nextfio) driver sources plus
# two small patches (fioman-userspace.patch, fiomsg-rx-length-check.patch), applied to a copy under build/.
#
#   FIODRIVER  APIRI/fio/src/fiodriver  (fioman.c fiomsg.c fioframe.c + headers, atc_spxs.h)
#   Defaults assume this directory is APIRI/fio/src/fio_shm/daemon (Intelight nextfio branch).
#   FIOAPI     APIRI/fio/src/fioapi     (fio.h fioapi.h fiodriver.h)
#   SHM        directory with fio_shm.h and fio_shm_server.{c,h}  (the shm transport)
# The defaults are right when this directory tree is dropped in as APIRI/fio/src/fio_shm/ .
FIODRIVER ?= ../../fiodriver
FIOAPI    ?= ../../fioapi
SHM       ?= ..

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -fno-strict-aliasing -DFIOMAN_USERSPACE -DCONFIG_HIGH_RES_TIMERS -MMD -MP $(EXTRA_CFLAGS)   # -MMD: track header deps (fio_shm.h, kcompat.h, ...); EXTRA_CFLAGS/LDFLAGS: Buildroot convention
INC      = -Icompat -Ibuild -Ibuild/src -I$(FIODRIVER) -I$(FIOAPI) -I$(SHM) -I.
LDLIBS  += -lrt -pthread

# reference files we compile as they are (-w: the reference code is not warning-clean)
REF_OBJS  = build/fioframe.o
PATCHED   = fioman fiomsg
PATCH_OBJS= $(PATCHED:%=build/%.o)
OWN_OBJS  = build/kcompat.o build/gpio_user.o build/sdlc_user.o build/fioman_shm.o build/fioman_main.o build/fio_shm_server.o

all: fioman

# Patches, applied in this order to a COPY of the reference sources (your tree stays pristine):
#   fiomsg-rx-length-check.patch  bounds-check received frame length (fiomsg.c, fiomsg.h)
#   fioman-userspace.patch        non-blocking frame_read, notification pruning
# fiomsg.h is patched too, and fioframe.c allocates with sizeof(FIOMSG_RX_FRAME), so every object
# must be built against the patched header.  A quoted #include looks in the including file's OWN
# directory first, so fioframe.c is copied next to the patched header and compiled from there;
# compiling it from $(FIODRIVER) would silently use the unpatched header and corrupt frames.
PATCHES = fiomsg-rx-length-check.patch fioman-userspace.patch

build/src/.stamp: $(PATCHES) $(FIODRIVER)/fioman.c $(FIODRIVER)/fiomsg.c $(FIODRIVER)/fiomsg.h
	rm -rf build/src build/ptmp && mkdir -p build/src build/ptmp/fio/src/fiodriver
	cp $(FIODRIVER)/fioman.c $(FIODRIVER)/fiomsg.c $(FIODRIVER)/fiomsg.h $(FIODRIVER)/fioframe.c build/ptmp/fio/src/fiodriver/
	cd build/ptmp && for p in $(PATCHES); do patch -p1 -s < ../../$$p || exit 1; done
	grep -q 'u16.*cap;' build/ptmp/fio/src/fiodriver/fiomsg.h
	cp build/ptmp/fio/src/fiodriver/*.c build/ptmp/fio/src/fiodriver/*.h build/src/ && touch $@

$(REF_OBJS) $(OWN_OBJS): | build/src/.stamp

build/fioman.o: build/src/.stamp
	$(CC) $(CFLAGS) -w $(INC) -c build/src/fioman.c -o $@
build/fiomsg.o: build/src/.stamp
	$(CC) $(CFLAGS) -w $(INC) -c build/src/fiomsg.c -o $@
build/fioframe.o: build/src/.stamp
	$(CC) $(CFLAGS) -w $(INC) -c build/src/fioframe.c -o $@

build/kcompat.o: compat/kcompat.c compat/kcompat.h
	$(CC) $(CFLAGS) -Wall -Wextra $(INC) -c $< -o $@
# The mock device answers request frame N with response N+128 at the size fioframe.h defines for it.
# The table is generated so it follows the driver (nextfio added receive frames 152, 208-211).
build/mock_frames.h: $(FIODRIVER)/fioframe.h
	@mkdir -p build
	awk 'match($$0, /FIOMAN_FRAME_NO_[0-9]+_SIZE/) { n = substr($$0, RSTART + 16, RLENGTH - 21); if (n + 0 >= 128 && !seen[n]++) print "R(" n ")" }' $< > $@

build/sdlc_user.o: sdlc_user.c build/mock_frames.h
	$(CC) $(CFLAGS) -Wall -Wextra -Wno-unused-parameter $(INC) -c $< -o $@

# gpio_user.c needs the SYSTEM <linux/gpio.h> uAPI; -idirafter keeps the kernel-compat stub of that
# name (compat/linux/gpio.h) from shadowing it.  fio_gpio.h is still found in compat/.
build/gpio_user.o: gpio_user.c fioman_gpio.h compat/fio_gpio.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Wall -Wextra -idirafter compat -I. -c $< -o $@

build/fioman_shm.o: fioman_shm.c fioman_shm.h
	$(CC) $(CFLAGS) -Wall -Wextra -Wno-unused-parameter $(INC) -c $< -o $@
build/fioman_main.o: fioman_main.c fioman_shm.h fioman_gpio.h
	$(CC) $(CFLAGS) -Wall -Wextra $(INC) -c $< -o $@
build/fio_shm_server.o: $(SHM)/fio_shm_server.c $(SHM)/fio_shm_server.h $(SHM)/fio_shm.h
	$(CC) $(CFLAGS) -Wall -Wextra $(INC) -c $< -o $@

$(SHM)/libfioapi_shm.a:
	$(MAKE) -C $(SHM) FIO_INC=$(abspath $(FIOAPI)) libfioapi_shm.a

test_fioman: test_fioman.c $(SHM)/libfioapi_shm.a
	$(CC) -std=gnu11 -O1 -g -Wall -Wextra -DNEW_WATCHDOG -DTS2_PORT1_STATE $(EXTRA_CFLAGS) -I$(SHM) -I$(FIOAPI) $< $(SHM)/libfioapi_shm.a $(LDFLAGS) $(LDLIBS) -o $@

check: fioman test_fioman
	./test_fioman

fioman: $(REF_OBJS) $(PATCH_OBJS) $(OWN_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

-include $(wildcard build/*.d)

clean:
	$(RM) -r build fioman test_fioman

.PHONY: all clean check
