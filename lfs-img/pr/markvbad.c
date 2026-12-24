/* lfs_markv() with an address that copyin() cannot read. markvbad DIR FILE LBN */
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/mount.h>
#include <ufs/lfs/lfs.h>
#include <err.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int lfs_bmapv(fsid_t *, BLOCK_INFO *, int);
int lfs_markv(fsid_t *, BLOCK_INFO *, int);

int
main(int argc, char **argv)
{
	struct statvfs v;
	struct stat st;
	BLOCK_INFO bi;

	if (argc != 4 || statvfs(argv[1], &v) || stat(argv[2], &st))
		err(1, "usage");
	memset(&bi, 0, sizeof(bi));
	bi.bi_inode = st.st_ino;
	bi.bi_lbn = atoi(argv[3]);
	if (lfs_bmapv(&v.f_fsidx, &bi, 1))
		err(1, "lfs_bmapv");
	bi.bi_size = v.f_bsize;
	bi.bi_bp = (void *)16;
	printf("ino %ju lbn %jd daddr %jd\n", (uintmax_t)bi.bi_inode,
	    (intmax_t)bi.bi_lbn, (intmax_t)bi.bi_daddr);
	printf("lfs_markv %d", lfs_markv(&v.f_fsidx, &bi, 1));
	printf(" %s\n", strerror(errno));
	return 0;
}
