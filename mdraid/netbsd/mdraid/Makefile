# dm_target_mdraid.kmod: Linux MD arrays as a target of dm.  Needs the kernel
# sources; build with nbmake or, on NetBSD of the same version, with make
#
#	make S=/usr/src/sys

S?=		/usr/src/sys
CORE=		${.CURDIR}/../../src

.include "${S}/modules/Makefile.inc"

.PATH:		${CORE}

KMOD=		dm_target_mdraid
SRCS=		dm_target_mdraid.c mdraid_io.c mdraid_meta.c
SRCS+=		md_array.c md_bitmap.c md_layout.c md_raid1.c md_raid5.c
SRCS+=		md_raid6.c md_stripe.c md_super.c md_update.c

CPPFLAGS+=	-I${S}/dev/dm -I${CORE}
WARNS=		5

.include <bsd.kmodule.mk>
