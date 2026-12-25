/* fsyncif MOUNTPOINT: fsync(2) the ifile over and over, as root */
#include <sys/param.h>
#include <sys/mount.h>
#include <sys/fcntl.h>
#include <ufs/lfs/lfs.h>
#include <err.h>
#include <stdio.h>
#include <unistd.h>

int
main(int argc, char **argv)
{
	struct lfs_fhandle fh;
	unsigned int n;
	int root, fd;

	if (argc != 2)
		errx(1, "usage: fsyncif mountpoint");
	if ((root = open(argv[1], O_RDONLY)) == -1)
		err(1, "%s", argv[1]);
	if (fcntl(root, LFCNIFILEFH, &fh) == -1)
		err(1, "LFCNIFILEFH");
	if ((fd = fhopen(&fh, sizeof(fh), O_RDONLY)) == -1)
		err(1, "fhopen");
	close(root);
	for (n = 0;; n++) {
		if (fsync(fd) == -1)
			err(1, "fsync after %u", n);
		if (n % 1000 == 0) {
			fprintf(stderr, "T fsyncif %u\n", n);
		}
	}
}
