############################################################
#
# atc-fio-shm
#
# User-space FIO for ATC controllers: the fioman daemon and a drop-in
# libfio.so that reaches it over shared memory, in place of fiodriver.ko.
#
# Companion to atc-fio-apiri.mk; the sources live in fio/src/fio_shm of the
# same Intelight/APIRI repository.  Same build conventions: CC, LD and
# EXTRA_CFLAGS are passed to make, nothing else.
#
#############################################################

ATC_FIO_SHM_VERSION = $(call qstrip,$(BR2_PACKAGE_ATC_FIO_SHM_VERSION))
ATC_FIO_SHM_SITE = git@github.com:Intelight/APIRI.git
ATC_FIO_SHM_SITE_METHOD = git
ATC_FIO_SHM_LICENSE = LGPL-2.1
ATC_FIO_SHM_LICENSE_FILES = LICENSE

# Same feature switches as the kernel package.  fioman.h also turns them on by itself.
ATC_FIO_SHM_EXTRA_CFLAGS = $(TARGET_CFLAGS)
ATC_FIO_SHM_EXTRA_CFLAGS += -DFAULTMON_GPIO
ATC_FIO_SHM_EXTRA_CFLAGS += -DLAZY_CLOSE
ATC_FIO_SHM_EXTRA_CFLAGS += -DNEW_WATCHDOG
ATC_FIO_SHM_EXTRA_CFLAGS += -DTS2_PORT1_STATE

# When this package replaces libfio.so it must install after the kernel package's copy.
ifeq ($(BR2_PACKAGE_ATC_FIO_APIRI),y)
ATC_FIO_SHM_DEPENDENCIES += atc-fio-apiri
endif

# Both libraries are named libfio.so.1.0, so by default the fioman one gets its own directory.
ifeq ($(BR2_PACKAGE_ATC_FIO_SHM_REPLACE_LIBFIO),y)
ATC_FIO_SHM_LIBDIR = /usr/lib
else
ATC_FIO_SHM_LIBDIR = /usr/lib/fio-shm
endif

ATC_FIO_SHM_MAKE_ARGS = CC="$(TARGET_CC)" LD="$(TARGET_LD)" \
	EXTRA_CFLAGS="$(ATC_FIO_SHM_EXTRA_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"

define ATC_FIO_SHM_BUILD_CMDS
	$(MAKE) $(ATC_FIO_SHM_MAKE_ARGS) -C $(@D)/fio/src/fio_shm dropin
	$(MAKE) $(ATC_FIO_SHM_MAKE_ARGS) -C $(@D)/fio/src/fio_shm/daemon fioman
	$(if $(BR2_PACKAGE_ATC_FIO_SHM_BENCH), \
		$(MAKE) $(ATC_FIO_SHM_MAKE_ARGS) LIBDIR=$(@D)/fio/src/fio_shm/dropin \
			-C $(@D)/fio/src/fio_shm/bench all)
endef

define ATC_FIO_SHM_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/fio/src/fio_shm/daemon/fioman $(TARGET_DIR)/usr/sbin/fioman
	$(INSTALL) -D -m 0755 $(@D)/fio/src/fio_shm/dropin/libfio.so.1.0 \
		$(TARGET_DIR)$(ATC_FIO_SHM_LIBDIR)/libfio.so.1.0
	ln -sf libfio.so.1.0 $(TARGET_DIR)$(ATC_FIO_SHM_LIBDIR)/libfio.so.1
	ln -sf libfio.so.1.0 $(TARGET_DIR)$(ATC_FIO_SHM_LIBDIR)/libfio.so
	$(if $(BR2_PACKAGE_ATC_FIO_SHM_BENCH), \
		$(INSTALL) -D -m 0755 $(@D)/fio/src/fio_shm/bench/fio_cmp $(TARGET_DIR)/usr/bin/fio_cmp; \
		$(INSTALL) -D -m 0755 $(@D)/fio/src/fio_shm/bench/fio_cmp_report.sh $(TARGET_DIR)/usr/bin/fio_cmp_report.sh)
endef

define ATC_FIO_SHM_INSTALL_INIT_SYSV
	$(INSTALL) -D -m 0755 $(ATC_FIO_SHM_PKGDIR)/S50fioman $(TARGET_DIR)/etc/init.d/S50fioman
endef

$(eval $(generic-package))
