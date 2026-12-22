/*
 * FreeBSD で走る: sbset <dev> <落とす flags> <立てる flags>  (cc -lufs)
 * 標準 superblock の fs_flags だけを変える (check hash は libufs が付け直す)。
 */
#include <sys/param.h>
#include <ufs/ufs/dinode.h>
#include <ufs/ffs/fs.h>
#include <err.h>
#include <libufs.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int
main(int argc, char **argv)
{
	struct uufsd d;

	if (argc != 4 || ufs_disk_fillout(&d, argv[1]) == -1)
		errx(1, "%s: %s", argv[1], argc == 4 ? d.d_error : "usage");
	printf("flags 0x%x clean %d mtime %jd", d.d_fs.fs_flags,
	    d.d_fs.fs_clean, (intmax_t)d.d_fs.fs_mtime);
	d.d_fs.fs_flags &= ~strtoul(argv[2], NULL, 0);
	d.d_fs.fs_flags |= strtoul(argv[3], NULL, 0);
	if (sbwrite(&d, 0) == -1)
		errx(1, "sbwrite: %s", d.d_error);
	printf(" -> 0x%x\n", d.d_fs.fs_flags);
	return 0;
}
