/*
 * rewr DIR SECONDS: rewrite all files in DIR with LFCNREWRITEFILE, over and
 * over.  rewr -l DIR TIMES: call it with an inode number that cannot be.
 * rewr -s DIR TIMES: the same with a segment number for LFCNREWRITESEGS.
 */
#include <sys/param.h>
#include <sys/mount.h>
#include <sys/fcntl.h>
#include <sys/stat.h>
#include <ufs/lfs/lfs.h>
#include <dirent.h>
#include <err.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static ino_t inos[1024];
static int segs[1024];

int
main(int argc, char **argv)
{
	struct lfs_inode_array ia;
	struct lfs_segnum_array sa;
	struct dirent *de;
	time_t end;
	DIR *d;
	int errs[100] = { 0 }, fd, i, n = 0, calls = 0, fails = 0;
	int64_t frags = 0;

	if (argc == 4) {
		if ((fd = open(argv[2], O_RDONLY)) == -1)
			err(1, "%s", argv[2]);
		inos[1023] = (ino_t)1 << 40;
		for (i = 0; i < 1023; i++)
			inos[i] = 2;
		for (i = atoi(argv[3]); i > 0; i--) {
			memset(&ia, 0, sizeof(ia));
			ia.len = 1024;
			ia.inodes = inos;
			memset(&sa, 0, sizeof(sa));
			sa.len = 1024;
			sa.segments = segs;
			segs[1023] = -1;
			fails += argv[1][1] == 's' ?
			    fcntl(fd, LFCNREWRITESEGS, &sa) == -1 :
			    fcntl(fd, LFCNREWRITEFILE, &ia) == -1;
		}
		printf("%d calls failed\n", fails);
		return 0;
	}
	if ((d = opendir(argv[1])) == NULL)
		err(1, "%s", argv[1]);
	while ((de = readdir(d)) != NULL && n < 1024)
		if (de->d_type == DT_REG)
			inos[n++] = de->d_fileno;
	/* The fcntl is for the root of the volume. */
	if ((fd = openat(dirfd(d), "..", O_RDONLY)) == -1)
		err(1, "%s/..", argv[1]);
	for (end = time(NULL) + atoi(argv[2]); time(NULL) < end; calls++) {
		memset(&ia, 0, sizeof(ia));
		/* One by one, and now and then all of them */
		ia.len = calls % 16 ? 1 : n;
		ia.inodes = inos + (calls % 16 ? calls % n : 0);
		if (fcntl(fd, LFCNREWRITEFILE, &ia) == -1) {
			fails++;
			if (errno < 100)
				errs[errno]++;
		} else
			frags += ia.stats.direct;
	}
	printf("%d files, %d calls, %d failed, %jd frags\n", n, calls, fails,
	    (intmax_t)frags);
	for (i = 0; i < 100; i++)
		if (errs[i] > 0)
			printf("%d times: %s\n", errs[i], strerror(i));
	return 0;
}
