/*
 * FreeBSD で走る: sbf <image> [fsmnt]
 * UFS2 (と UFS1) の superblock から、NetBSD の WAPBL の欄と重なる欄と、退避に
 * 使う fs_sparecon64、fs_flags を出す。fsmnt を付けると fs_fsmnt の位置。
 */
#include <sys/param.h>
#include <ufs/ufs/dinode.h>
#include <ufs/ffs/fs.h>
#include <err.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int
main(int argc, char **argv)
{
	struct fs *fs;
	int fd, i;

	if (argc > 2) {
		printf("%zu\n", offsetof(struct fs, fs_fsmnt));
		return 0;
	}
	if ((fs = malloc(SBLOCKSIZE)) == NULL || (fd = open(argv[1], O_RDONLY)) < 0)
		err(1, "%s", argv[1]);
	if (pread(fd, fs, SBLOCKSIZE, SBLOCK_UFS2) != SBLOCKSIZE)
		err(1, "read");
	/* UFS1 の新しい配置も、この辺りの欄は同じ位置 */
	if (fs->fs_magic != FS_UFS2_MAGIC &&
	    (pread(fd, fs, SBLOCKSIZE, SBLOCK_UFS1) != SBLOCKSIZE ||
	    fs->fs_magic != FS_UFS1_MAGIC))
		errx(1, "magic %x", fs->fs_magic);
	printf("unrefs %jd\n", (intmax_t)fs->fs_unrefs);
	printf("providersize %jd\n", (intmax_t)fs->fs_providersize);
	printf("metaspace %jd\n", (intmax_t)fs->fs_metaspace);
	printf("save_maxfilesize %ju\n", (uintmax_t)fs->fs_save_maxfilesize);
	for (i = 0; i < 12; i++)
		printf("sparecon64[%d] %jd\n", i, (intmax_t)fs->fs_sparecon64[i]);
	printf("flags 0x%x\n", fs->fs_flags);
	printf("clean %d\n", fs->fs_clean);
	return 0;
}
