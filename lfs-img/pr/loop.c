/* loop MOUNTPOINT SECONDS INODE...: rewrite the files, alone and all at once */
#include <sys/param.h>
#include <sys/mount.h>
#include <ufs/lfs/lfs.h>
#include <err.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int
main(int argc, char **argv)
{
	struct lfs_inode_array ia;
	static ino_t ino[1000];
	time_t end;
	int fd, i, n;

	n = MIN(argc - 3, 1000);
	if (n <= 0 || (fd = open(argv[1], O_RDONLY)) == -1)
		err(1, "%s", argv[1]);
	for (i = 0; i < n; i++)
		ino[i] = atoi(argv[i + 3]);
	end = time(NULL) + atoi(argv[2]);
	for (i = 0; time(NULL) < end; i++) {
		memset(&ia, 0, sizeof(ia));
		ia.len = i % 16 != 0 ? 1 : n;
		ia.inodes = i % 16 != 0 ? &ino[i % n] : ino;
		(void)fcntl(fd, LFCNREWRITEFILE, &ia);
	}
	return 0;
}
