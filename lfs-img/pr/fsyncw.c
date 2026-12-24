/* fsyncw FILE BLOCKS: write every other block of a file, with fsync(2) */
#include <sys/types.h>
#include <err.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BLK	8192

int
main(int argc, char **argv)
{
	static char want[BLK], got[BLK];
	int blocks, fd, i, round;

	if (argc != 3)
		errx(1, "usage: fsyncw file blocks");
	blocks = atoi(argv[2]);
	if ((fd = open(argv[1], O_RDWR)) == -1)
		err(1, "%s", argv[1]);
	for (round = 0;; round++) {
		for (i = 1; i < blocks; i += 2) {
			memset(want, round + i, BLK);
			if (pwrite(fd, want, BLK, (off_t)i * BLK) != BLK)
				err(1, "write");
			if (fsync(fd) == -1)
				err(1, "fsync");
		}
		for (i = 0; i < blocks; i++) {
			memset(want, i % 2 ? round + i : 0, BLK);
			if (pread(fd, got, BLK, (off_t)i * BLK) != BLK ||
			    memcmp(got, want, BLK) != 0)
				errx(1, "WRONG round %d block %d", round, i);
		}
	}
}
