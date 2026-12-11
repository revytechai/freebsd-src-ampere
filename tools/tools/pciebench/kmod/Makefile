# pciebench_kmod: the kernel-side read-only probe of one BAR of a display
# device, see pciebench(8).  Build against a kernel that was built with
# buildkernel, for example:
#
#   make SYSDIR=<src>/sys KERNBUILDDIR=<objdir>/<src>/arm64.aarch64/sys/GENERIC
#
# The base linker (/usr/bin/ld) must be the one that is used.

KMOD=		pciebench_kmod
SRCS=		pciebench_kmod.c pciebench_probe.c pciebench_cost.c \
		pciebench_view.c pciebench_keep.c pciebench_write.c \
		pciebench_copyw.c bus_if.h device_if.h pci_if.h
WARNS?=		6
CFLAGS+=	-I${.CURDIR}/../shared

.include <bsd.kmod.mk>
