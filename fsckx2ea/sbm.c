/*
 * sbm <dev>: print the magic of the superblock and of each alternate,
 * read from a raw device (a vnd, or the fss of a snapshot).
 */
#include <sys/param.h>
#include <ufs/ffs/fs.h>
#include <sys/endian.h>
#include <err.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

static const char *
name(uint32_t m)
{
	switch (m) {
	case FS_UFS2_MAGIC:	return "ufs2";
	case FS_UFS2EA_MAGIC:	return "ufs2ea";
	case FS_UFS2_MAGIC_SWAPPED:	return "ufs2-swapped";
	case FS_UFS2EA_MAGIC_SWAPPED:	return "ufs2ea-swapped";
	default:		return "?";
	}
}

int
main(int argc, char **argv)
{
	static char b[SBLOCKSIZE], a[SBLOCKSIZE];
	struct fs *fs = (struct fs *)b;
	int fd, i, sw;
	int64_t sblkno, fpg, fsize, ncg;

	if (argc != 2 || (fd = open(argv[1], O_RDONLY)) < 0)
		err(1, "open");
	if (pread(fd, b, sizeof b, SBLOCK_UFS2) != sizeof b)
		err(1, "read sb");
	printf("sb=%s", name(fs->fs_magic));
	/*
	 * UFS2 only: cgsblock() is fs_fpg * c + fs_sblkno, in fragments.
	 * Swap the four fields by hand when the magic says the other order;
	 * a superblock with a host-order magic over big-endian fields
	 * (stock newfs -O 2ea -B be) gives nonsense and is stopped below.
	 */
	sw = fs->fs_magic == FS_UFS2_MAGIC_SWAPPED ||
	    fs->fs_magic == FS_UFS2EA_MAGIC_SWAPPED;
	sblkno = sw ? bswap32(fs->fs_sblkno) : fs->fs_sblkno;
	fpg = sw ? bswap32(fs->fs_fpg) : fs->fs_fpg;
	fsize = sw ? bswap32(fs->fs_fsize) : fs->fs_fsize;
	ncg = sw ? bswap32(fs->fs_ncg) : fs->fs_ncg;
	if (ncg < 1 || ncg > 64 || fsize < 512 || fsize > 65536) {
		printf(" (fields unreadable: ncg=%jd fsize=%jd)\n",
		    (intmax_t)ncg, (intmax_t)fsize);
		return 0;
	}
	for (i = 0; i < ncg; i++) {
		if (pread(fd, a, sizeof a,
		    (off_t)(fpg * i + sblkno) * fsize) != sizeof a)
			err(1, "read cg %d", i);
		printf(" cg%d=%s", i, name(((struct fs *)a)->fs_magic));
	}
	printf("\n");
	return 0;
}
