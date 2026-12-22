/*
 * Forced into every makefs source with -include: what debian/rules of
 * makefs 20190105 passes as -D, and a 64-bit daddr_t.  glibc's daddr_t
 * is int, and with it makefs cannot address past 2^31 sectors (1 TiB).
 */
#include <sys/types.h>
#include <stdint.h>
#define daddr_t int64_t
#define __IDSTRING(x, y) static const char x[] __attribute__((__used__)) = y
#define __RCSID(x) __IDSTRING(rcsid, x)
#define __SCCSID(x) __IDSTRING(sccsid, x)
#define __KERNEL_RCSID(x, y)
#define __dead __attribute__((__noreturn__))
#define __packed __attribute__((__packed__))
#define _DIAGASSERT(x)
#define bswap16 __bswap_16
#define bswap32 __bswap_32
#define bswap64 __bswap_64
#define HAVE_STRUCT_STATVFS_F_IOSIZE 0
#define HAVE_STRUCT_STAT_ST_MTIMENSEC 0
#define HAVE_STRUCT_STAT_ST_FLAGS 0
#define HAVE_STRUCT_STAT_ST_GEN 0
#define S_ISTXT S_ISVTX
