/*
 * coal DIR NFILES mid|ext: rewrite files that end in a fragment with
 * LFCNREWRITEFILE, as lfs_cleanerd does to coalesce them, while they have
 * a page that was not written yet.  With mid that page is the first block,
 * with ext it is behind the old end.
 */
#include <sys/param.h>
#include <sys/mount.h>
#include <sys/fcntl.h>
#include <sys/stat.h>
#include <ufs/lfs/lfs.h>
#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BSIZE	8192
#define SIZE	(5 * BSIZE + 1500)

int
main(int argc, char **argv)
{
	static char buf[SIZE + 2 * BSIZE];
	struct lfs_inode_array ia;
	struct stat st;
	char name[MAXPATHLEN];
	int dir, fd, i, n;

	if (argc != 4)
		errx(1, "usage: coal dir nfiles mid|ext");
	n = atoi(argv[2]);
	if ((dir = open(argv[1], O_RDONLY)) == -1)
		err(1, "%s", argv[1]);
	for (i = 0; i < n; i++) {
		snprintf(name, sizeof(name), "%s/c%d", argv[1], i);
		memset(buf, 'a' + i % 26, sizeof(buf));
		if ((fd = open(name, O_RDWR | O_CREAT | O_TRUNC, 0644)) == -1)
			err(1, "%s", name);
		if (write(fd, buf, SIZE) != SIZE || fsync(fd) == -1)
			err(1, "write %s", name);
		sync();
		memset(buf, 'A' + i % 26, sizeof(buf));
		if (strcmp(argv[3], "mid") == 0) {
			if (pwrite(fd, buf, BSIZE, 0) != BSIZE)
				err(1, "pwrite %s", name);
		} else if (pwrite(fd, buf, 2 * BSIZE, SIZE) != 2 * BSIZE)
			err(1, "pwrite %s", name);
		if (fstat(fd, &st) == -1)
			err(1, "fstat");
		memset(&ia, 0, sizeof(ia));
		ia.len = 1;
		ia.inodes = &st.st_ino;
		if (fcntl(dir, LFCNREWRITEFILE, &ia) == -1)
			err(1, "LFCNREWRITEFILE %s", name);
		close(fd);
	}
	return 0;
}
