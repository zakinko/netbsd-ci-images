/*
 * sbp [-r] img word=value ...
 *   Set words of the superblock, then give it its check-hash again if
 *   it has one; -r leaves the check-hash as it was.
 *     maxsymlinklen=N sbsize=N flags=N metackhash=N
 *     noquota=1         zero the quota2 header
 *     inomode=INO:MODE  set di_mode of a UFS2 inode, nothing else
 *
 * Little-endian file systems only.  Built against the tree under test:
 *   cc -O2 -I<v>/include -I<v>/src -o sbp sbp.c
 */
#include <sys/param.h>
#include <sys/sysctl.h>
#include <err.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ffs_ckhash.c"

static union { struct fs fs; char b[SBLOCKSIZE]; } u;

int
main(int argc, char **argv)
{
	struct fs *fs = &u.fs;
	off_t loc, off;
	unsigned long long v, ino;
	uint16_t mode;
	char *p;
	int fd, i, raw = 0;

	if (argc > 1 && strcmp(argv[1], "-r") == 0) {
		raw = 1; argc--; argv++;
	}
	if (argc < 3)
		errx(2, "usage: sbp [-r] img word=value ...");
	if ((fd = open(argv[1], O_RDWR)) < 0)
		err(1, "%s", argv[1]);
	loc = SBLOCK_UFS2;
	if (pread(fd, u.b, SBLOCKSIZE, loc) != SBLOCKSIZE ||
	    fs->fs_magic != FS_UFS2_MAGIC) {
		loc = SBLOCK_UFS1;
		if (pread(fd, u.b, SBLOCKSIZE, loc) != SBLOCKSIZE ||
		    fs->fs_magic != FS_UFS1_MAGIC)
			errx(1, "no superblock");
	}
	for (i = 2; i < argc; i++) {
		if ((p = strchr(argv[i], '=')) == NULL)
			errx(2, "%s", argv[i]);
		*p++ = '\0';
		v = strtoull(p, &p, 0);
		if (strcmp(argv[i], "maxsymlinklen") == 0)
			fs->fs_maxsymlinklen = (int32_t)v;
		else if (strcmp(argv[i], "sbsize") == 0)
			fs->fs_sbsize = (int32_t)v;
		else if (strcmp(argv[i], "flags") == 0)
			fs->fs_flags = (uint32_t)v;
		else if (strcmp(argv[i], "metackhash") == 0)
			fs->fs_metackhash = (uint32_t)v;
		else if (strcmp(argv[i], "noquota") == 0) {
			fs->fs_quota_magic = 0;
			fs->fs_quota_flags = 0;
			fs->fs_quotafile[0] = fs->fs_quotafile[1] = 0;
		} else if (strcmp(argv[i], "inomode") == 0 && *p == ':') {
			ino = v;
			mode = (uint16_t)strtoul(p + 1, NULL, 0);
			off = (off_t)FFS_FSBTODB(fs, ino_to_fsba(fs, ino)) *
			    DEV_BSIZE + (off_t)ino_to_fsbo(fs, ino) *
			    (off_t)sizeof(struct ufs2_dinode) +
			    (off_t)offsetof(struct ufs2_dinode, di_mode);
			if (pwrite(fd, &mode, sizeof(mode), off) !=
			    sizeof(mode))
				err(1, "inode");
			printf("inode %llu: di_mode %#o at %jd\n", ino, mode,
			    (intmax_t)off);
			continue;
		} else
			errx(2, "%s", argv[i]);
		printf("%s = %#llx\n", argv[i], v);
	}
	if (!raw && (fs->fs_flags & FS_METACKHASH) != 0 &&
	    (fs->fs_metackhash & CK_SUPERBLOCK) != 0 &&
	    fs->fs_sbsize >= (int32_t)sizeof(*fs) &&
	    fs->fs_sbsize <= SBLOCKSIZE) {
		ffs_ckhash_init();
		fs->fs_ckhash = ffs_sb_ckhash(u.b, (size_t)fs->fs_sbsize);
		printf("check-hash %#x\n", fs->fs_ckhash);
	}
	if (pwrite(fd, u.b, SBLOCKSIZE, loc) != SBLOCKSIZE)
		err(1, "write");
	return fsync(fd) != 0;
}
