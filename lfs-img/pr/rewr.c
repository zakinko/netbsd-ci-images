/*
 * rewr DIR SECONDS: rewrite all files in DIR with LFCNREWRITEFILE, over and
 * over.  rewr -l DIR TIMES: call it with an inode number that cannot be.
 */
#include <sys/param.h>
#include <sys/mount.h>
#include <sys/fcntl.h>
#include <sys/stat.h>
#include <ufs/lfs/lfs.h>
#include <dirent.h>
#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static ino_t inos[1024];

int
main(int argc, char **argv)
{
	struct lfs_inode_array ia;
	struct dirent *de;
	time_t end;
	DIR *d;
	int fd, i, n = 0, calls = 0, fails = 0;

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
			fails += fcntl(fd, LFCNREWRITEFILE, &ia) == -1;
		}
		printf("%d calls failed\n", fails);
		return 0;
	}
	if ((d = opendir(argv[1])) == NULL)
		err(1, "%s", argv[1]);
	while ((de = readdir(d)) != NULL && n < 1024)
		if (de->d_type == DT_REG)
			inos[n++] = de->d_fileno;
	for (end = time(NULL) + atoi(argv[2]); time(NULL) < end;) {
		memset(&ia, 0, sizeof(ia));
		ia.len = n;
		ia.inodes = inos;
		calls++;
		if (fcntl(dirfd(d), LFCNREWRITEFILE, &ia) == -1)
			fails++;
	}
	printf("%d files, %d calls, %d failed\n", n, calls, fails);
	return 0;
}
