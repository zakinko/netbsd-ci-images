/* segs DIR SECONDS...: print the segment table of a mounted LFS later on */
#include <sys/param.h>
#include <sys/mount.h>
#include <sys/fcntl.h>
#include <ufs/lfs/lfs.h>
#include <err.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define NSEG	4096

int
main(int argc, char **argv)
{
	static SEGUSE su[NSEG];
	struct lfs_seguse_array sua;
	struct lfs_fhandle fh;
	CLEANERINFO64 ci;
	int dir, fd, i, n, t;

	if (argc < 3)
		errx(1, "usage: segs dir seconds ...");
	if ((dir = open(argv[1], O_RDONLY)) == -1)
		err(1, "%s", argv[1]);
	if (fcntl(dir, LFCNIFILEFH, &fh) == -1)
		err(1, "LFCNIFILEFH");
	close(dir);
	if ((fd = fhopen(&fh, sizeof(fh), O_RDONLY)) == -1)
		err(1, "fhopen");
	for (t = 2; t < argc; t++) {
		sleep(atoi(argv[t]));
		if (fcntl(fd, LFCNCLEANERINFO, &ci) == -1)
			err(1, "LFCNCLEANERINFO");
		printf("CI clean %d dirty %d bfree %jd avail %jd flags %x\n",
		    (int)ci.clean, (int)ci.dirty, (intmax_t)ci.bfree,
		    (intmax_t)ci.avail, (unsigned)ci.flags);
		n = ci.clean + ci.dirty;
		for (i = 0; i < n; i += sua.len) {
			sua.start = i;
			sua.len = MIN(n - i, LFS_SEGUSE_MAXCNT);
			sua.seguse = su + i;
			if (n > NSEG || fcntl(fd, LFCNSEGUSE, &sua) == -1)
				err(1, "LFCNSEGUSE");
		}
		for (i = 0; i < n; i++)
			printf("%s%d:%u/%u/%x", i % 10 ? " " : "\nS ", i,
			    su[i].su_nbytes, su[i].su_nsums, su[i].su_flags);
		printf("\n");
		fflush(stdout);
	}
	return 0;
}
