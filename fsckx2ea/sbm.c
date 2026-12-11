/*
 * sbm <dev>: print the magic of the superblock and of each alternate,
 * read from a raw device (a vnd, or the fss of a snapshot).
 */
#include <sys/param.h>
#include <ufs/ffs/fs.h>
#include <err.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

static const char *
name(uint32_t m)
{
	switch (m) {
	case FS_UFS2_MAGIC:	return "ufs2";
	case FS_UFS2EA_MAGIC:	return "ufs2ea";
	default:		return "?";
	}
}

int
main(int argc, char **argv)
{
	static char b[SBLOCKSIZE], a[SBLOCKSIZE];
	struct fs *fs = (struct fs *)b;
	int fd, i;

	if (argc != 2 || (fd = open(argv[1], O_RDONLY)) < 0)
		err(1, "open");
	if (pread(fd, b, sizeof b, SBLOCK_UFS2) != sizeof b)
		err(1, "read sb");
	printf("sb=%s", name(fs->fs_magic));
	for (i = 0; i < fs->fs_ncg; i++) {
		if (pread(fd, a, sizeof a,
		    (off_t)cgsblock(fs, i) * fs->fs_fsize) != sizeof a)
			err(1, "read cg %d", i);
		printf(" cg%d=%s", i, name(((struct fs *)a)->fs_magic));
	}
	printf("\n");
	return 0;
}
