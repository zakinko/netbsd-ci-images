# mdassemble, for NetBSD.

TOP=		${.CURDIR}/../..

.PATH:		${TOP}/tools ${TOP}/src

PROG=		mdassemble
SRCS=		mdassemble.c member.c
SRCS+=		md_array.c md_bitmap.c md_layout.c md_raid1.c md_raid5.c
SRCS+=		md_raid6.c md_stripe.c md_super.c md_update.c
MAN=
NOMAN=		yes
WARNS=		6
CPPFLAGS+=	-I${TOP}/src -I${TOP}/tools
LDADD+=		-lutil
DPADD+=		${LIBUTIL}

.include <bsd.prog.mk>
