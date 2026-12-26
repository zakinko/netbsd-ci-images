#include <sys/param.h>
#include <sys/mount.h>
#include <ufs/lfs/lfs.h>
#include <err.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>

int
main(int argc, char **argv)
{
	struct lfs_inode_array ia;
	ino_t ino;
	int fd, i;

	if ((fd = open(argv[1], O_RDONLY)) == -1)
		err(1, "%s", argv[1]);
	for (i = 2; i < argc; i++) {
		ino = atoi(argv[i]);
		memset(&ia, 0, sizeof(ia));
		ia.len = 1;
		ia.inodes = &ino;
		if (fcntl(fd, LFCNREWRITEFILE, &ia) == -1)
			warn("inode %s", argv[i]);
	}
	return 0;
}
