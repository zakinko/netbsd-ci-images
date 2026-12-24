/* markvbad DIR FILE LBN: have LFCNMARKV read a block from a bad address */
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <ufs/lfs/lfs.h>
#include <err.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

int
main(int argc, char **argv)
{
	struct stat st;
	BLOCK_INFO bi = { 0 };
	struct lfs_fcntl_markv m = { &bi, 1 };
	int fd;

	if (argc != 4)
		errx(1, "usage: markvbad mountpoint file lbn");
	if ((fd = open(argv[1], O_RDONLY)) == -1)
		err(1, "%s", argv[1]);
	if (stat(argv[2], &st) == -1)
		err(1, "%s", argv[2]);
	bi.bi_inode = st.st_ino;
	bi.bi_lbn = atoi(argv[3]);
	if (fcntl(fd, LFCNBMAPV, &m) == -1)
		err(1, "LFCNBMAPV");
	warnx("block %jd is at %jd", (intmax_t)bi.bi_lbn,
	    (intmax_t)bi.bi_daddr);
	bi.bi_size = st.st_blksize;
	bi.bi_bp = (void *)16;
	if (fcntl(fd, LFCNMARKV, &m) == -1)
		err(1, "LFCNMARKV");
	return 0;
}
