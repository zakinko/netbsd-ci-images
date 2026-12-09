/*
 * poke img flags          print fs_flags, the check-hash words and quota2 magic
 * poke img sb|cg|ino N    flip one byte inside what the check-hash covers
 * poke img nohash         make it a UFS2 without check-hashes (the stale
 *                         hashes left behind are then never read)
 * poke img wapbl          say it has a log, of a type nobody knows, so
 *                         that a remount to read-write fails late
 * poke img wapbl0         say it has a log, with journal version and
 *                         location 0
 *
 * The fields picked are ones nothing else reads, so the only thing
 * wrong afterwards is the check-hash: fs_avgfpdir in the superblock,
 * cg_old_time in cylinder group 0, di_atime in inode N.
 *
 * UFS2 or UFS1, in either byte order.  The superblock is kept as read,
 * and the fields used here are read and written through G() and P(),
 * which swap when the file system is of the other byte order.
 */
#include <sys/param.h>
#include <sys/endian.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <ufs/ufs/dinode.h>
#include <ufs/ffs/fs.h>

static union { struct fs fs; char b[SBLOCKSIZE]; } u, h;
static int sw;
static off_t sbloc;

#define	G(f)	((uint32_t)(sw ? bswap32((uint32_t)u.fs.f) : (uint32_t)u.fs.f))
#define	P(f, v)	(u.fs.f = sw ? bswap32((uint32_t)(v)) : (uint32_t)(v))

static void
flip(int fd, off_t off)
{
	unsigned char c;

	if (pread(fd, &c, 1, off) != 1) exit(1);
	c ^= 0x5a;
	if (pwrite(fd, &c, 1, off) != 1) exit(1);
	printf("flipped byte at %jd\n", (intmax_t)off);
}

static int
readsb(int fd, off_t loc)
{
	uint32_t m;

	if (pread(fd, u.b, SBLOCKSIZE, loc) != SBLOCKSIZE)
		return 0;
	m = (uint32_t)u.fs.fs_magic;
	sbloc = loc;
	if (m == FS_UFS2_MAGIC || m == FS_UFS1_MAGIC) {
		sw = 0;
		return 1;
	}
	if (m == bswap32(FS_UFS2_MAGIC) || m == bswap32(FS_UFS1_MAGIC)) {
		sw = 1;
		return 1;
	}
	return 0;
}

static void
writesb(int fd)
{

	if (pwrite(fd, u.b, SBLOCKSIZE, sbloc) != SBLOCKSIZE)
		exit(1);
}

int
main(int argc, char **argv)
{
	struct fs *fs = &h.fs;
	int fd, ufs2;

	if (argc < 3) return 2;
	fd = open(argv[1], strcmp(argv[2], "flags") ? O_RDWR : O_RDONLY);
	if (fd < 0 || (!readsb(fd, SBLOCK_UFS2) && !readsb(fd, SBLOCK_UFS1)))
		return 1;
	ufs2 = G(fs_magic) == FS_UFS2_MAGIC;
	/* A host-order copy of the fields the address macros use. */
	memcpy(h.b, u.b, sizeof(h.b));
	fs->fs_magic = (int32_t)G(fs_magic);
	fs->fs_fsbtodb = (int32_t)G(fs_fsbtodb);
	fs->fs_fpg = (int32_t)G(fs_fpg);
	fs->fs_cblkno = (int32_t)G(fs_cblkno);
	fs->fs_iblkno = (int32_t)G(fs_iblkno);
	fs->fs_ipg = (int32_t)G(fs_ipg);
	fs->fs_inopb = (int32_t)G(fs_inopb);
	fs->fs_frag = (int32_t)G(fs_frag);
	fs->fs_fragshift = (int32_t)G(fs_fragshift);
	fs->fs_old_cgoffset = (int32_t)G(fs_old_cgoffset);
	fs->fs_old_cgmask = (int32_t)G(fs_old_cgmask);

	if (strcmp(argv[2], "flags") == 0) {
		printf("%s: %s%s magic=%#x flags=%#x ckhash=%#x metackhash=%#x quota_magic=%#x\n",
		    argv[1], ufs2 ? "UFS2" : "UFS1", sw ? " swapped" : "",
		    G(fs_magic), G(fs_flags), G(fs_sparecon32[24]),
		    G(fs_sparecon32[25]), G(fs_quota_magic));
	} else if (strcmp(argv[2], "nohash") == 0) {
		/* FreeBSD FS_METACKHASH is NetBSD FS_DOQUOTA2 */
		P(fs_flags, G(fs_flags) & ~(uint32_t)FS_DOQUOTA2);
		P(fs_sparecon32[25], 0);	/* fs_metackhash */
		writesb(fd);
		printf("cleared the check-hash flag and fs_metackhash\n");
	} else if (strcmp(argv[2], "wapbl") == 0) {
		P(fs_flags, G(fs_flags) | FS_DOWAPBL);
		/* Single bytes: nothing to swap. */
		u.fs.fs_journal_version = 1;	/* UFS_WAPBL_VERSION */
		u.fs.fs_journal_location = 0x7f;
		writesb(fd);
		printf("set FS_DOWAPBL and journal type 0x7f\n");
	} else if (strcmp(argv[2], "wapbl0") == 0) {
		P(fs_flags, G(fs_flags) | FS_DOWAPBL);
		u.fs.fs_journal_version = 0;
		u.fs.fs_journal_location = 0;
		writesb(fd);
		printf("set FS_DOWAPBL, journal version and location 0\n");
	} else if (strcmp(argv[2], "sb") == 0) {
		flip(fd, sbloc + offsetof(struct fs, fs_avgfpdir));
	} else if (strcmp(argv[2], "cg") == 0) {
		flip(fd, (off_t)FFS_FSBTODB(fs, cgtod(fs, 0)) * DEV_BSIZE +
		    offsetof(struct cg, cg_old_time));
	} else if (strcmp(argv[2], "ino") == 0 && argc > 3 && ufs2) {
		ino_t ino = (ino_t)strtoull(argv[3], NULL, 0);
		flip(fd, (off_t)FFS_FSBTODB(fs, ino_to_fsba(fs, ino)) * DEV_BSIZE +
		    (off_t)ino_to_fsbo(fs, ino) * (off_t)sizeof(struct ufs2_dinode) +
		    offsetof(struct ufs2_dinode, di_atime));
	} else
		return 2;
	return 0;
}
